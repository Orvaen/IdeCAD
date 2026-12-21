#pragma once

#include <cmath>

#include "math/vec3.h"

// A position and an orientation in the model: an origin and three
// perpendicular unit axes. Shapes are described in their own frame.
struct Frame {
    Vec3 origin;
    Vec3 xAxis = {1.0, 0.0, 0.0};
    Vec3 yAxis = {0.0, 1.0, 0.0};
    Vec3 zAxis = {0.0, 0.0, 1.0};

    // A frame at "origin" whose Z axis points along "direction". The two
    // other axes are chosen automatically.
    static Frame Along(Vec3 origin, Vec3 direction) {
        Frame frame;
        frame.origin = origin;
        frame.zAxis = Normalize(direction);
        // Any vector not parallel to Z works as a starting point.
        const Vec3 helper = std::abs(frame.zAxis.z) < 0.9 ? Vec3{0.0, 0.0, 1.0} : Vec3{1.0, 0.0, 0.0};
        frame.xAxis = Normalize(Cross(helper, frame.zAxis));
        frame.yAxis = Cross(frame.zAxis, frame.xAxis);
        return frame;
    }

    // From coordinates in this frame to coordinates in the model.
    Vec3 Point(double x, double y, double z) const {
        return origin + xAxis * x + yAxis * y + zAxis * z;
    }
    Vec3 Direction(double x, double y, double z) const {
        return xAxis * x + yAxis * y + zAxis * z;
    }
};
