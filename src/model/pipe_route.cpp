#include "model/pipe_route.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <variant>

namespace {

// Two runs that deviate by less than this are treated as one straight line.
const double kStraightAngle = 0.01;  // radians, about half a degree
// Points closer than this are the same point.
const double kMinLength = 1e-6;

// An elbow replaces the sharp corner between two runs. "trim" is the length
// it takes from each of them.
struct Corner {
    bool hasElbow = false;
    double trim = 0.0;
    Solid elbow;
};

Corner MakeCorner(Vec3 before, Vec3 corner, Vec3 after, const PipeSpec& spec) {
    Corner result;
    const double lengthIn = Length(corner - before);
    const double lengthOut = Length(after - corner);
    const Vec3 in = Normalize(corner - before);
    const Vec3 out = Normalize(after - corner);

    const double turn = std::acos(std::clamp(Dot(in, out), -1.0, 1.0));
    if (turn < kStraightAngle || turn > 3.14159 - kStraightAngle) {
        return result;  // straight on, or a U-turn that no elbow can make
    }

    // Each run gives at most half of its length to the elbow.
    const double halfTangent = std::tan(turn / 2.0);
    const double bendRadius =
        std::min(spec.elbowRadius, std::min(lengthIn, lengthOut) / 2.0 / halfTangent);
    result.trim = bendRadius * halfTangent;

    // The elbow starts where the incoming run stops, and turns towards the
    // outgoing direction around a center placed on the inside of the corner.
    const Vec3 start = corner - in * result.trim;
    const Vec3 inwards = Normalize(out - in * Dot(in, out));

    Frame frame;
    frame.origin = start + inwards * bendRadius;
    frame.xAxis = inwards * -1.0;
    frame.yAxis = in;
    frame.zAxis = Cross(frame.xAxis, frame.yAxis);

    result.hasElbow = true;
    result.elbow = {frame, Torus{bendRadius, spec.radius, turn}};
    return result;
}

}  // namespace

std::vector<Solid> BuildPipeSolids(const std::vector<Vec3>& input, const PipeSpec& spec) {
    // Repeated points would give runs of zero length.
    std::vector<Vec3> points;
    for (const Vec3& point : input) {
        if (points.empty() || Length(point - points.back()) > kMinLength) {
            points.push_back(point);
        }
    }

    std::vector<Solid> solids;
    if (points.size() < 2) {
        return solids;
    }

    // One corner per point; the two ends of the line have none.
    std::vector<Corner> corners(points.size());
    for (std::size_t i = 1; i + 1 < points.size(); ++i) {
        corners[i] = MakeCorner(points[i - 1], points[i], points[i + 1], spec);
    }

    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const Vec3 direction = Normalize(points[i + 1] - points[i]);
        const double length =
            Length(points[i + 1] - points[i]) - corners[i].trim - corners[i + 1].trim;
        if (length > kMinLength) {
            solids.push_back({Frame::Along(points[i] + direction * corners[i].trim, direction),
                              Cylinder{spec.radius, length}});
        }
        if (corners[i + 1].hasElbow) {
            solids.push_back(corners[i + 1].elbow);
        }
    }
    return solids;
}

std::vector<RoutePiece> RoutePieces(const std::vector<Vec3>& input, const PipeSpec& spec) {
    std::vector<RoutePiece> pieces;
    for (const Solid& solid : BuildPipeSolids(input, spec)) {
        if (const Cylinder* pipe = std::get_if<Cylinder>(&solid.geometry)) {
            pieces.push_back({false, pipe->height, 0.0});
        } else if (const Torus* elbow = std::get_if<Torus>(&solid.geometry)) {
            pieces.push_back({true, 0.0, elbow->sweepAngle});
        }
    }
    return pieces;
}

namespace {

const double kFlangeThickness = 30.0;
const double kFlangeOverhang = 1.5;  // flange radius / pipe radius
const double kSamePoint = 1.0;       // millimeters

bool OnNozzle(const Scene& scene, Vec3 point) {
    for (const SceneObject& object : scene.Objects()) {
        for (const Nozzle& nozzle : object.nozzles) {
            if (Length(nozzle.position - point) < kSamePoint) {
                return true;
            }
        }
    }
    return false;
}

// A flange at "end", its thickness taken on the pipe that goes "towards".
Solid Flange(Vec3 end, Vec3 towards, const PipeSpec& spec) {
    return {Frame::Along(end, towards - end),
            Cylinder{spec.radius * kFlangeOverhang, kFlangeThickness}};
}

}  // namespace

SceneObject MakePipeLine(const std::vector<Vec3>& points, const PipeSpec& spec,
                         const std::wstring& size, const std::wstring& tag, COLORREF color,
                         const Scene& scene) {
    SceneObject line;
    line.color = color;
    line.solids = BuildPipeSolids(points, spec);
    if (line.solids.empty()) {
        return line;
    }

    PipeData data;
    data.tag = tag;
    data.size = size;
    data.spec = spec;
    data.points = points;
    data.startConnected = OnNozzle(scene, points.front());
    data.endConnected = OnNozzle(scene, points.back());
    if (data.startConnected) {
        line.solids.push_back(Flange(points.front(), points[1], spec));
    }
    if (data.endConnected) {
        line.solids.push_back(Flange(points.back(), points[points.size() - 2], spec));
    }
    line.pipe = std::move(data);
    return line;
}
