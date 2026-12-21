#include "ui/icons.h"

#include <cmath>

#include "ui/theme.h"

namespace {

using Corners = std::vector<std::pair<float, float>>;

// A cube seen from a corner. Faces listed in "filled" are colored: this is
// how the standard views tell which side of the model they show.
enum CubeFace { kTop = 1, kLeft = 2, kRight = 4 };

void DrawCube(UiCanvas& canvas, float x, float y, int filled) {
    const std::pair<float, float> top = {x + 16, y + 3}, upperRight = {x + 27, y + 9.5f},
                                  lowerRight = {x + 27, y + 22.5f}, bottom = {x + 16, y + 29},
                                  lowerLeft = {x + 5, y + 22.5f}, upperLeft = {x + 5, y + 9.5f},
                                  center = {x + 16, y + 16};
    const Corners topFace = {top, upperRight, center, upperLeft};
    const Corners leftFace = {upperLeft, center, bottom, lowerLeft};
    const Corners rightFace = {center, upperRight, lowerRight, bottom};

    if (filled & kTop) canvas.FillPolygon(topFace, theme::kAccent);
    if (filled & kLeft) canvas.FillPolygon(leftFace, theme::kAccent);
    if (filled & kRight) canvas.FillPolygon(rightFace, theme::kAccent);

    canvas.StrokePolygon(topFace, theme::kText, 1.2f);
    canvas.StrokePolygon(leftFace, theme::kText, 1.2f);
    canvas.StrokePolygon(rightFace, theme::kText, 1.2f);
}

// A pipe turning through an elbow, with a flange at each end.
void DrawRoutePipe(UiCanvas& canvas, float x, float y) {
    const float width = 6.0f;
    canvas.Line(x + 4, y + 11, x + 16, y + 11, theme::kAccent, width);
    canvas.Line(x + 15, y + 11, x + 20, y + 12.5f, theme::kAccent, width);
    canvas.Line(x + 19, y + 12, x + 22.5f, y + 15, theme::kAccent, width);
    canvas.Line(x + 22, y + 14, x + 23, y + 19, theme::kAccent, width);
    canvas.Line(x + 23, y + 18, x + 23, y + 27, theme::kAccent, width);
    canvas.Line(x + 4, y + 5, x + 4, y + 17, theme::kText, 2.0f);
    canvas.Line(x + 17, y + 28, x + 29, y + 28, theme::kText, 2.0f);
}

// An eraser resting on the line it rubs out.
void DrawErase(UiCanvas& canvas, float x, float y) {
    const Corners body = {{x + 15, y + 4}, {x + 27, y + 13}, {x + 17, y + 26}, {x + 5, y + 17}};
    const Corners tip = {{x + 5, y + 17}, {x + 10, y + 10.5f}, {x + 22, y + 19.5f}, {x + 17, y + 26}};
    canvas.FillPolygon(tip, theme::kAccent);
    canvas.StrokePolygon(body, theme::kText, 1.2f);
    canvas.Line(x + 4, y + 28.5f, x + 28, y + 28.5f, theme::kText, 1.5f);
}

// A magnifying glass with a cross: fit the whole model in the view.
void DrawZoomExtents(UiCanvas& canvas, float x, float y) {
    canvas.StrokeEllipse(x + 13, y + 13, 8.5f, 8.5f, theme::kText, 1.8f);
    canvas.Line(x + 19.5f, y + 19.5f, x + 27.5f, y + 27.5f, theme::kText, 3.0f);
    canvas.Line(x + 9, y + 13, x + 17, y + 13, theme::kAccent, 1.8f);
    canvas.Line(x + 13, y + 9, x + 13, y + 17, theme::kAccent, 1.8f);
}

// A vertical tank on its legs, with a nozzle on the side.
void DrawEquipment(UiCanvas& canvas, float x, float y) {
    const Corners head = {{x + 8, y + 9}, {x + 15, y + 3}, {x + 22, y + 9}};
    canvas.FillPolygon(head, theme::kAccent);
    canvas.StrokePolygon(head, theme::kText, 1.2f);
    canvas.StrokeRect(x + 8, y + 9, x + 23, y + 25, theme::kText, 1.2f);
    canvas.Line(x + 10.5f, y + 25, x + 10.5f, y + 29, theme::kText, 1.5f);
    canvas.Line(x + 20.5f, y + 25, x + 20.5f, y + 29, theme::kText, 1.5f);
    canvas.Line(x + 23, y + 16, x + 28, y + 16, theme::kAccent, 4.0f);
    canvas.Line(x + 28.5f, y + 12, x + 28.5f, y + 20, theme::kText, 2.0f);
}

// A pipe line as an isometric drawing shows it, on a sheet with a dimension.
void DrawQuickIso(UiCanvas& canvas, float x, float y) {
    canvas.StrokeRect(x + 3, y + 3, x + 29, y + 29, theme::kText, 1.2f);
    canvas.Line(x + 7, y + 20, x + 15, y + 24, theme::kAccent, 2.5f);
    canvas.Line(x + 15, y + 24, x + 15, y + 13, theme::kAccent, 2.5f);
    canvas.Line(x + 15, y + 13, x + 25, y + 8, theme::kAccent, 2.5f);
    canvas.Line(x + 19, y + 16, x + 19, y + 25, theme::kText, 1.0f);
    canvas.Line(x + 17, y + 16, x + 21, y + 16, theme::kText, 1.0f);
    canvas.Line(x + 17, y + 25, x + 21, y + 25, theme::kText, 1.0f);
}

// A gear wheel.
void DrawOptions(UiCanvas& canvas, float x, float y) {
    const float cx = x + 16, cy = y + 16;
    for (int tooth = 0; tooth < 8; ++tooth) {
        const float angle = tooth * 0.7853982f;
        const float dx = std::cos(angle), dy = std::sin(angle);
        canvas.Line(cx + dx * 8, cy + dy * 8, cx + dx * 12.5f, cy + dy * 12.5f, theme::kText, 4.0f);
    }
    canvas.StrokeEllipse(cx, cy, 8.0f, 8.0f, theme::kText, 3.0f);
    canvas.StrokeEllipse(cx, cy, 3.0f, 3.0f, theme::kAccent, 2.0f);
}

// A sheet with a folded corner and a plus sign: a new project.
void DrawProjectNew(UiCanvas& canvas, float x, float y) {
    const Corners sheet = {{x + 7, y + 3}, {x + 19, y + 3}, {x + 25, y + 9}, {x + 25, y + 29},
                           {x + 7, y + 29}};
    canvas.StrokePolygon(sheet, theme::kText, 1.2f);
    canvas.Line(x + 19, y + 3, x + 19, y + 9, theme::kText, 1.2f);
    canvas.Line(x + 19, y + 9, x + 25, y + 9, theme::kText, 1.2f);
    canvas.Line(x + 11, y + 19, x + 21, y + 19, theme::kAccent, 2.5f);
    canvas.Line(x + 16, y + 14, x + 16, y + 24, theme::kAccent, 2.5f);
}

// An open folder.
void DrawProjectOpen(UiCanvas& canvas, float x, float y) {
    const Corners back = {{x + 4, y + 26}, {x + 4, y + 7}, {x + 12, y + 7}, {x + 15, y + 10},
                          {x + 25, y + 10}, {x + 25, y + 14}};
    const Corners front = {{x + 4, y + 26}, {x + 9, y + 14}, {x + 29, y + 14}, {x + 24, y + 26}};
    canvas.FillPolygon(front, theme::kAccent);
    canvas.StrokePolygon(front, theme::kText, 1.2f);
    for (std::size_t i = 0; i + 1 < back.size(); ++i) {
        canvas.Line(back[i].first, back[i].second, back[i + 1].first, back[i + 1].second,
                    theme::kText, 1.2f);
    }
}

// A disk: save.
void DrawProjectSave(UiCanvas& canvas, float x, float y) {
    const Corners body = {{x + 4, y + 4}, {x + 23, y + 4}, {x + 28, y + 9}, {x + 28, y + 28},
                          {x + 4, y + 28}};
    canvas.StrokePolygon(body, theme::kText, 1.2f);
    canvas.FillRect(x + 9, y + 4, x + 21, y + 11, theme::kAccent);
    canvas.StrokeRect(x + 9, y + 4, x + 21, y + 11, theme::kText, 1.2f);
    canvas.StrokeRect(x + 9, y + 17, x + 23, y + 28, theme::kText, 1.2f);
}

}  // namespace

void DrawIcon(UiCanvas& canvas, Icon icon, float x, float y) {
    switch (icon) {
        case Icon::RoutePipe:       DrawRoutePipe(canvas, x, y); break;
        case Icon::Erase:           DrawErase(canvas, x, y); break;
        case Icon::ViewTop:         DrawCube(canvas, x, y, kTop); break;
        case Icon::ViewFront:       DrawCube(canvas, x, y, kLeft); break;
        case Icon::ViewRight:       DrawCube(canvas, x, y, kRight); break;
        case Icon::ViewSwIsometric: DrawCube(canvas, x, y, kTop | kLeft); break;
        case Icon::ViewSeIsometric: DrawCube(canvas, x, y, kTop | kRight); break;
        case Icon::ZoomExtents:     DrawZoomExtents(canvas, x, y); break;
        case Icon::Equipment:       DrawEquipment(canvas, x, y); break;
        case Icon::QuickIso:        DrawQuickIso(canvas, x, y); break;
        case Icon::Options:         DrawOptions(canvas, x, y); break;
        case Icon::ProjectNew:      DrawProjectNew(canvas, x, y); break;
        case Icon::ProjectOpen:     DrawProjectOpen(canvas, x, y); break;
        case Icon::ProjectSave:     DrawProjectSave(canvas, x, y); break;
    }
}
