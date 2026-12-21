#pragma once

#include <cstddef>
#include <optional>

#include "geometry/scene_meshes.h"
#include "math/ray.h"
#include "model/scene.h"

// What a ray meets first in the scene.
struct PickHit {
    std::size_t object;  // position in Scene::Objects()
    double distance;     // along the ray, in multiples of its direction
};

std::optional<PickHit> PickScene(const Scene& scene, SceneMeshes& meshes, const Ray& ray);

// Only the object, to select what is under the cursor.
std::optional<std::size_t> PickObject(const Scene& scene, SceneMeshes& meshes, const Ray& ray);
