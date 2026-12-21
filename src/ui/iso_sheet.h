#pragma once

#include "model/scene.h"
#include "render/ui_canvas.h"

// Draws the isometric drawing of one pipe line on a sheet of paper that
// fills the given area of the window: the route as a single line seen in
// isometric projection (north to the upper right), the length of each run,
// the levels of its ends, and the list of material.
void DrawIsoSheet(UiCanvas& canvas, const PipeData& line, float left, float top, float right,
                  float bottom);
