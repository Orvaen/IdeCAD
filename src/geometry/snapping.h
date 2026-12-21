#pragma once

#include <optional>

#include "math/ray.h"
#include "model/scene.h"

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
