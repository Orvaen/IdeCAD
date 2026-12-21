#include "render/ground_grid.h"

#include <cmath>

namespace {

// Number of grid lines on each side of the center.
const int kHalfLineCount = 200;
// One grid line out of this many is a major line.
const int kMajorEvery = 10;
// Height of the Z axis, in grid steps.
const int kVerticalAxisSteps = 100;

struct Color {
    float r, g, b;
};

Color ToColor(COLORREF color) {
    return {GetRValue(color) / 255.0f, GetGValue(color) / 255.0f, GetBValue(color) / 255.0f};
}

void AddLine(std::vector<FlatVertex>& vertices, double x1, double y1, double z1,
             double x2, double y2, double z2, Color color) {
    vertices.push_back({static_cast<float>(x1), static_cast<float>(y1), static_cast<float>(z1),
                        color.r, color.g, color.b});
    vertices.push_back({static_cast<float>(x2), static_cast<float>(y2), static_cast<float>(z2),
                        color.r, color.g, color.b});
}

}  // namespace

void BuildGroundGrid(const OrbitCamera& camera, const AppConfig& config, GroundGrid& grid) {
    // The grid is laid out around the ground point in the middle of the view,
    // or under the camera's target when the view does not show the ground.
    Vec3 focus;
    double viewingDistance = camera.distance;
    if (camera.GroundPoint(0.0, 0.0, 1, focus)) {
        viewingDistance = Length(focus - camera.Eye());
    } else {
        focus = camera.target;
    }

    // Grid step in model units: a tenth of the power of ten just below the
    // viewing distance, so the spacing on screen stays in the same range.
    const double step = std::pow(10.0, std::floor(std::log10(viewingDistance))) / kMajorEvery;
    const double majorStep = step * kMajorEvery;
    const double half = step * kHalfLineCount;

    // The grid follows the view, by whole major steps so lines do not slide.
    const double centerX = std::round(focus.x / majorStep) * majorStep;
    const double centerY = std::round(focus.y / majorStep) * majorStep;

    // The fade is centered on the exact focus point, so it moves smoothly, and
    // ends before the edge of the grid whatever the rounding of the center.
    grid.fadeCenter[0] = static_cast<float>(focus.x);
    grid.fadeCenter[1] = static_cast<float>(focus.y);
    grid.fadeEnd = static_cast<float>(half - majorStep);
    grid.fadeStart = grid.fadeEnd * 0.35f;

    // The lines only change when the grid jumps to another center or scale.
    if (grid.built && grid.builtStep == step && grid.builtCenterX == centerX &&
        grid.builtCenterY == centerY) {
        return;
    }
    grid.built = true;
    grid.builtStep = step;
    grid.builtCenterX = centerX;
    grid.builtCenterY = centerY;
    grid.vertices.clear();

    // Axes first: where a grid line crosses an axis, the first one drawn wins.
    if (std::abs(centerY) <= half) {
        AddLine(grid.vertices, centerX - half, 0.0, 0.0, centerX + half, 0.0, 0.0,
                ToColor(config.axisX));
    }
    if (std::abs(centerX) <= half) {
        AddLine(grid.vertices, 0.0, centerY - half, 0.0, 0.0, centerY + half, 0.0,
                ToColor(config.axisY));
    }
    AddLine(grid.vertices, 0.0, 0.0, 0.0, 0.0, 0.0, step * kVerticalAxisSteps,
            ToColor(config.axisZ));

    const Color minor = ToColor(config.gridMinor);
    const Color major = ToColor(config.gridMajor);

    for (int i = -kHalfLineCount; i <= kHalfLineCount; ++i) {
        // Index of the line counted from the model origin.
        const long long column = std::llround((centerX + i * step) / step);
        const long long row = std::llround((centerY + i * step) / step);

        // Line 0 is left out: the axis is drawn there.
        if (column != 0) {
            const double x = column * step;
            AddLine(grid.vertices, x, centerY - half, 0.0, x, centerY + half, 0.0,
                    column % kMajorEvery == 0 ? major : minor);
        }
        if (row != 0) {
            const double y = row * step;
            AddLine(grid.vertices, centerX - half, y, 0.0, centerX + half, y, 0.0,
                    row % kMajorEvery == 0 ? major : minor);
        }
    }
}
