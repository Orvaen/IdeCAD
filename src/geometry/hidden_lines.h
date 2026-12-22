#pragma once

#include <vector>

#include "math/vec3.h"
#include "model/scene.h"

// Line drawings of the model, as on paper: the edges of the solids seen
// from one direction without perspective, those hidden by other solids left
// out. This is what the views of an assembly sheet are made of.

struct ViewLine {
    float x1, y1, x2, y2;
};

// One view. Coordinates are model units (millimeters) along the "right" and
// "up" directions it was asked with; Y points up.
struct LineView {
    Vec3 right;
    Vec3 up;
    std::vector<ViewLine> lines;
    // The rectangle around everything drawn; all zero for an empty view.
    double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;

    double Width() const { return maxX - minX; }
    double Height() const { return maxY - minY; }
    // Where a point of the model is in the view.
    double X(Vec3 point) const { return Dot(point, right); }
    double Y(Vec3 point) const { return Dot(point, up); }
};

// Draws the objects seen with "right" to the right and "up" to the top (two
// perpendicular directions of length 1): the eye is on the side of
// right x up, infinitely far.
LineView DrawHiddenLines(const std::vector<const SceneObject*>& objects, Vec3 right, Vec3 up);
