#pragma once

#include "render/ui_canvas.h"

// The pictograms of the ribbon buttons. They are drawn from lines and shapes
// rather than loaded from image files, so they stay sharp and follow the theme.
enum class Icon {
    RoutePipe,
    Erase,
    ViewTop,
    ViewFront,
    ViewRight,
    ViewSwIsometric,
    ViewSeIsometric,
    ZoomExtents,
    Equipment,
    QuickIso,
    Options,
    ProjectNew,
    ProjectOpen,
    ProjectSave,
};

// Side of the square an icon is drawn in, in pixels.
const float kIconSize = 32.0f;

// Draws an icon with its top-left corner at (x, y).
void DrawIcon(UiCanvas& canvas, Icon icon, float x, float y);
