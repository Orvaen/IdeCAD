#pragma once

#include <string>

#include "model/scene.h"
#include "render/ui_canvas.h"

// Draws the isometric drawing of one pipe line on a sheet of paper: the route as a single line seen in
// isometric projection (north to the upper right), the length of each run,
// the levels of its ends, and the list of material.
// What the title block says besides the line itself.
struct IsoSheetInfo {
    std::wstring project;  // name of the project the line belongs to
    std::wstring drawnBy;  // who is signed in
};

// The sheet in its own units (an A3 sheet in landscape): the window that
// shows it and the files written from it scale them as they need.
const float kIsoSheetWidth = 1414.0f;
const float kIsoSheetHeight = 1000.0f;

// The paper fills the rectangle exactly.
void DrawIsoSheet(UiCanvas& canvas, const PipeData& line, const IsoSheetInfo& info, float left,
                  float top, float right, float bottom);
