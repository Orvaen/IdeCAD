#include "commands/pipe_command.h"

#include <cmath>

#include "commands/cursor_math.h"

namespace {

// Thickness of the disc shown at the cursor before the line has a length.
const double kMarkerThickness = 30.0;
// Radius of the ring shown on a nozzle the cursor is snapped to, in pipe radii.
const double kSnapRingScale = 2.0;

// The point of an axis through "point" that a line of sight passes closest to.
struct AxisHit {
    double position;  // along the axis, from "point"
    double miss;      // how far the line of sight passes from it, as an angle
};

// "axis" has length 1.
std::optional<AxisHit> AlongAxis(const Ray& ray, Vec3 point, Vec3 axis) {
    const Vec3 offset = point - ray.origin;
    const double axisDotRay = Dot(axis, ray.direction);
    const double raySquared = Dot(ray.direction, ray.direction);
    const double denominator = raySquared - axisDotRay * axisDotRay;
    if (denominator < 1e-9 * raySquared) {
        return std::nullopt;  // looking straight along the axis
    }
    const double axisDotOffset = Dot(axis, offset);
    const double t = (Dot(ray.direction, offset) - axisDotRay * axisDotOffset) / denominator;
    if (t <= 0.0 || t > kMaxReach) {
        return std::nullopt;
    }
    const double position = t * axisDotRay - axisDotOffset;
    const Vec3 gap = point + axis * position - (ray.origin + ray.direction * t);
    return AxisHit{position, Length(gap) / (t * std::sqrt(raySquared))};
}

}  // namespace

void PipeCommand::Start() {
    snapDirection_.reset();
    ++revision_;
    active_ = true;
    points_.clear();
    cursor_.reset();
}

void PipeCommand::Cancel() {
    snapDirection_.reset();
    ++revision_;
    active_ = false;
    points_.clear();
    cursor_.reset();
}

std::optional<Vec3> PipeCommand::Locate(const Ray& ray, bool vertical) const {
    if (points_.empty()) {
        const std::optional<Vec3> hit = OnLevel(ray, elevation_);
        if (!hit) {
            return std::nullopt;
        }
        return Vec3{SnapToStep(hit->x), SnapToStep(hit->y), elevation_};
    }

    const Vec3 last = points_.back();
    if (vertical) {
        const std::optional<AxisHit> hit = AlongAxis(ray, last, {0.0, 0.0, 1.0});
        if (!hit) {
            return std::nullopt;
        }
        return Vec3{last.x, last.y, last.z + SnapToStep(hit->position)};
    }

    if (!ortho_) {
        const std::optional<Vec3> hit = OnLevel(ray, last.z);
        if (!hit) {
            return std::nullopt;
        }
        return Vec3{SnapToStep(hit->x), SnapToStep(hit->y), last.z};
    }

    // Ortho: the run goes along X or Y, whichever axis the cursor is closest
    // to on the screen. Works even when the cursor is above the horizon.
    const std::optional<AxisHit> alongX = AlongAxis(ray, last, {1.0, 0.0, 0.0});
    const std::optional<AxisHit> alongY = AlongAxis(ray, last, {0.0, 1.0, 0.0});
    if (alongX && (!alongY || alongX->miss <= alongY->miss)) {
        return Vec3{last.x + SnapToStep(alongX->position), last.y, last.z};
    }
    if (alongY) {
        return Vec3{last.x, last.y + SnapToStep(alongY->position), last.z};
    }
    return std::nullopt;
}

void PipeCommand::MoveCursor(const Ray& ray, bool vertical) {
    if (!active_) {
        return;
    }
    // When the cursor points at nothing usable, the last position is kept.
    const std::optional<Vec3> point = Locate(ray, vertical);
    if (point && !TurnsBack(*point)) {
        SetCursor(*point, std::nullopt);
    }
}

void PipeCommand::SnapTo(const Nozzle& nozzle) {
    if (active_ && !TurnsBack(nozzle.position)) {
        SetCursor(nozzle.position, nozzle.direction);
    }
}

void PipeCommand::SnapPoint(Vec3 point) {
    if (active_ && !TurnsBack(point)) {
        SetCursor(point, std::nullopt);
    }
}

void PipeCommand::SetCursor(Vec3 point, std::optional<Vec3> snapDirection) {
    const bool same = cursor_ && Length(*cursor_ - point) == 0.0 &&
                      snapDirection_.has_value() == snapDirection.has_value();
    if (!same) {
        cursor_ = point;
        snapDirection_ = snapDirection;
        ++revision_;
    }
}

// A pipe cannot come back over the run it has just made.
bool PipeCommand::TurnsBack(Vec3 point) const {
    if (points_.size() < 2) {
        return false;
    }
    const Vec3 last = points_.back();
    const Vec3 forward = last - points_[points_.size() - 2];
    const Vec3 next = point - last;
    const double lengths = Length(forward) * Length(next);
    return lengths > 0.0 && Dot(forward, next) < -0.999 * lengths;
}

void PipeCommand::AddPoint() {
    if (!active_ || !cursor_) {
        return;
    }
    if (points_.empty() || Length(*cursor_ - points_.back()) > 0.0) {
        points_.push_back(*cursor_);
        ++revision_;
    }
}

bool PipeCommand::AddPointAt(Vec3 point) {
    if (!active_ || TurnsBack(point) ||
        (!points_.empty() && Length(point - points_.back()) == 0.0)) {
        return false;
    }
    points_.push_back(point);
    ++revision_;
    return true;
}

bool PipeCommand::AddPointAtDistance(double distance) {
    if (points_.empty() || !cursor_) {
        return false;
    }
    const Vec3 direction = *cursor_ - points_.back();
    if (Length(direction) == 0.0) {
        return false;
    }
    return AddPointAt(points_.back() + Normalize(direction) * distance);
}

void PipeCommand::RemoveLastPoint() {
    if (active_ && !points_.empty()) {
        points_.pop_back();
        ++revision_;
    }
}

std::vector<Vec3> PipeCommand::Finish() {
    std::vector<Vec3> points = active_ ? points_ : std::vector<Vec3>();
    Cancel();
    return points;
}

std::optional<SceneObject> PipeCommand::Preview(COLORREF color) const {
    if (!active_) {
        return std::nullopt;
    }

    std::vector<Vec3> route = points_;
    if (cursor_) {
        route.push_back(*cursor_);
    }
    if (route.empty()) {
        return std::nullopt;
    }

    SceneObject object{BuildPipeSolids(route, spec_), color};
    if (object.solids.empty()) {
        // Not a line yet: a disc of the pipe's diameter marks the point.
        const Vec3 point = route.back();
        object.solids.push_back({Frame{{point.x, point.y, point.z - kMarkerThickness / 2.0}},
                                 Cylinder{spec_.radius, kMarkerThickness}});
    }
    if (cursor_ && snapDirection_) {
        // A wide ring on the nozzle shows that the line is connected to it.
        object.solids.push_back(
            {Frame::Along(*cursor_ - *snapDirection_ * kMarkerThickness, *snapDirection_),
             Cylinder{spec_.radius * kSnapRingScale, kMarkerThickness}});
    }
    return object;
}
