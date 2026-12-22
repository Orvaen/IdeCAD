#include "ui/icons.h"

#include <cmath>
#include <initializer_list>

#include "ui/theme.h"

namespace {

using Corners = std::vector<std::pair<float, float>>;

// The icons are small pictures in colour, as in the ribbons of CAD
// applications: each thing in the colour it has in the model (steel in blue
// grey, plates in ochre, pipes in lilac), with a light side and a dark side
// that give it its volume.
const COLORREF kSteelLight = RGB(0xC3, 0xD2, 0xE2);
const COLORREF kSteel = RGB(0x8C, 0xA3, 0xBB);
const COLORREF kSteelDark = RGB(0x56, 0x6B, 0x82);
const COLORREF kPlateLight = RGB(0xEE, 0xCF, 0x8E);
const COLORREF kPlate = RGB(0xD9, 0xAE, 0x5F);
const COLORREF kPlateDark = RGB(0xA1, 0x7B, 0x36);
const COLORREF kPipeLight = RGB(0xDD, 0xD3, 0xFA);
const COLORREF kPipe = RGB(0xA3, 0x94, 0xD6);
const COLORREF kPipeDark = RGB(0x6E, 0x56, 0x9F);
const COLORREF kPaper = RGB(0xF6, 0xF5, 0xFA);
const COLORREF kPaperShade = RGB(0xC4, 0xC2, 0xD2);
const COLORREF kInk = RGB(0x4A, 0x48, 0x5C);
const COLORREF kBlueLight = RGB(0x8F, 0xC4, 0xFF);
const COLORREF kBlue = RGB(0x4A, 0x97, 0xF0);
const COLORREF kBlueDark = RGB(0x2A, 0x64, 0xBE);
const COLORREF kYellowLight = RGB(0xFB, 0xD9, 0x78);
const COLORREF kYellow = RGB(0xEB, 0xB4, 0x3C);
const COLORREF kYellowDark = RGB(0xB9, 0x86, 0x22);
const COLORREF kGreen = RGB(0x4F, 0xC0, 0x80);
const COLORREF kRed = RGB(0xE8, 0x60, 0x6A);
const COLORREF kHole = RGB(0x2A, 0x2A, 0x30);  // the panel seen through

void Dot(UiCanvas& canvas, float cx, float cy, float radius, COLORREF color) {
    canvas.FillRoundedRect(cx - radius, cy - radius, cx + radius, cy + radius, radius, color);
}

// A cube seen from a corner, lit from the top left. The faces listed in
// "shown" are blue: this is how the standard views tell which side of the
// model they show.
enum CubeFace { kTop = 1, kLeft = 2, kRight = 4 };

void DrawCube(UiCanvas& canvas, float x, float y, int shown) {
    const std::pair<float, float> top = {x + 16, y + 3}, upperRight = {x + 28, y + 9.5f},
                                  lowerRight = {x + 28, y + 22.5f}, bottom = {x + 16, y + 29},
                                  lowerLeft = {x + 4, y + 22.5f}, upperLeft = {x + 4, y + 9.5f},
                                  center = {x + 16, y + 16};
    canvas.FillPolygon({top, upperRight, center, upperLeft},
                       (shown & kTop) ? kBlueLight : kPaper);
    canvas.FillPolygon({upperLeft, center, bottom, lowerLeft},
                       (shown & kLeft) ? kBlue : kPaperShade);
    canvas.FillPolygon({center, upperRight, lowerRight, bottom},
                       (shown & kRight) ? kBlueDark : RGB(0x8E, 0x8C, 0xA0));
    // The three edges that meet at the near corner.
    canvas.Line(center.first, center.second, bottom.first, bottom.second, kHole, 1.0f);
    canvas.Line(center.first, center.second, upperLeft.first, upperLeft.second, kHole, 1.0f);
    canvas.Line(center.first, center.second, upperRight.first, upperRight.second, kHole, 1.0f);
}

// A pipe turning through an elbow, with a flange at each end.
void DrawRoutePipe(UiCanvas& canvas, float x, float y) {
    const Corners run = {{x + 5, y + 11}, {x + 15, y + 11}, {x + 19, y + 12}, {x + 22, y + 15},
                         {x + 23, y + 19}, {x + 23, y + 27}};
    for (std::size_t i = 0; i + 1 < run.size(); ++i) {
        canvas.Line(run[i].first, run[i].second, run[i + 1].first, run[i + 1].second, kPipeDark,
                    9.0f);
    }
    for (std::size_t i = 0; i + 1 < run.size(); ++i) {
        canvas.Line(run[i].first, run[i].second, run[i + 1].first, run[i + 1].second, kPipe,
                    6.0f);
    }
    // The light along the outside of the bend.
    const Corners shine = {{x + 5, y + 9}, {x + 15.5f, y + 9}, {x + 20, y + 10.3f},
                           {x + 23.7f, y + 14}, {x + 25, y + 18.5f}, {x + 25, y + 27}};
    for (std::size_t i = 0; i + 1 < shine.size(); ++i) {
        canvas.Line(shine[i].first, shine[i].second, shine[i + 1].first, shine[i + 1].second,
                    kPipeLight, 1.6f);
    }
    canvas.FillRoundedRect(x + 2, y + 4, x + 6, y + 18, 1.0f, kSteelLight);
    canvas.FillRoundedRect(x + 16, y + 26, x + 30, y + 30, 1.0f, kSteelLight);
}

// An eraser resting on the line it rubs out.
void DrawErase(UiCanvas& canvas, float x, float y) {
    canvas.Line(x + 3, y + 28, x + 29, y + 28, kPaperShade, 1.6f);
    // Its sleeve, then the rubber that sticks out of it.
    canvas.FillPolygon({{x + 16, y + 3}, {x + 28, y + 12}, {x + 22, y + 20}, {x + 10, y + 11}},
                       kBlue);
    canvas.FillPolygon({{x + 16, y + 3}, {x + 28, y + 12}, {x + 26.5f, y + 14}, {x + 14.5f, y + 5}},
                       kBlueLight);
    canvas.FillPolygon({{x + 10, y + 11}, {x + 22, y + 20}, {x + 17, y + 26.5f}, {x + 5, y + 17.5f}},
                       kPaper);
    canvas.FillPolygon(
        {{x + 6.5f, y + 15.5f}, {x + 18.5f, y + 24.5f}, {x + 17, y + 26.5f}, {x + 5, y + 17.5f}},
        kPaperShade);
}

// A valve as on a diagram: two triangles tip to tip, its stem and handwheel.
void DrawValve(UiCanvas& canvas, float x, float y) {
    canvas.Line(x + 1, y + 21, x + 31, y + 21, kBlue, 3.0f);
    canvas.FillPolygon({{x + 5, y + 13}, {x + 16, y + 21}, {x + 5, y + 29}}, kBlueLight);
    canvas.FillPolygon({{x + 27, y + 13}, {x + 16, y + 21}, {x + 27, y + 29}}, kBlueLight);
    canvas.Line(x + 16, y + 21, x + 16, y + 7, kPaperShade, 2.0f);
    canvas.Line(x + 8, y + 6, x + 24, y + 6, kYellowDark, 3.2f);
}

// Four arrows from one point: moving in every direction.
void DrawMove(UiCanvas& canvas, float x, float y) {
    canvas.Line(x + 5, y + 16, x + 27, y + 16, kBlue, 2.4f);
    canvas.Line(x + 16, y + 5, x + 16, y + 27, kBlue, 2.4f);
    canvas.FillPolygon({{x + 16, y + 1}, {x + 21, y + 8}, {x + 11, y + 8}}, kBlueLight);
    canvas.FillPolygon({{x + 16, y + 31}, {x + 21, y + 24}, {x + 11, y + 24}}, kBlueLight);
    canvas.FillPolygon({{x + 1, y + 16}, {x + 8, y + 11}, {x + 8, y + 21}}, kBlueLight);
    canvas.FillPolygon({{x + 31, y + 16}, {x + 24, y + 11}, {x + 24, y + 21}}, kBlueLight);
}

// A magnifying glass over the four corners of what it frames.
void DrawZoomExtents(UiCanvas& canvas, float x, float y) {
    canvas.Line(x + 20, y + 20, x + 28, y + 28, kYellowDark, 5.0f);
    canvas.Line(x + 20.5f, y + 19.5f, x + 28.5f, y + 27.5f, kYellowLight, 1.6f);
    Dot(canvas, x + 13, y + 13, 10.5f, kSteelLight);
    Dot(canvas, x + 13, y + 13, 8.0f, RGB(0x2F, 0x4A, 0x6E));
    Dot(canvas, x + 13, y + 13, 7.0f, RGB(0x3D, 0x66, 0x9C));
    // The corners of the frame, in the glass.
    for (const float sx : {-1.0f, 1.0f}) {
        for (const float sy : {-1.0f, 1.0f}) {
            const float cx = x + 13 + sx * 4.0f, cy = y + 13 + sy * 4.0f;
            canvas.Line(cx, cy, cx - sx * 3.0f, cy, kPaper, 1.6f);
            canvas.Line(cx, cy, cx, cy - sy * 3.0f, kPaper, 1.6f);
        }
    }
}

// A vertical tank on its legs, with a nozzle on the side.
void DrawEquipment(UiCanvas& canvas, float x, float y) {
    canvas.FillRect(x + 8, y + 24, x + 11, y + 30, kSteelDark);
    canvas.FillRect(x + 18, y + 24, x + 21, y + 30, kSteelDark);
    // The nozzle and its flange.
    canvas.FillRect(x + 22, y + 13, x + 28, y + 19, kPipe);
    canvas.FillRect(x + 22, y + 13, x + 28, y + 15, kPipeLight);
    canvas.FillRoundedRect(x + 27, y + 10, x + 30, y + 22, 1.0f, kSteelLight);
    // The shell, round at both ends, lit from the left.
    canvas.FillRoundedRect(x + 5, y + 2, x + 24, y + 27, 6.0f, kSteel);
    canvas.FillRoundedRect(x + 5, y + 2, x + 13, y + 27, 6.0f, kSteelLight);
    canvas.FillRect(x + 10, y + 2.5f, x + 14, y + 26.5f, kSteelLight);
    canvas.FillRoundedRect(x + 19, y + 2, x + 24, y + 27, 4.0f, kSteelDark);
    canvas.FillRect(x + 18, y + 3.2f, x + 20.5f, y + 25.8f, kSteel);
    canvas.Line(x + 5.5f, y + 8.5f, x + 23.5f, y + 8.5f, kSteelDark, 1.0f);
    canvas.Line(x + 5.5f, y + 20.5f, x + 23.5f, y + 20.5f, kSteelDark, 1.0f);
}

// A sheet of paper, lit from the top left, with a corner folded when asked.
void DrawPaper(UiCanvas& canvas, float left, float top, float right, float bottom) {
    canvas.FillRoundedRect(left + 1, top + 1, right + 1, bottom + 1, 1.5f, RGB(0x1C, 0x1C, 0x20));
    canvas.FillRoundedRect(left, top, right, bottom, 1.5f, kPaper);
}

// A pipe line as an isometric drawing shows it, on a sheet with a dimension.
void DrawQuickIso(UiCanvas& canvas, float x, float y) {
    DrawPaper(canvas, x + 3, y + 3, x + 29, y + 29);
    canvas.Line(x + 7, y + 19, x + 15, y + 23, kPipeDark, 3.0f);
    canvas.Line(x + 15, y + 24, x + 15, y + 12, kPipeDark, 3.0f);
    canvas.Line(x + 15, y + 13, x + 25, y + 8, kPipeDark, 3.0f);
    Dot(canvas, x + 15, y + 23.5f, 2.2f, kPipeDark);
    Dot(canvas, x + 15, y + 12.5f, 2.2f, kPipeDark);
    // The dimension of the vertical leg.
    canvas.Line(x + 21, y + 15, x + 21, y + 25, kRed, 1.2f);
    canvas.Line(x + 18.5f, y + 15, x + 23.5f, y + 15, kRed, 1.2f);
    canvas.Line(x + 18.5f, y + 25, x + 23.5f, y + 25, kRed, 1.2f);
}

// A beam lying flat, seen from a corner: its H section in front, its length
// going away behind.
void DrawSteelBeam(UiCanvas& canvas, float x, float y) {
    const float dx = 12.0f, dy = -7.0f;  // from the near end to the far one
    // Bottom flange: what shows of its top, and its side.
    canvas.FillPolygon({{x + 3, y + 24}, {x + 17, y + 24}, {x + 17 + dx, y + 24 + dy},
                        {x + 3 + dx, y + 24 + dy}},
                       kSteelLight);
    canvas.FillPolygon({{x + 17, y + 24}, {x + 17 + dx, y + 24 + dy}, {x + 17 + dx, y + 27 + dy},
                        {x + 17, y + 27}},
                       kSteelDark);
    // The web, seen from its right.
    canvas.FillPolygon({{x + 11.5f, y + 14}, {x + 11.5f + dx, y + 14 + dy},
                        {x + 11.5f + dx, y + 24 + dy}, {x + 11.5f, y + 24}},
                       kSteelDark);
    // Top flange.
    canvas.FillPolygon({{x + 3, y + 11}, {x + 17, y + 11}, {x + 17 + dx, y + 11 + dy},
                        {x + 3 + dx, y + 11 + dy}},
                       kSteelLight);
    canvas.FillPolygon({{x + 17, y + 11}, {x + 17 + dx, y + 11 + dy}, {x + 17 + dx, y + 14 + dy},
                        {x + 17, y + 14}},
                       kSteelDark);
    // The section itself.
    canvas.FillRect(x + 3, y + 11, x + 17, y + 14, kSteel);
    canvas.FillRect(x + 8.5f, y + 14, x + 11.5f, y + 24, kSteel);
    canvas.FillRect(x + 3, y + 24, x + 17, y + 27, kSteel);
}

// A column standing on its base plate, seen from a corner.
void DrawSteelColumn(UiCanvas& canvas, float x, float y) {
    // The plate: its top, then its two sides.
    canvas.FillPolygon({{x + 16, y + 20}, {x + 29, y + 24.5f}, {x + 16, y + 29}, {x + 3, y + 24.5f}},
                       kPlateLight);
    canvas.FillPolygon({{x + 3, y + 24.5f}, {x + 16, y + 29}, {x + 16, y + 31}, {x + 3, y + 26.5f}},
                       kPlate);
    canvas.FillPolygon(
        {{x + 16, y + 29}, {x + 29, y + 24.5f}, {x + 29, y + 26.5f}, {x + 16, y + 31}}, kPlateDark);
    // The far flange, the web, the near flange: each a slanted slab.
    canvas.FillPolygon({{x + 13, y + 2}, {x + 23, y + 5.5f}, {x + 23, y + 24.5f}, {x + 13, y + 21}},
                       kSteelDark);
    canvas.FillPolygon({{x + 13, y + 5}, {x + 18, y + 3.3f}, {x + 18, y + 22.3f}, {x + 13, y + 24}},
                       kSteel);
    canvas.FillPolygon({{x + 9, y + 3.5f}, {x + 19, y + 7}, {x + 19, y + 26}, {x + 9, y + 22.5f}},
                       kSteelLight);
    canvas.FillPolygon({{x + 19, y + 7}, {x + 20.5f, y + 6.5f}, {x + 20.5f, y + 25.5f},
                        {x + 19, y + 26}},
                       kSteel);
}

// A plate with its four holes, closing the end of a profile.
void DrawSteelPlate(UiCanvas& canvas, float x, float y) {
    canvas.FillRoundedRect(x + 5, y + 5, x + 29, y + 29, 1.5f, kPlateDark);
    canvas.FillRoundedRect(x + 3, y + 3, x + 27, y + 27, 1.5f, kPlate);
    canvas.FillRect(x + 3.5f, y + 3.5f, x + 26.5f, y + 5, kPlateLight);
    for (const float dx : {-8.0f, 8.0f}) {
        for (const float dy : {-8.0f, 8.0f}) {
            Dot(canvas, x + 15 + dx, y + 15 + dy, 2.0f, kHole);
        }
    }
    // The section of the profile welded on it.
    canvas.FillRect(x + 9, y + 9, x + 21, y + 11.5f, kSteelLight);
    canvas.FillRect(x + 13.7f, y + 11.5f, x + 16.3f, y + 18.5f, kSteelLight);
    canvas.FillRect(x + 9, y + 18.5f, x + 21, y + 21, kSteelLight);
}

// A beam seen from the side, with stiffeners between its flanges.
void DrawSteelStiffener(UiCanvas& canvas, float x, float y) {
    canvas.FillRect(x + 2, y + 9, x + 30, y + 23, kSteelDark);  // the web
    canvas.FillRect(x + 2, y + 6, x + 30, y + 9.5f, kSteelLight);
    canvas.FillRect(x + 2, y + 22.5f, x + 30, y + 26, kSteel);
    for (const float at : {10.0f, 20.0f}) {
        canvas.FillRect(x + at, y + 9.5f, x + at + 3.5f, y + 22.5f, kPlate);
        canvas.FillRect(x + at, y + 9.5f, x + at + 1.2f, y + 22.5f, kPlateLight);
    }
}

// A sheet with the view of a frame, a mark on it and its title block.
void DrawAssemblySheet(UiCanvas& canvas, float x, float y) {
    DrawPaper(canvas, x + 2, y + 5, x + 30, y + 27);
    canvas.Line(x + 7, y + 22, x + 7, y + 10, kSteelDark, 2.2f);
    canvas.Line(x + 17, y + 22, x + 17, y + 10, kSteelDark, 2.2f);
    canvas.Line(x + 6, y + 11, x + 18, y + 11, kSteelDark, 2.2f);
    canvas.Line(x + 5, y + 22.5f, x + 9, y + 22.5f, kPlateDark, 1.6f);
    canvas.Line(x + 15, y + 22.5f, x + 19, y + 22.5f, kPlateDark, 1.6f);
    // A mark and its leader.
    canvas.Line(x + 17, y + 14, x + 23, y + 10.5f, kRed, 1.0f);
    Dot(canvas, x + 24, y + 10, 2.4f, kRed);
    // The title block.
    canvas.FillRect(x + 20, y + 19, x + 28, y + 25, kInk);
    canvas.Line(x + 21.5f, y + 21, x + 26.5f, y + 21, kPaper, 1.0f);
    canvas.Line(x + 21.5f, y + 23, x + 25, y + 23, kPaper, 1.0f);
}

// A scan: the points of a wall and of a pipe in front of it.
void DrawPointCloud(UiCanvas& canvas, float x, float y) {
    for (int row = 0; row < 6; ++row) {
        for (int column = 0; column < 7; ++column) {
            const bool pipe = row == 3 || (column == 4 && row < 3);
            Dot(canvas, x + 4.0f + column * 4.0f, y + 5.0f + row * 4.4f, pipe ? 1.7f : 1.1f,
                pipe ? kPipe : (row + column) % 3 == 0 ? kBlueLight : kSteel);
        }
    }
}

// A gear wheel.
void DrawOptions(UiCanvas& canvas, float x, float y) {
    const float cx = x + 16, cy = y + 16;
    for (int tooth = 0; tooth < 8; ++tooth) {
        const float angle = tooth * 0.7853982f;
        const float dx = std::cos(angle), dy = std::sin(angle);
        canvas.Line(cx + dx * 7, cy + dy * 7, cx + dx * 13.0f, cy + dy * 13.0f, kSteel, 5.0f);
    }
    Dot(canvas, cx, cy, 10.0f, kSteel);
    // Lit from the top left.
    canvas.StrokeEllipse(cx - 0.6f, cy - 0.6f, 8.6f, 8.6f, kSteelLight, 1.4f);
    Dot(canvas, cx, cy, 4.6f, kSteelDark);
    Dot(canvas, cx, cy, 3.4f, kHole);
}

// A sheet with a folded corner, as files are shown.
void DrawFile(UiCanvas& canvas, float x, float y) {
    canvas.FillPolygon({{x + 7, y + 3}, {x + 19, y + 3}, {x + 26, y + 10}, {x + 26, y + 29},
                        {x + 7, y + 29}},
                       kPaper);
    canvas.FillPolygon({{x + 19, y + 3}, {x + 26, y + 10}, {x + 19, y + 10}}, kPaperShade);
}

// A new project: a file and a green plus.
void DrawProjectNew(UiCanvas& canvas, float x, float y) {
    DrawFile(canvas, x - 2, y);
    Dot(canvas, x + 22, y + 22, 7.5f, kHole);
    Dot(canvas, x + 22, y + 22, 6.5f, kGreen);
    canvas.Line(x + 18.5f, y + 22, x + 25.5f, y + 22, kPaper, 2.0f);
    canvas.Line(x + 22, y + 18.5f, x + 22, y + 25.5f, kPaper, 2.0f);
}

// An open folder.
void DrawProjectOpen(UiCanvas& canvas, float x, float y) {
    canvas.FillPolygon({{x + 3, y + 27}, {x + 3, y + 7}, {x + 4.5f, y + 5.5f}, {x + 11.5f, y + 5.5f},
                        {x + 14.5f, y + 9}, {x + 25, y + 9}, {x + 26, y + 10}, {x + 26, y + 27}},
                       kYellowDark);
    // A sheet in it.
    canvas.FillRect(x + 7, y + 11, x + 23, y + 20, kPaper);
    canvas.FillPolygon({{x + 3, y + 27}, {x + 8, y + 14}, {x + 30, y + 14}, {x + 25.5f, y + 27}},
                       kYellow);
    canvas.FillPolygon({{x + 8, y + 14}, {x + 30, y + 14}, {x + 29.4f, y + 15.6f},
                        {x + 7.4f, y + 15.6f}},
                       kYellowLight);
}

// A disk: save.
void DrawProjectSave(UiCanvas& canvas, float x, float y) {
    canvas.FillPolygon({{x + 4, y + 5.5f}, {x + 5.5f, y + 4}, {x + 23, y + 4}, {x + 28, y + 9},
                        {x + 28, y + 26.5f}, {x + 26.5f, y + 28}, {x + 5.5f, y + 28},
                        {x + 4, y + 26.5f}},
                       kBlue);
    canvas.FillRect(x + 9, y + 4, x + 22, y + 12, kBlueDark);  // the shutter
    canvas.FillRect(x + 17.5f, y + 5.5f, x + 20, y + 10.5f, kBlueLight);
    canvas.FillRect(x + 8, y + 16, x + 24, y + 28, kPaper);    // the label
    canvas.Line(x + 10.5f, y + 20, x + 21.5f, y + 20, kPaperShade, 1.2f);
    canvas.Line(x + 10.5f, y + 23.5f, x + 21.5f, y + 23.5f, kPaperShade, 1.2f);
}

// The list of the projects: three lines, each after its mark.
void DrawProjectList(UiCanvas& canvas, float x, float y) {
    const COLORREF marks[] = {kPipe, kBlue, kGreen};
    for (int row = 0; row < 3; ++row) {
        const float top = y + 5.0f + row * 8.0f;
        canvas.FillRoundedRect(x + 3, top, x + 9, top + 6, 1.5f, marks[row]);
        canvas.FillRoundedRect(x + 12, top + 1.5f, x + 29, top + 4.5f, 1.5f, kPaper);
    }
}

}  // namespace

void DrawAppLogo(UiCanvas& canvas, float x, float y, float size) {
    // The figures are those of the SVG, drawn in a square of 120.
    const float unit = size / 120.0f;
    const auto at = [&](float value) { return value * unit; };
    canvas.FillRoundedRect(x, y, x + size, y + size, at(26), RGB(0x14, 0x14, 0x14));
    // The white "L": two strokes with round ends.
    const COLORREF white = RGB(0xFF, 0xFF, 0xFF);
    const float half = at(7);
    canvas.FillRoundedRect(x + at(30) - half, y + at(24) - half, x + at(30) + half,
                           y + at(92) + half, half, white);
    canvas.FillRoundedRect(x + at(30) - half, y + at(92) - half, x + at(98) + half,
                           y + at(92) + half, half, white);
    canvas.FillRoundedRect(x + at(45), y + at(43), x + at(79), y + at(77), at(7), theme::kAccent);
    if (size >= 32.0f) {
        // Too small to read below that size, as in the 16-pixel badge.
        canvas.StrokeRoundedRect(x + at(84), y + at(24), x + at(95), y + at(35), at(2),
                                 theme::kAccent, at(3));
    }
}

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
        case Icon::ProjectList:     DrawProjectList(canvas, x, y); break;
        case Icon::SteelBeam:       DrawSteelBeam(canvas, x, y); break;
        case Icon::SteelColumn:     DrawSteelColumn(canvas, x, y); break;
        case Icon::SteelPlate:      DrawSteelPlate(canvas, x, y); break;
        case Icon::SteelStiffener:  DrawSteelStiffener(canvas, x, y); break;
        case Icon::AssemblySheet:   DrawAssemblySheet(canvas, x, y); break;
        case Icon::PointCloud:      DrawPointCloud(canvas, x, y); break;
        case Icon::Move:            DrawMove(canvas, x, y); break;
        case Icon::Valve:           DrawValve(canvas, x, y); break;
    }
}
