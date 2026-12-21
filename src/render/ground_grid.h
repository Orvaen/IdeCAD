#pragma once

#include <vector>

#include "core/config.h"
#include "render/flat_pipeline.h"
#include "view/camera.h"

// The reference drawn in an empty scene: a grid on the ground (the Z = 0
// plane) and the X, Y, Z axes through the origin.
struct GroundGrid {
    std::vector<FlatVertex> vertices;
    // Where the lines fade into the background: see FlatFrameConstants.
    float fadeCenter[2] = {0.0f, 0.0f};
    float fadeStart = 0.0f;
    float fadeEnd = 0.0f;

    // What "vertices" were built for: they are kept while this does not change.
    bool built = false;
    double builtStep = 0.0;
    double builtCenterX = 0.0;
    double builtCenterY = 0.0;
};

// Rebuilds the grid around the point the camera looks at. Its spacing follows
// the zoom by powers of ten, with a stronger line every ten.
void BuildGroundGrid(const OrbitCamera& camera, const AppConfig& config, GroundGrid& grid);
