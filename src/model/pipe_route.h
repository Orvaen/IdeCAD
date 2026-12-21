#pragma once

#include <vector>

#include "math/vec3.h"
#include "model/pipe_spec.h"
#include "model/scene.h"


// Builds the solids of a pipe line that goes through "points" in order:
// a straight run between two points and an elbow at every change of
// direction. Elbows are made tighter where the runs are too short for them.
std::vector<Solid> BuildPipeSolids(const std::vector<Vec3>& points, const PipeSpec& spec);

// One section of a route, as it is fabricated: a straight piece of pipe
// between two elbows (or ends), or the elbow at a corner.
struct RoutePiece {
    bool elbow = false;
    double length = 0.0;  // cut length of a straight piece
    double angle = 0.0;   // turn of an elbow, in radians
};
std::vector<RoutePiece> RoutePieces(const std::vector<Vec3>& points, const PipeSpec& spec);

// Builds a complete pipe line object: shape and data. A line that starts or
// ends on a nozzle of "scene" gets a flange there.
SceneObject MakePipeLine(const std::vector<Vec3>& points, const PipeSpec& spec,
                         const std::wstring& size, const std::wstring& tag, COLORREF color,
                         const Scene& scene);
