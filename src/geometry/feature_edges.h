#pragma once

#include <vector>

#include "geometry/mesh.h"

// The edges that give a solid its shape: where two faces meet at an angle,
// and where a surface stops. The triangles a flat face or a smooth round one
// is made of have none between them. Drawn over the shaded solids, they
// tell the faces apart whatever the light.
//
// Adds to "lines" the two ends of each edge: six numbers (x, y, z, x, y, z).
void AppendFeatureEdges(const Mesh& mesh, std::vector<float>& lines);
