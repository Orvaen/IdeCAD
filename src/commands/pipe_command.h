#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "math/ray.h"
#include "math/vec3.h"
#include "model/pipe_route.h"
#include "model/scene.h"

// The interactive drawing of a pipe line: the user places points one after
// the other, and the line follows the cursor until the next click.
//
// Points snap to a 50 mm step. A new point stays at the level of the previous
// one and, in ortho mode, in line with it along X or Y; in "vertical" mode it
// moves straight up or down from it instead. Near a nozzle, the point snaps
// onto it.
class PipeCommand {
public:
    bool Active() const { return active_; }

    // Dimensions of the line being drawn and of the next ones.
    void SetSpec(const PipeSpec& spec) {
        spec_ = spec;
        ++revision_;
    }

    // Changes every time what Preview() shows changes: tells when the view
    // must be drawn again.
    unsigned long long Revision() const { return revision_; }
    std::size_t PointCount() const { return points_.size(); }
    const std::vector<Vec3>& Points() const { return points_; }

    // Ortho mode (F8 in AutoCAD): keeps each run parallel to the X or Y axis.
    bool Ortho() const { return ortho_; }
    void SetOrtho(bool ortho) { ortho_ = ortho; }

    void Start();
    void Cancel();

    // Moves the point that follows the cursor. "ray" is the line of sight
    // through the cursor.
    void MoveCursor(const Ray& ray, bool vertical);
    // Puts that point on a nozzle instead: the line connects to it.
    void SnapTo(const Nozzle& nozzle);
    // Puts it on an exact point found by the caller (on another line).
    void SnapPoint(Vec3 point);
    // Fixes the point under the cursor as the next point of the line.
    void AddPoint();
    void RemoveLastPoint();

    // Points given by typing instead of clicking. Both return false when the
    // point cannot be used (no previous point to measure from, a U-turn...).
    bool AddPointAt(Vec3 point);
    // "distance" from the last point, towards the cursor.
    bool AddPointAtDistance(double distance);

    // Level of a line started in empty space.
    double Elevation() const { return elevation_; }
    void SetElevation(double elevation) { elevation_ = elevation; }

    // The last point placed and the point under the cursor, if any.
    std::optional<Vec3> LastPoint() const {
        return points_.empty() ? std::nullopt : std::optional<Vec3>(points_.back());
    }
    std::optional<Vec3> Cursor() const { return cursor_; }

    // Ends the command. Returns the points that were placed.
    std::vector<Vec3> Finish();
    const PipeSpec& Spec() const { return spec_; }

    // What to display while drawing: the line so far, extended to the cursor.
    std::optional<SceneObject> Preview(COLORREF color) const;

private:
    std::optional<Vec3> Locate(const Ray& ray, bool vertical) const;
    bool TurnsBack(Vec3 point) const;
    void SetCursor(Vec3 point, std::optional<Vec3> snapDirection);

    bool active_ = false;
    unsigned long long revision_ = 0;
    bool ortho_ = true;
    double elevation_ = 500.0;
    PipeSpec spec_;
    std::vector<Vec3> points_;
    std::optional<Vec3> cursor_;
    std::optional<Vec3> snapDirection_;  // set while the cursor is on a nozzle
};
