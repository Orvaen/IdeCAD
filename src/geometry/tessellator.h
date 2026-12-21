#pragma once

#include "model/scene.h"
#include "geometry/mesh.h"

// Turns the solids of the model into triangles: the graphics card only draws
// triangles, so round shapes are approximated by many small flat faces.
// Adds the triangles of one object to a mesh.
void AppendObject(const SceneObject& object, Mesh& mesh);
