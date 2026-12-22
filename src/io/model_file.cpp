#include "io/model_file.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <utility>
#include <variant>

#include "model/steel.h"

namespace {

const char kHeader[] = "IDECAD-MODEL 1";

std::string ToUtf8(const std::wstring& text) {
    if (text.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(),
                        size, nullptr, nullptr);
    return result;
}

std::wstring FromUtf8(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int size =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(),
                        size);
    return result;
}

// Numbers are written with every significant digit, so a model comes back
// exactly as it was saved.
void WriteVec(FILE* file, Vec3 v) {
    std::fprintf(file, " %.17g %.17g %.17g", v.x, v.y, v.z);
}

void WriteFrame(FILE* file, const Frame& frame) {
    WriteVec(file, frame.origin);
    WriteVec(file, frame.xAxis);
    WriteVec(file, frame.yAxis);
    WriteVec(file, frame.zAxis);
}

// Steel is kept as what it is (profile, ends, plate, holes), not as its
// shapes: those are made again when the model is read.
void WriteSteel(FILE* file, const SteelData& steel) {
    if (steel.kind == SteelData::Kind::Profile) {
        std::fprintf(file, "steelprofile %.17g", steel.roll);
        WriteVec(file, steel.start);
        WriteVec(file, steel.end);
        std::fputc('\n', file);
    } else {
        std::fputs("steelplate", file);
        WriteFrame(file, steel.frame);
        std::fprintf(file, " %.17g %.17g %.17g\n", steel.width, steel.length, steel.thickness);
        for (const SteelHole& hole : steel.holes) {
            std::fprintf(file, "hole %.17g %.17g %.17g\n", hole.x, hole.y, hole.diameter);
        }
    }
    std::fprintf(file, "profile %s\n", ToUtf8(steel.profile).c_str());
    std::fprintf(file, "material %s\n", ToUtf8(steel.material).c_str());
}

void WriteSolid(FILE* file, const Solid& solid) {
    if (const Box* box = std::get_if<Box>(&solid.geometry)) {
        std::fputs("box", file);
        WriteFrame(file, solid.frame);
        std::fprintf(file, " %.17g %.17g %.17g\n", box->sizeX, box->sizeY, box->sizeZ);
    } else if (const Cylinder* cylinder = std::get_if<Cylinder>(&solid.geometry)) {
        std::fputs("cylinder", file);
        WriteFrame(file, solid.frame);
        std::fprintf(file, " %.17g %.17g\n", cylinder->radius, cylinder->height);
    } else if (const Cone* cone = std::get_if<Cone>(&solid.geometry)) {
        std::fputs("cone", file);
        WriteFrame(file, solid.frame);
        std::fprintf(file, " %.17g %.17g %.17g\n", cone->bottomRadius, cone->topRadius,
                     cone->height);
    } else if (const Torus* torus = std::get_if<Torus>(&solid.geometry)) {
        std::fputs("torus", file);
        WriteFrame(file, solid.frame);
        std::fprintf(file, " %.17g %.17g %.17g\n", torus->ringRadius, torus->tubeRadius,
                     torus->sweepAngle);
    }
}

// Reads "count" numbers from "text" into "values". Returns false if there
// are fewer.
bool ReadNumbers(const char* text, double* values, int count) {
    for (int i = 0; i < count; ++i) {
        char* end = nullptr;
        values[i] = std::strtod(text, &end);
        if (end == text) {
            return false;
        }
        text = end;
    }
    return true;
}

Vec3 ToVec(const double* values) {
    return {values[0], values[1], values[2]};
}

Frame ToFrame(const double* values) {
    Frame frame;
    frame.origin = ToVec(values);
    frame.xAxis = ToVec(values + 3);
    frame.yAxis = ToVec(values + 6);
    frame.zAxis = ToVec(values + 9);
    return frame;
}

// Reads one solid: a frame followed by "parameters" numbers.
bool ReadSolid(const char* text, int parameters, Frame& frame, double* values) {
    double numbers[15];
    if (!ReadNumbers(text, numbers, 12 + parameters)) {
        return false;
    }
    frame = ToFrame(numbers);
    std::memcpy(values, numbers + 12, sizeof(double) * static_cast<std::size_t>(parameters));
    return true;
}

// One line of the file, split into its first word and the rest.
struct Line {
    std::string keyword;
    std::string rest;
};

bool ReadLine(FILE* file, Line& line) {
    char buffer[2048];
    if (!std::fgets(buffer, sizeof(buffer), file)) {
        return false;
    }
    std::string text = buffer;
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
        text.pop_back();
    }
    const std::size_t space = text.find(' ');
    line.keyword = text.substr(0, space);
    line.rest = space == std::string::npos ? std::string() : text.substr(space + 1);
    return true;
}

// Reads the lines of one object, up to its "end". Returns false on anything
// that is not understood: a damaged file is refused, not half-loaded.
bool ReadObject(FILE* file, SceneObject& object) {
    Line line;
    while (ReadLine(file, line)) {
        const char* rest = line.rest.c_str();
        Frame frame;
        double v[6];
        double numbers[15];
        if (line.keyword == "end") {
            return RebuildSteel(object);  // false for a profile the catalogue does not know
        } else if (line.keyword == "steelprofile" && ReadNumbers(rest, numbers, 7)) {
            SteelData steel;
            steel.kind = SteelData::Kind::Profile;
            steel.roll = numbers[0];
            steel.start = ToVec(numbers + 1);
            steel.end = ToVec(numbers + 4);
            object.steel = std::move(steel);
        } else if (line.keyword == "steelplate" && ReadNumbers(rest, numbers, 15)) {
            SteelData steel;
            steel.kind = SteelData::Kind::Plate;
            steel.frame = ToFrame(numbers);
            steel.width = numbers[12];
            steel.length = numbers[13];
            steel.thickness = numbers[14];
            object.steel = std::move(steel);
        } else if (line.keyword == "hole" && object.steel && ReadNumbers(rest, v, 3)) {
            object.steel->holes.push_back({v[0], v[1], v[2]});
        } else if (line.keyword == "profile" && object.steel) {
            object.steel->profile = FromUtf8(line.rest);
        } else if (line.keyword == "material" && object.steel) {
            object.steel->material = FromUtf8(line.rest);
        } else if (line.keyword == "box" && ReadSolid(rest, 3, frame, v)) {
            object.solids.push_back({frame, Box{v[0], v[1], v[2]}});
        } else if (line.keyword == "cylinder" && ReadSolid(rest, 2, frame, v)) {
            object.solids.push_back({frame, Cylinder{v[0], v[1]}});
        } else if (line.keyword == "cone" && ReadSolid(rest, 3, frame, v)) {
            object.solids.push_back({frame, Cone{v[0], v[1], v[2]}});
        } else if (line.keyword == "torus" && ReadSolid(rest, 3, frame, v)) {
            object.solids.push_back({frame, Torus{v[0], v[1], v[2]}});
        } else if (line.keyword == "nozzle" && ReadNumbers(rest, v, 6)) {
            object.nozzles.push_back({ToVec(v), ToVec(v + 3)});
        } else if (line.keyword == "pipe" && ReadNumbers(rest, v, 4)) {
            PipeData data;
            data.startConnected = v[0] != 0.0;
            data.endConnected = v[1] != 0.0;
            data.spec.radius = v[2];
            data.spec.elbowRadius = v[3];
            object.pipe = std::move(data);
        } else if (line.keyword == "tag" && object.pipe) {
            object.pipe->tag = FromUtf8(line.rest);
        } else if (line.keyword == "size" && object.pipe) {
            object.pipe->size = FromUtf8(line.rest);
        } else if (line.keyword == "fitting" && object.pipe) {
            object.pipe->fittings.push_back(FromUtf8(line.rest));
        } else if (line.keyword == "point" && object.pipe && ReadNumbers(rest, v, 3)) {
            object.pipe->points.push_back(ToVec(v));
        } else {
            return false;
        }
    }
    return false;  // the file stops before "end"
}

}  // namespace

bool SaveModel(const std::wstring& path, const Scene& scene) {
    FILE* file = _wfopen(path.c_str(), L"wb");
    if (!file) {
        return false;
    }
    std::fprintf(file, "%s\n", kHeader);
    for (const SceneObject& object : scene.Objects()) {
        std::fprintf(file, "object %06lX\n", static_cast<unsigned long>(object.color));
        if (object.steel) {
            WriteSteel(file, *object.steel);
        } else {
            for (const Solid& solid : object.solids) {
                WriteSolid(file, solid);
            }
        }
        for (const Nozzle& nozzle : object.nozzles) {
            std::fputs("nozzle", file);
            WriteVec(file, nozzle.position);
            WriteVec(file, nozzle.direction);
            std::fputc('\n', file);
        }
        if (object.pipe) {
            const PipeData& pipe = *object.pipe;
            std::fprintf(file, "pipe %d %d %.17g %.17g\n", pipe.startConnected ? 1 : 0,
                         pipe.endConnected ? 1 : 0, pipe.spec.radius, pipe.spec.elbowRadius);
            std::fprintf(file, "tag %s\n", ToUtf8(pipe.tag).c_str());
            std::fprintf(file, "size %s\n", ToUtf8(pipe.size).c_str());
            for (const std::wstring& fitting : pipe.fittings) {
                std::fprintf(file, "fitting %s\n", ToUtf8(fitting).c_str());
            }
            for (const Vec3& point : pipe.points) {
                std::fputs("point", file);
                WriteVec(file, point);
                std::fputc('\n', file);
            }
        }
        std::fputs("end\n", file);
    }
    const bool written = std::ferror(file) == 0;
    return std::fclose(file) == 0 && written;
}

bool LoadModel(const std::wstring& path, Scene& scene) {
    FILE* file = _wfopen(path.c_str(), L"rb");
    if (!file) {
        return false;
    }

    Scene loaded;
    Line line;
    bool valid = ReadLine(file, line) && line.keyword + " " + line.rest == kHeader;
    while (valid && ReadLine(file, line)) {
        if (line.keyword.empty()) {
            continue;  // blank line
        }
        SceneObject object;
        char* end = nullptr;
        object.color = static_cast<COLORREF>(std::strtoul(line.rest.c_str(), &end, 16));
        valid = line.keyword == "object" && end != line.rest.c_str() && ReadObject(file, object);
        if (valid) {
            loaded.Add(std::move(object));
        }
    }
    std::fclose(file);

    if (valid) {
        scene = std::move(loaded);
    }
    return valid;
}
