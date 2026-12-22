#include "io/point_cloud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/parallel.h"

// The layout of an .rcs file is not published; this is what its content
// shows (version 3.2 of the format, written by ReCap for AutoCAD):
//
//   "ADOCT", then numbers of version, then doubles: at 16 the translation of
//   the scan (in meters), further the box of the whole scan.
//   At 0x129, a table of sections: a count, then (kind, offset, size) of
//   eight bytes each. Kind 2 lists the blocks of the scan, kind 1 holds them.
//
//   The list of blocks: a count on eight bytes, then 368 bytes per block:
//   twelve doubles (the cube of the block: its low corner then its high one,
//   then the box of its points), then 32-bit numbers: the depth of its tree,
//   its number of points, its size in bytes, then the number of nodes at
//   each depth of its tree (32 numbers) and of points at each depth (32).
//
//   A block, in the data: its tree first, four bytes per node and per point
//   (not needed to read the points), then sixteen bytes per point:
//   x, y and z on 18 bits each, in millimeters from the low corner of the
//   cube; one byte we do not use; blue, green, red; the direction of the
//   surface, not used either.

namespace {

const std::uint64_t kSectionTable = 0x129;
const std::uint64_t kBlockEntry = 368;
const std::uint32_t kKindData = 1;
const std::uint32_t kKindBlocks = 2;
const double kMillimetersPerMeter = 1000.0;
const double kCell = 200.0;  // side of a cube of the grid, in mm

template <typename T>
T Read(const std::vector<unsigned char>& bytes, std::size_t at) {
    T value{};
    if (at + sizeof(T) <= bytes.size()) {
        std::memcpy(&value, bytes.data() + at, sizeof(T));
    }
    return value;
}

bool ReadAt(FILE* file, std::uint64_t offset, std::size_t size, std::vector<unsigned char>& out) {
    out.resize(size);
    return _fseeki64(file, static_cast<long long>(offset), SEEK_SET) == 0 &&
           std::fread(out.data(), 1, size, file) == size;
}

struct FileCloser {
    FILE* file;
    ~FileCloser() {
        if (file) {
            std::fclose(file);
        }
    }
};

}  // namespace

void PointCloud::BuildIndex() {
    cellStart.clear();
    if (points.empty()) {
        return;
    }
    const double size[3] = {high.x - low.x, high.y - low.y, high.z - low.z};
    for (int axis = 0; axis < 3; ++axis) {
        cells[axis] = std::clamp(static_cast<int>(size[axis] / kCell) + 1, 1, 400);
    }
    const auto cellOf = [this](const CloudPoint& p) {
        const int x = std::clamp(static_cast<int>((p.x - low.x) / kCell), 0, cells[0] - 1);
        const int y = std::clamp(static_cast<int>((p.y - low.y) / kCell), 0, cells[1] - 1);
        const int z = std::clamp(static_cast<int>((p.z - low.z) / kCell), 0, cells[2] - 1);
        return static_cast<std::size_t>((z * cells[1] + y) * cells[0] + x);
    };
    // Counted, then put in place: each cell gets its points in a row.
    const std::size_t count = static_cast<std::size_t>(cells[0]) * cells[1] * cells[2];
    cellStart.assign(count + 1, 0);
    // The cell of each point, found once, by all the cores.
    std::vector<std::uint32_t> cellOfPoint(points.size());
    int workers = 0;
    ParallelFor(points.size(), 200000, workers, [&](std::size_t first, std::size_t last, int) {
        for (std::size_t i = first; i < last; ++i) {
            cellOfPoint[i] = static_cast<std::uint32_t>(cellOf(points[i]));
        }
    });
    for (const std::uint32_t cell : cellOfPoint) {
        ++cellStart[cell + 1];
    }
    for (std::size_t cell = 0; cell < count; ++cell) {
        cellStart[cell + 1] += cellStart[cell];
    }
    std::vector<std::uint32_t> next(cellStart.begin(), cellStart.end() - 1);
    std::vector<CloudPoint> sorted(points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        sorted[next[cellOfPoint[i]]++] = points[i];
    }
    points.swap(sorted);
}

std::optional<Vec3> PointCloud::Pick(const Ray& ray, double tolerance) const {
    if (cellStart.empty()) {
        return std::nullopt;
    }
    const double length = Length(ray.direction);
    if (length < 1e-12) {
        return std::nullopt;
    }
    const Vec3 direction = ray.direction * (1.0 / length);
    // The stretch of the line that is inside the box of the scan. The scan
    // was moved by "offset": the line is moved back instead of the points.
    double from = 0.0, to = 1e300;
    const double origin[3] = {ray.origin.x - offset.x, ray.origin.y - offset.y,
                              ray.origin.z - offset.z};
    const double along[3] = {direction.x, direction.y, direction.z};
    const double boxLow[3] = {low.x, low.y, low.z}, boxHigh[3] = {high.x, high.y, high.z};
    for (int axis = 0; axis < 3; ++axis) {
        if (std::fabs(along[axis]) < 1e-12) {
            if (origin[axis] < boxLow[axis] - kCell || origin[axis] > boxHigh[axis] + kCell) {
                return std::nullopt;
            }
            continue;
        }
        double a = (boxLow[axis] - kCell - origin[axis]) / along[axis];
        double b = (boxHigh[axis] + kCell - origin[axis]) / along[axis];
        if (a > b) {
            std::swap(a, b);
        }
        from = std::max(from, a);
        to = std::min(to, b);
    }
    if (from > to) {
        return std::nullopt;
    }

    // Walked by half cells; around each stop, the cells the line may touch.
    // "front" is how far the nearest point found is: past it, the walk ends.
    double front = 1e300;
    double bestMiss = 1e300;
    std::optional<Vec3> best;
    const double kDepth = 60.0;  // points this close behind the first are the same surface
    std::size_t lastCells[27];
    int lastCount = 0;
    for (double t = from; t <= to && t <= front + kCell; t += kCell / 2.0) {
        const double cx = (origin[0] + along[0] * t - low.x) / kCell;
        const double cy = (origin[1] + along[1] * t - low.y) / kCell;
        const double cz = (origin[2] + along[2] * t - low.z) / kCell;
        const int ix = static_cast<int>(std::floor(cx)), iy = static_cast<int>(std::floor(cy)),
                  iz = static_cast<int>(std::floor(cz));
        std::size_t nowCells[27];
        int nowCount = 0;
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int x = ix + dx, y = iy + dy, z = iz + dz;
                    if (x < 0 || y < 0 || z < 0 || x >= cells[0] || y >= cells[1] ||
                        z >= cells[2]) {
                        continue;
                    }
                    const std::size_t cell =
                        static_cast<std::size_t>((z * cells[1] + y) * cells[0] + x);
                    nowCells[nowCount++] = cell;
                    // Seen at the stop before: not again.
                    if (std::find(lastCells, lastCells + lastCount, cell) !=
                        lastCells + lastCount) {
                        continue;
                    }
                    for (std::uint32_t i = cellStart[cell]; i < cellStart[cell + 1]; ++i) {
                        const CloudPoint& p = points[i];
                        const Vec3 offset = {p.x - origin[0], p.y - origin[1], p.z - origin[2]};
                        const double distance = Dot(offset, direction);
                        if (distance <= 0.0 || distance > front + kDepth) {
                            continue;
                        }
                        const double miss = Length(offset - direction * distance);
                        if (miss > tolerance * distance) {
                            continue;
                        }
                        if (distance < front - kDepth) {
                            // Clearly in front of all that was found.
                            front = distance;
                            bestMiss = miss;
                            best = Vec3{p.x, p.y, p.z};
                        } else if (miss < bestMiss) {
                            front = std::min(front, distance);
                            bestMiss = miss;
                            best = Vec3{p.x, p.y, p.z};
                        }
                    }
                }
            }
        }
        std::copy(nowCells, nowCells + nowCount, lastCells);
        lastCount = nowCount;
    }
    if (best) {
        best = *best + offset;
    }
    return best;
}

bool ReadRcsFile(const std::wstring& path, std::size_t maxPoints, PointCloud& cloud,
                 std::wstring& error, std::atomic<int>* percent) {
    cloud = PointCloud();
    FILE* file = _wfopen(path.c_str(), L"rb");
    const FileCloser closer{file};
    if (!file) {
        error = L"Le fichier du scan ne peut pas \u00EAtre ouvert.";
        return false;
    }
    const std::wstring unknown =
        L"Ce fichier n'est pas un scan ReCap (.rcs) d'une version connue d'IdeCAD.";

    std::vector<unsigned char> header;
    if (!ReadAt(file, 0, 0x200, header) || std::memcmp(header.data(), "ADOCT", 5) != 0) {
        error = unknown;
        return false;
    }
    const Vec3 shift = {Read<double>(header, 16), Read<double>(header, 24),
                        Read<double>(header, 32)};
    std::uint64_t blocksAt = 0, blocksSize = 0, dataAt = 0, dataSize = 0;
    const std::uint32_t sections = Read<std::uint32_t>(header, kSectionTable);
    for (std::uint32_t i = 0; i < std::min<std::uint32_t>(sections, 8); ++i) {
        const std::size_t at = kSectionTable + 4 + i * 24;
        const std::uint64_t kind = Read<std::uint64_t>(header, at);
        if (kind == kKindBlocks) {
            blocksAt = Read<std::uint64_t>(header, at + 8);
            blocksSize = Read<std::uint64_t>(header, at + 16);
        } else if (kind == kKindData) {
            dataAt = Read<std::uint64_t>(header, at + 8);
            dataSize = Read<std::uint64_t>(header, at + 16);
        }
    }
    std::vector<unsigned char> blocks;
    if (blocksAt == 0 || dataAt == 0 || blocksSize < 8 || blocksSize > (64u << 20) ||
        !ReadAt(file, blocksAt, static_cast<std::size_t>(blocksSize), blocks)) {
        error = unknown;
        return false;
    }
    const std::uint64_t count = Read<std::uint64_t>(blocks, 0);
    if (count == 0 || 8 + count * kBlockEntry > blocks.size()) {
        error = unknown;
        return false;
    }

    // First pass on the list alone: how many points, so how many to skip.
    std::uint64_t total = 0, bytes = 0;
    for (std::uint64_t i = 0; i < count; ++i) {
        const std::size_t ints = static_cast<std::size_t>(8 + i * kBlockEntry + 96);
        const std::uint64_t points = Read<std::uint32_t>(blocks, ints + 4);
        const std::uint64_t size = Read<std::uint32_t>(blocks, ints + 8);
        if (size < points * 16 || (size - points * 16) % 4 != 0) {
            error = unknown;
            return false;
        }
        total += points;
        bytes += size;
    }
    if (total == 0 || bytes != dataSize) {
        error = unknown;
        return false;
    }
    const std::uint64_t step = std::max<std::uint64_t>(1, (total + maxPoints - 1) /
                                                              std::max<std::size_t>(maxPoints, 1));
    cloud.pointsInFile = static_cast<std::size_t>(total);

    // Where each block starts: in the file, in its own points (those passed
    // since the last one kept) and in the points kept.
    struct Part {
        std::uint64_t at, first, kept, out;
    };
    std::vector<Part> parts(static_cast<std::size_t>(count));
    std::uint64_t offset = dataAt, skip = 0, out = 0;
    for (std::uint64_t i = 0; i < count; ++i) {
        const std::size_t entry = static_cast<std::size_t>(8 + i * kBlockEntry);
        const std::uint64_t points = Read<std::uint32_t>(blocks, entry + 96 + 4);
        const std::uint64_t size = Read<std::uint32_t>(blocks, entry + 96 + 8);
        const std::uint64_t kept = points > skip ? (points - skip + step - 1) / step : 0;
        parts[i] = {offset + size - points * 16, skip, kept, out};
        skip = skip + kept * step - points;
        out += kept;
        offset += size;
    }
    cloud.points.resize(static_cast<std::size_t>(out));

    // The blocks are shared between the cores, each reading the file on its own.
    struct Bounds {
        float low[3] = {3e38f, 3e38f, 3e38f};
        float high[3] = {-3e38f, -3e38f, -3e38f};
        bool failed = false;
    };
    std::vector<Bounds> bounds(static_cast<std::size_t>(WorkersFor(parts.size(), 1)));
    int workers = 0;
    std::atomic<std::size_t> partsDone{0};
    ParallelFor(parts.size(), 1, workers, [&](std::size_t first, std::size_t last, int worker) {
        Bounds& mine = bounds[worker];
        FILE* own = _wfopen(path.c_str(), L"rb");
        const FileCloser ownCloser{own};
        if (!own) {
            mine.failed = true;
            return;
        }
        std::vector<unsigned char> data;
        for (std::size_t i = first; i < last; ++i) {
            const Part& part = parts[i];
            if (percent) {
                // Reading is most of the work: up to 80.
                percent->store(static_cast<int>(++partsDone * 80 / parts.size()));
            }
            if (part.kept == 0) {
                continue;
            }
            const std::size_t entry = static_cast<std::size_t>(8 + i * kBlockEntry);
            const std::uint64_t points = Read<std::uint32_t>(blocks, entry + 96 + 4);
            const double corner[3] = {
                (Read<double>(blocks, entry) + shift.x) * kMillimetersPerMeter,
                (Read<double>(blocks, entry + 8) + shift.y) * kMillimetersPerMeter,
                (Read<double>(blocks, entry + 16) + shift.z) * kMillimetersPerMeter};
            if (!ReadAt(own, part.at, static_cast<std::size_t>(points * 16), data)) {
                mine.failed = true;
                return;
            }
            CloudPoint* point = cloud.points.data() + part.out;
            for (std::uint64_t index = part.first; index < points; index += step, ++point) {
                const unsigned char* record = data.data() + index * 16;
                std::uint64_t packed;
                std::memcpy(&packed, record, 8);
                const float xyz[3] = {
                    static_cast<float>(corner[0] + static_cast<double>(packed & 0x3FFFF)),
                    static_cast<float>(corner[1] + static_cast<double>((packed >> 18) & 0x3FFFF)),
                    static_cast<float>(corner[2] + static_cast<double>((packed >> 36) & 0x3FFFF))};
                point->x = xyz[0];
                point->y = xyz[1];
                point->z = xyz[2];
                point->r = record[11];
                point->g = record[10];
                point->b = record[9];
                point->a = 255;
                for (int axis = 0; axis < 3; ++axis) {
                    mine.low[axis] = std::min(mine.low[axis], xyz[axis]);
                    mine.high[axis] = std::max(mine.high[axis], xyz[axis]);
                }
            }
        }
    });
    Bounds all;
    for (int worker = 0; worker < workers; ++worker) {
        all.failed = all.failed || bounds[worker].failed;
        for (int axis = 0; axis < 3; ++axis) {
            all.low[axis] = std::min(all.low[axis], bounds[worker].low[axis]);
            all.high[axis] = std::max(all.high[axis], bounds[worker].high[axis]);
        }
    }
    if (all.failed) {
        error = L"Le fichier du scan est incomplet.";
        cloud = PointCloud();
        return false;
    }
    cloud.low = {all.low[0], all.low[1], all.low[2]};
    cloud.high = {all.high[0], all.high[1], all.high[2]};
    if (cloud.points.empty()) {
        error = unknown;
        return false;
    }
    cloud.file = path;
    cloud.BuildIndex();
    if (percent) {
        percent->store(100);
    }
    return true;
}
