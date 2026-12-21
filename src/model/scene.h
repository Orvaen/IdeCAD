#pragma once

#include <windows.h>

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "math/frame.h"
#include "model/pipe_spec.h"

// The basic shapes. Each is described in the frame of its solid;
// lengths are in model units (millimeters).

// Centered on the frame origin.
struct Box {
    double sizeX = 0.0;
    double sizeY = 0.0;
    double sizeZ = 0.0;
};

// Stands on the frame origin and rises along the frame's Z axis.
struct Cylinder {
    double radius = 0.0;
    double height = 0.0;
};

// Like a cylinder whose two ends have different radii (a cone when one of
// them is zero). Used for reducers and tank heads.
struct Cone {
    double bottomRadius = 0.0;
    double topRadius = 0.0;
    double height = 0.0;
};

// A ring around the frame's Z axis, or a part of it: the sweep starts on the
// frame's X axis and turns towards its Y axis. A quarter of a torus is an elbow.
struct Torus {
    double ringRadius = 0.0;  // from the center to the middle of the tube
    double tubeRadius = 0.0;
    double sweepAngle = 6.283185307179586;  // radians; a full turn by default
};

using Geometry = std::variant<Box, Cylinder, Cone, Torus>;

// One shape placed in the model.
struct Solid {
    Frame frame;
    Geometry geometry;
};

// A place where a pipe connects to a piece of equipment.
struct Nozzle {
    Vec3 position;   // center of the face the pipe starts from
    Vec3 direction;  // pointing away from the equipment, of length 1
};

// What a pipe line is, beyond its shape: this is what isometric drawings and
// lists of material are made from.
struct PipeData {
    std::wstring tag;          // line number, e.g. "L-001"
    std::wstring size;         // nominal size, e.g. "DN 200"
    PipeSpec spec;
    std::vector<Vec3> points;  // the route: ends and corners, on the centerline
    bool startConnected = false;  // flanged to a nozzle at the first point
    bool endConnected = false;    // ... at the last point
};

// One thing of the model, selected as a whole: a tank, a pipe line, a pump...
// It is made of one or several solids.
struct SceneObject {
    std::vector<Solid> solids;
    COLORREF color = RGB(0xB8, 0xB6, 0xC2);
    std::vector<Nozzle> nozzles;
    std::optional<PipeData> pipe;  // set for pipe lines only
};

// Everything in the model, independent of how it is displayed.
class Scene {
public:
    void Add(SceneObject object) {
        objects_.push_back(std::move(object));
        ids_.push_back(++lastId_);
        ++revision_;
    }

    void Remove(std::size_t index) {
        if (index < objects_.size()) {
            objects_.erase(objects_.begin() + static_cast<std::ptrdiff_t>(index));
            ids_.erase(ids_.begin() + static_cast<std::ptrdiff_t>(index));
            ++revision_;
        }
    }

    const std::vector<SceneObject>& Objects() const { return objects_; }

    // A number that identifies the object at "index" for as long as it is in
    // the scene, whatever is added or removed around it.
    unsigned long long Id(std::size_t index) const { return ids_[index]; }

    // Changes every time the content changes: lets the renderer know when
    // its copy on the graphics card is out of date.
    unsigned long long Revision() const { return revision_; }

private:
    std::vector<SceneObject> objects_;
    std::vector<unsigned long long> ids_;  // one per object, same order
    unsigned long long lastId_ = 0;
    unsigned long long revision_ = 0;
};
