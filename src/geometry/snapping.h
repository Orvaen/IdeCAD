#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "math/ray.h"
#include "model/scene.h"

// Finds the point of a pipe line that a line of sight passes closest to: on
// a run, at a whole number of "step" from its start, or one of its two ends.
// A new line started or ended there is a branch, or goes on from that line.
// The same on one route: "points", its first "runs" runs only. "nearest" and
// "nearestMiss" are replaced when a point of it is closer than what they hold.
inline void NearestOnRoute(const std::vector<Vec3>& points, std::size_t runs, const Ray& ray,
                           double step, std::optional<Vec3>& nearest, double& nearestMiss) {
    const double raySquared = Dot(ray.direction, ray.direction);
    for (std::size_t i = 0; i + 1 < points.size() && i < runs; ++i) {
        const double length = Length(points[i + 1] - points[i]);
        if (length < 1e-6) {
            continue;
        }
        const Vec3 axis = (points[i + 1] - points[i]) * (1.0 / length);
        // Where the run comes closest to the line of sight.
        const Vec3 w = points[i] - ray.origin;
        const double b = Dot(axis, ray.direction);
        const double denominator = raySquared - b * b;
        if (denominator < 1e-12) {
            continue;
        }
        const double closest =
            (b * Dot(ray.direction, w) - raySquared * Dot(axis, w)) / denominator;
        double along = std::clamp(std::round(closest / step) * step, 0.0, length);
        if (closest > length - step / 2.0) {
            along = length;
        }
        const Vec3 point = points[i] + axis * along;
        const Vec3 offset = point - ray.origin;
        const double t = Dot(offset, ray.direction) / raySquared;
        if (t <= 0.0) {
            continue;
        }
        const double miss = Length(offset - ray.direction * t) / t;
        if (miss <= nearestMiss) {
            nearest = point;
            nearestMiss = miss;
        }
    }
}

inline std::optional<Vec3> NearestPipePoint(const Scene& scene, const Ray& ray, double tolerance,
                                            double step) {
    std::optional<Vec3> nearest;
    double nearestMiss = tolerance;
    for (const SceneObject& object : scene.Objects()) {
        if (object.pipe) {
            NearestOnRoute(object.pipe->points, object.pipe->points.size(), ray, step, nearest,
                           nearestMiss);
        }
    }
    return nearest;
}

// Finds the nozzle of the scene that a line of sight passes closest to.
// "tolerance" is how far it may pass from the nozzle, per unit of distance
// along the ray (a number of pixels times the size of a pixel at the depth
// the ray's direction reaches).
inline std::optional<Nozzle> NearestNozzle(const Scene& scene, const Ray& ray, double tolerance) {
    std::optional<Nozzle> nearest;
    double nearestMiss = tolerance;
    const double raySquared = Dot(ray.direction, ray.direction);
    for (const SceneObject& object : scene.Objects()) {
        for (const Nozzle& nozzle : object.nozzles) {
            const Vec3 offset = nozzle.position - ray.origin;
            const double t = Dot(offset, ray.direction) / raySquared;
            if (t <= 0.0) {
                continue;  // behind the viewer
            }
            const double miss = Length(offset - ray.direction * t) / t;
            if (miss <= nearestMiss) {
                nearest = nozzle;
                nearestMiss = miss;
            }
        }
    }
    return nearest;
}
