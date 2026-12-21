#pragma once

#include <cmath>
#include <optional>

#include "math/ray.h"
#include "math/vec3.h"

// Helpers shared by the commands that place points with the mouse.

// Coordinates of placed points are multiples of this (millimeters). One value
// for the whole application, set from the Options window.
inline double& SnapStep() {
    static double step = 50.0;
    return step;
}

// Points farther than this many times the distance of the camera's target
// are refused: near the horizon, one pixel covers kilometers.
inline constexpr double kMaxReach = 20.0;

inline double SnapToStep(double value) {
    return std::round(value / SnapStep()) * SnapStep();
}

// Where a line of sight crosses the horizontal plane at a given level.
inline std::optional<Vec3> OnLevel(const Ray& ray, double level) {
    if (ray.direction.z == 0.0) {
        return std::nullopt;
    }
    const double t = (level - ray.origin.z) / ray.direction.z;
    if (t <= 0.0 || t > kMaxReach) {
        return std::nullopt;  // behind the viewer, or too far to aim at
    }
    return ray.origin + ray.direction * t;
}
