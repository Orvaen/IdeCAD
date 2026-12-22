#include "ui/iso_sheet.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>
#include <utility>
#include <vector>

#include "model/bill_of_material.h"

namespace {

// Colors of a fabrication isometric: the pipe in green, dimensions in red.
const COLORREF kPaper = RGB(0xFF, 0xFF, 0xFF);
const COLORREF kInk = RGB(0x10, 0x10, 0x14);
const COLORREF kFrame = RGB(0x2A, 0x3C, 0xD0);
const COLORREF kPipe = RGB(0x00, 0xC8, 0x1E);
const COLORREF kDimension = RGB(0xE0, 0x20, 0x20);

const float kFrameMargin = 8.0f;     // between the paper's edge and its frame
const float kSideWidth = 340.0f;     // column of the tables
const float kDrawingMargin = 80.0f;  // free space around the route, for dimensions
const float kDimensionOffset = 30.0f;
const float kRowHeight = 15.0f;
const float kElbowSize = 14.0f;      // length an elbow takes on each run, in pixels
const float kTitleRowHeight = 22.0f;

struct Point2 {
    float x = 0.0f;
    float y = 0.0f;
};

Point2 operator+(Point2 a, Point2 b) { return {a.x + b.x, a.y + b.y}; }
Point2 operator-(Point2 a, Point2 b) { return {a.x - b.x, a.y - b.y}; }
Point2 operator*(Point2 a, float s) { return {a.x * s, a.y * s}; }
float Size(Point2 a) { return std::hypot(a.x, a.y); }
Point2 Unit(Point2 a) {
    const float size = std::max(Size(a), 0.001f);
    return {a.x / size, a.y / size};
}

// Isometric projection: east (X) goes down to the right, north (Y) up to the
// right, and up (Z) straight up. In model units; Y grows downwards as on screen.
Point2 Project(Vec3 point) {
    const double cos30 = 0.8660254037844387;
    return {static_cast<float>((point.x + point.y) * cos30),
            static_cast<float>((point.x - point.y) * 0.5 - point.z)};
}

TextStyle Style(float size, bool bold = false,
                TextStyle::Align horizontal = TextStyle::Align::Start) {
    TextStyle style;
    style.size = size;
    style.bold = bold;
    style.horizontal = horizontal;
    return style;
}

// A weld: a round red dot on the line.
void Weld(UiCanvas& canvas, Point2 at) {
    const float radius = 3.0f;
    canvas.FillRoundedRect(at.x - radius, at.y - radius, at.x + radius, at.y + radius, radius,
                           kDimension);
}

// A number in a circle: an item of the list of material.
void Balloon(UiCanvas& canvas, Point2 at, int number) {
    const float radius = 8.0f;
    canvas.FillRoundedRect(at.x - radius, at.y - radius, at.x + radius, at.y + radius, radius,
                           kPaper);
    canvas.StrokeEllipse(at.x, at.y, radius, radius, kInk, 1.0f);
    canvas.Text(std::to_wstring(number), at.x - radius, at.y - radius, at.x + radius,
                at.y + radius, kInk, Style(10.0f, false, TextStyle::Align::Center));
}

// A number in a square: a weld of the weld list.
void WeldTag(UiCanvas& canvas, Point2 at, int number) {
    const float half = 6.5f;
    canvas.FillRect(at.x - half, at.y - half, at.x + half, at.y + half, kPaper);
    canvas.StrokeRect(at.x - half, at.y - half, at.x + half, at.y + half, kInk, 1.0f);
    canvas.Text(std::to_wstring(number), at.x - half, at.y - half, at.x + half, at.y + half, kInk,
                Style(9.0f, false, TextStyle::Align::Center));
}

// Text written along a direction, always readable from the bottom of the sheet.
void TextAlong(UiCanvas& canvas, const std::wstring& text, Point2 center, Point2 direction,
               const TextStyle& style) {
    float degrees = std::atan2(direction.y, direction.x) * 57.29578f;
    if (degrees > 90.0f) {
        degrees -= 180.0f;
    } else if (degrees < -90.0f) {
        degrees += 180.0f;
    }
    canvas.RotatedText(text, center.x, center.y, degrees, kInk, style);
}

std::wstring Level(double z) {
    wchar_t text[32];
    swprintf(text, 32, L"EL %+ld", std::lround(z));
    return text;
}

// The route with its dimensions, welds and item numbers.
// Returns the number of welds, for the weld list.
int DrawRoute(UiCanvas& canvas, const PipeData& line, float left, float top, float right,
              float bottom) {
    std::vector<Point2> flat;
    for (const Vec3& point : line.points) {
        flat.push_back(Project(point));
    }

    // Scale and position that fit the route in the drawing area.
    Point2 low = flat[0], high = flat[0];
    for (const Point2& p : flat) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    }
    const float availableX = std::max(right - left - 2 * kDrawingMargin, 10.0f);
    const float availableY = std::max(bottom - top - 2 * kDrawingMargin, 10.0f);
    const float scale = std::min(availableX / std::max(high.x - low.x, 1.0f),
                                 availableY / std::max(high.y - low.y, 1.0f));
    const Point2 offset = {(left + right) / 2 - (low.x + high.x) / 2 * scale,
                           (top + bottom) / 2 - (low.y + high.y) / 2 * scale};
    for (Point2& p : flat) {
        p = p * scale + offset;
    }
    const Point2 middle = {(left + right) / 2, (top + bottom) / 2};
    const std::size_t runs = flat.size() - 1;

    // An elbow takes this much of each run on the drawing. As on any
    // isometric, fittings are drawn at a fixed size, not to scale.
    const auto trimAt = [&](std::size_t i) {
        if (i == 0 || i >= runs) {
            return 0.0f;  // the ends of the line have no elbow
        }
        return std::min(kElbowSize,
                        std::min(Size(flat[i] - flat[i - 1]), Size(flat[i + 1] - flat[i])) * 0.4f);
    };

    // For each run, the side where its dimension goes: away from the middle
    // of the drawing. Item numbers and weld numbers go on the other side.
    std::vector<Point2> outside(runs);
    std::size_t longest = 0;
    for (std::size_t i = 0; i < runs; ++i) {
        const Point2 along = Unit(flat[i + 1] - flat[i]);
        Point2 normal = {-along.y, along.x};
        const Point2 center = (flat[i] + flat[i + 1]) * 0.5f;
        if ((center.x - middle.x) * normal.x + (center.y - middle.y) * normal.y < 0.0f) {
            normal = normal * -1.0f;
        }
        outside[i] = normal;
        if (Size(flat[i + 1] - flat[i]) > Size(flat[longest + 1] - flat[longest])) {
            longest = i;
        }
    }

    const TextStyle dimensionStyle = Style(11.0f, false, TextStyle::Align::Center);
    int weld = 0;

    // --- Runs: pipe, dimension ---
    for (std::size_t i = 0; i < runs; ++i) {
        const Point2 a = flat[i], b = flat[i + 1];
        const Point2 along = Unit(b - a);
        const Point2 pipeStart = a + along * trimAt(i);
        const Point2 pipeEnd = b - along * trimAt(i + 1);
        canvas.Line(pipeStart.x, pipeStart.y, pipeEnd.x, pipeEnd.y, kPipe, 3.0f);

        // Dimension from corner to corner, written along its line.
        const Point2 normal = outside[i];
        const Point2 da = a + normal * kDimensionOffset;
        const Point2 db = b + normal * kDimensionOffset;
        const Point2 ea = a + normal * (kDimensionOffset + 5.0f);
        const Point2 eb = b + normal * (kDimensionOffset + 5.0f);
        canvas.Line(a.x + normal.x * 5, a.y + normal.y * 5, ea.x, ea.y, kDimension);
        canvas.Line(b.x + normal.x * 5, b.y + normal.y * 5, eb.x, eb.y, kDimension);
        canvas.Line(da.x, da.y, db.x, db.y, kDimension);
        const double length = Length(line.points[i + 1] - line.points[i]);
        TextAlong(canvas, std::to_wstring(std::lround(length)),
                  (da + db) * 0.5f + normal * 9.0f, along, dimensionStyle);
    }

    // --- Item 1, the pipe: its number and the line number along the longest run ---
    {
        const Point2 a = flat[longest], b = flat[longest + 1];
        const Point2 along = Unit(b - a);
        const Point2 inside = outside[longest] * -1.0f;
        const Point2 center = (a + b) * 0.5f + inside * 14.0f;
        const std::wstring label = line.tag + L"  " + line.size;
        const float half = canvas.TextWidth(label, dimensionStyle) / 2 + 14.0f;
        // The balloon sits before the text, whichever way the run goes.
        const Point2 reading = along.x >= 0.0f ? along : along * -1.0f;
        Balloon(canvas, center - reading * half, 1);
        TextAlong(canvas, label, center, along, dimensionStyle);
    }

    // --- Start of the line ---
    const bool connected[] = {line.startConnected, line.endConnected};
    const auto drawEnd = [&](int end) {
        const std::size_t at = end == 0 ? 0 : runs;
        const std::size_t run = end == 0 ? 0 : runs - 1;
        const Point2 point = flat[at];
        const Point2 inwards = Unit(flat[end == 0 ? 1 : runs - 1] - point);
        const Point2 across = {-inwards.y, inwards.x};
        const Point2 inside = outside[run] * -1.0f;
        if (connected[end]) {
            // A flange: two strokes across the line, welded to the pipe.
            for (int stroke = 0; stroke < 2; ++stroke) {
                const Point2 c = point - inwards * (4.0f * stroke);
                canvas.Line(c.x - across.x * 8, c.y - across.y * 8, c.x + across.x * 8,
                            c.y + across.y * 8, kInk, 2.0f);
            }
            const Point2 weldPoint = point + inwards * 5.0f;
            Weld(canvas, weldPoint);
            WeldTag(canvas, weldPoint + inside * 16.0f, ++weld);
            Balloon(canvas, point - inwards * 20.0f + inside * 4.0f, 3);
        } else {
            canvas.Line(point.x - across.x * 6, point.y - across.y * 6, point.x + across.x * 6,
                        point.y + across.y * 6, kInk, 1.5f);
        }
        const Point2 label = point - inwards * 46.0f + outside[run] * 4.0f;
        canvas.Text(Level(line.points[at].z), label.x - 40, label.y - 8, label.x + 40, label.y + 8,
                    kInk, Style(10.0f, false, TextStyle::Align::Center));
    };
    drawEnd(0);

    // --- Elbows: a curve from one run to the next, a weld at each end ---
    for (std::size_t i = 1; i < runs; ++i) {
        const float trim = trimAt(i);
        const Point2 toPrevious = Unit(flat[i - 1] - flat[i]);
        const Point2 toNext = Unit(flat[i + 1] - flat[i]);
        const Point2 start = flat[i] + toPrevious * trim;
        const Point2 end = flat[i] + toNext * trim;
        const int steps = 10;
        Point2 previous = start;
        for (int step = 1; step <= steps; ++step) {
            // A curve pulled towards the corner (quadratic Bezier).
            const float t = static_cast<float>(step) / steps;
            const float u = 1.0f - t;
            const Point2 next = start * (u * u) + flat[i] * (2 * u * t) + end * (t * t);
            canvas.Line(previous.x, previous.y, next.x, next.y, kPipe, 3.0f);
            previous = next;
        }
        Weld(canvas, start);
        Weld(canvas, end);
        // Weld numbers on the inner side of each run, item number in the
        // hollow of the corner.
        WeldTag(canvas, start + outside[i - 1] * -15.0f, ++weld);
        WeldTag(canvas, end + outside[i] * -15.0f, ++weld);
        Balloon(canvas, flat[i] + Unit(toPrevious + toNext) * 30.0f, 2);
    }

    drawEnd(1);
    return weld;
}

// The north mark in the top-left corner: an "N" in an oval, with an arrow
// in the direction the projection gives to the north.
void DrawNorth(UiCanvas& canvas, float x, float y) {
    canvas.StrokeEllipse(x, y, 17.0f, 10.0f, kInk, 1.2f);
    canvas.Text(L"N", x - 17, y - 10, x + 17, y + 10, kInk,
                Style(14.0f, true, TextStyle::Align::Center));
    const Point2 direction = {0.8660254f, -0.5f};
    const Point2 across = {0.5f, 0.8660254f};
    const Point2 from = Point2{x, y} + direction * 19.0f;
    const Point2 tip = from + direction * 22.0f;
    canvas.Line(from.x, from.y, tip.x, tip.y, kInk, 1.4f);
    const Point2 back = tip - direction * 9.0f;
    canvas.FillPolygon({{tip.x, tip.y},
                        {back.x + across.x * 4, back.y + across.y * 4},
                        {back.x - across.x * 4, back.y - across.y * 4}},
                       kInk);
}

// A table: a title, a row of column names, then rows of cells.
// "widths" are the widths of the columns; the widest takes what is left
// when given as 0. Returns the bottom of the table.
float DrawTable(UiCanvas& canvas, float left, float top, float right, const wchar_t* title,
                const std::vector<std::pair<const wchar_t*, float>>& columns,
                const std::vector<std::vector<std::wstring>>& rows) {
    const TextStyle centered = Style(9.0f, false, TextStyle::Align::Center);
    const TextStyle cell = Style(9.0f);

    float fixed = 0.0f;
    for (const auto& column : columns) {
        fixed += column.second;
    }
    std::vector<float> edges = {left};
    for (const auto& column : columns) {
        edges.push_back(edges.back() + (column.second > 0.0f ? column.second : right - left - fixed));
    }

    float y = top;
    canvas.Text(title, left, y, right, y + kRowHeight, kInk, centered);
    y += kRowHeight;
    const float headerTop = y;
    for (std::size_t c = 0; c < columns.size(); ++c) {
        canvas.Text(columns[c].first, edges[c], y, edges[c + 1], y + kRowHeight, kInk, centered);
    }
    y += kRowHeight;
    for (const auto& row : rows) {
        canvas.Line(left, y, right, y, kInk);
        for (std::size_t c = 0; c < columns.size() && c < row.size(); ++c) {
            // Short cells are centered, the long one (description) starts at the left.
            const bool wide = columns[c].second == 0.0f;
            canvas.Text(row[c], edges[c] + (wide ? 4.0f : 0.0f), y, edges[c + 1], y + kRowHeight,
                        kInk, wide ? cell : centered);
        }
        y += kRowHeight;
    }
    canvas.StrokeRect(left, top, right, y, kInk, 1.2f);
    canvas.Line(left, headerTop, right, headerTop, kInk);
    for (std::size_t c = 1; c < columns.size(); ++c) {
        canvas.Line(edges[c], headerTop, edges[c], y, kInk);
    }
    return y;
}

std::wstring Today() {
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t text[16];
    swprintf(text, 16, L"%02d/%02d/%02d", now.wDay, now.wMonth, now.wYear % 100);
    return text;
}

// The title block in the bottom-right corner: values above, their names below.
void DrawTitleBlock(UiCanvas& canvas, const PipeData& line, const IsoSheetInfo& info,
                    float right, float bottom) {
    const std::pair<const wchar_t*, float> columns[] = {
        {L"Nom du projet", 110.0f}, {L"Num\u00E9ro de ligne", 110.0f}, {L"Dessin\u00E9 par", 90.0f},
        {L"Approuv\u00E9 par", 90.0f}, {L"Date", 58.0f}, {L"Ind", 28.0f}};
    const std::wstring values[] = {info.project.empty() ? L"IdeCAD" : info.project,
                                   line.tag, info.drawnBy, L"", Today(), L"0"};

    float width = 0.0f;
    for (const auto& column : columns) {
        width += column.second;
    }
    const float left = right - width;
    const float top = bottom - 2 * kTitleRowHeight;
    canvas.FillRect(left, top, right, bottom, kPaper);
    canvas.StrokeRect(left, top, right, bottom, kInk, 1.2f);
    canvas.Line(left, top + kTitleRowHeight, right, top + kTitleRowHeight, kInk);

    const TextStyle value = Style(10.0f, false, TextStyle::Align::Center);
    const TextStyle name = Style(11.0f, false, TextStyle::Align::Center);
    float x = left;
    for (std::size_t c = 0; c < 6; ++c) {
        if (c > 0) {
            canvas.Line(x, top, x, bottom, kInk);
        }
        // A long name is cut at the edge of its box, not written over the next.
        canvas.PushClip(x + 2.0f, top, x + columns[c].second - 2.0f, top + kTitleRowHeight);
        canvas.Text(values[c], x, top, x + columns[c].second, top + kTitleRowHeight, kInk, value);
        canvas.PopClip();
        canvas.Text(columns[c].first, x, top + kTitleRowHeight, x + columns[c].second, bottom, kInk,
                    name);
        x += columns[c].second;
    }
}

}  // namespace

void DrawIsoSheet(UiCanvas& canvas, const PipeData& line, const IsoSheetInfo& info, float left,
                  float top, float right, float bottom) {
    if (line.points.size() < 2) {
        return;
    }
    // The paper, with its frame.
    canvas.FillRect(left, top, right, bottom, kPaper);
    left += kFrameMargin;
    top += kFrameMargin;
    right -= kFrameMargin;
    bottom -= kFrameMargin;
    canvas.StrokeRect(left, top, right, bottom, kFrame, 1.2f);

    // The drawing on the left, above the title block.
    const float sideLeft = std::max(right - kSideWidth, left + 100.0f);
    const int welds =
        DrawRoute(canvas, line, left, top, sideLeft, bottom - 2 * kTitleRowHeight - 6.0f);
    DrawNorth(canvas, left + 30, top + 24);

    // The tables on the right: material, then welds.
    std::vector<std::vector<std::wstring>> material;
    int item = 0;
    for (const BomRow& row : BillOfMaterial(line)) {
        material.push_back({std::to_wstring(++item), row.quantity, row.size, L"-",
                            row.description, L""});
    }
    const float tableLeft = sideLeft + 6.0f;
    const float tableRight = right - 4.0f;
    const float materialBottom = DrawTable(
        canvas, tableLeft, top + 4.0f, tableRight, L"NOMENCLATURE DE MATERIEL",
        {{L"N\u00B0", 22.0f}, {L"QTE", 40.0f}, {L"DN", 36.0f}, {L"EP", 26.0f},
         {L"DESCRIPTION", 0.0f}, {L"N\u00B0 COULEE", 64.0f}},
        material);

    // One empty row per weld, to be filled in at the workshop.
    std::vector<std::vector<std::wstring>> weldRows;
    weldRows.push_back({L"", L"NOM DU TUYAUTEUR :", L"", L"VISA :", L"", L"", L"", L""});
    for (int number = 1; number <= welds; ++number) {
        weldRows.push_back({std::to_wstring(number)});
    }
    DrawTable(canvas, tableLeft, materialBottom + 26.0f, tableRight, L"LISTE SOUDURE",
              {{L"N\u00B0", 22.0f}, {L"NOM DU SOUDEUR", 0.0f}, {L"DATE", 40.0f},
               {L"TYPE", 44.0f}, {L"RT", 22.0f}, {L"VT", 22.0f}, {L"PT", 22.0f},
               {L"VISA", 44.0f}},
              weldRows);

    DrawTitleBlock(canvas, line, info, right, bottom);
}
