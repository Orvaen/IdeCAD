#pragma once

#include "geometry/scene_meshes.h"
#include "math/vec3.h"
#include "model/scene.h"

// The smallest sphere-like volume around everything in the scene: its center
// and the distance to its farthest corner. Returns false for an empty scene.
bool SceneBounds(const Scene& scene, SceneMeshes& meshes, Vec3& center, double& radius);
