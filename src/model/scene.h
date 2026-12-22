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

// A flat outline pushed along the frame's Z axis, from the frame origin:
// steel profiles and plates. The outline is given in the frame's X and Y,
// turning counter-clockwise when seen from the end of the Z axis; it may be
// hollowed (an H, a U) but must not cross itself.
struct Prism {
    std::vector<std::pair<double, double>> outline;
    double height = 0.0;
};

using Geometry = std::variant<Box, Cylinder, Cone, Torus, Prism>;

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
    // What was added on the line, one name each, for the list of material:
    // valves, tees and branches on another line, reducers.
    std::vector<std::wstring> fittings;
};

// A hole drilled through a plate, from the center of the plate.
struct SteelHole {
    double x = 0.0;
    double y = 0.0;
    double diameter = 0.0;
};

// What a piece of structural steel is, beyond its shape: this is what the
// assembly drawings and their list of material are made from.
struct SteelData {
    enum class Kind { Profile, Plate };
    Kind kind = Kind::Profile;
    std::wstring profile;   // "HEB 200", or "PL 15x350x350" for a plate
    std::wstring material;  // "S275"
    // A profile runs from "start" to "end" (the line through the middle of
    // its section), turned by "roll" radians around it.
    Vec3 start;
    Vec3 end;
    double roll = 0.0;
    // A plate lies on the XY plane of "frame", centered on its origin, its
    // thickness rising along Z.
    Frame frame;
    double width = 0.0;   // along the frame's X
    double length = 0.0;  // along the frame's Y
    double thickness = 0.0;
    std::vector<SteelHole> holes;
};

// One thing of the model, selected as a whole: a tank, a pipe line, a pump...
// It is made of one or several solids.
struct SceneObject {
    std::vector<Solid> solids;
    COLORREF color = RGB(0xB8, 0xB6, 0xC2);
    std::vector<Nozzle> nozzles;
    std::optional<PipeData> pipe;  // set for pipe lines only
    std::optional<SteelData> steel;  // set for structural steel only
};

// Moves an object as a whole: its shape and what it is.
inline void Translate(SceneObject& object, Vec3 by) {
    for (Solid& solid : object.solids) {
        solid.frame.origin = solid.frame.origin + by;
    }
    for (Nozzle& nozzle : object.nozzles) {
        nozzle.position = nozzle.position + by;
    }
    if (object.pipe) {
        for (Vec3& point : object.pipe->points) {
            point = point + by;
        }
    }
    if (object.steel) {
        object.steel->start = object.steel->start + by;
        object.steel->end = object.steel->end + by;
        object.steel->frame.origin = object.steel->frame.origin + by;
    }
}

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

    // Moves an object. It gets a new number: what was kept of its shape
    // under the old one is out of date.
    void Move(std::size_t index, Vec3 by) {
        if (index < objects_.size()) {
            Translate(objects_[index], by);
            ids_[index] = ++lastId_;
            ++revision_;
        }
    }
    // Puts another object in the place of one. It gets a new number: what
    // was kept of the shape of the old one is out of date.
    void Replace(std::size_t index, SceneObject object) {
        if (index < objects_.size()) {
            objects_[index] = std::move(object);
            ids_[index] = ++lastId_;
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
