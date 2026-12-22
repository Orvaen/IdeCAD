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

// Where the line through "origin" along "axis" (of length 1) comes closest
// to a line of sight: the distance along the axis.
inline std::optional<double> ClosestOnLine(Vec3 origin, Vec3 axis, const Ray& ray) {
    const Vec3 w = origin - ray.origin;
    const double b = Dot(axis, ray.direction);
    const double c = Dot(ray.direction, ray.direction);
    const double d = Dot(axis, w);
    const double e = Dot(ray.direction, w);
    const double denominator = c - b * b;
    if (denominator < 1e-12) {
        return std::nullopt;  // looking straight along the line
    }
    return (b * e - c * d) / denominator;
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
