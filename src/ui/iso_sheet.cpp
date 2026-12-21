#include "ui/iso_sheet.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>
#include <utility>
#include <vector>

#include "model/bill_of_material.h"

namespace {

const COLORREF kPaper = RGB(0xF4, 0xF2, 0xEC);
const COLORREF kInk = RGB(0x1A, 0x1A, 0x1E);
const COLORREF kThinInk = RGB(0x5A, 0x58, 0x66);

const float kSheetMargin = 18.0f;   // around the paper
const float kFrameMargin = 12.0f;   // between the paper's edge and its frame
const float kSideWidth = 250.0f;    // column of the list of material and title
const float kDrawingMargin = 70.0f; // free space around the route, for dimensions
const float kDimensionOffset = 26.0f;
const float kRowHeight = 20.0f;
const float kElbowSize = 16.0f;     // length an elbow takes on each run, in pixels

struct Point2 {
    float x = 0.0f;
    float y = 0.0f;
};

// Isometric projection: east (X) goes down to the right, north (Y) up to the
// right, and up (Z) straight up. In model units; Y grows downwards as on screen.
Point2 Project(Vec3 point) {
    const double cos30 = 0.8660254037844387;
    return {static_cast<float>((point.x + point.y) * cos30),
            static_cast<float>((point.x - point.y) * 0.5 - point.z)};
}

std::wstring Millimeters(double value) {
    return std::to_wstring(std::lround(value));
}

std::wstring Level(double z) {
    wchar_t text[32];
    swprintf(text, 32, L"EL %+ld", std::lround(z));
    return text;
}

// A small filled diamond: a weld or a corner of the route.
void Dot(UiCanvas& canvas, Point2 at, float size) {
    canvas.FillPolygon({{at.x - size, at.y}, {at.x, at.y - size}, {at.x + size, at.y},
                        {at.x, at.y + size}}, kInk);
}

// A weld: a round black dot on the line.
void Weld(UiCanvas& canvas, Point2 at) {
    const float radius = 3.2f;
    canvas.FillRoundedRect(at.x - radius, at.y - radius, at.x + radius, at.y + radius, radius,
                           kInk);
}

// Text centered on a point, on a patch of paper so lines do not cross it.
void Label(UiCanvas& canvas, const std::wstring& text, Point2 center, const TextStyle& base) {
    TextStyle style = base;
    style.horizontal = TextStyle::Align::Center;
    const float halfWidth = canvas.TextWidth(text, style) / 2.0f + 3.0f;
    const float halfHeight = style.size * 0.7f;
    canvas.FillRect(center.x - halfWidth, center.y - halfHeight, center.x + halfWidth,
                    center.y + halfHeight, kPaper);
    canvas.Text(text, center.x - halfWidth, center.y - halfHeight, center.x + halfWidth,
                center.y + halfHeight, kInk, style);
}

// The route, its dimensions and the levels of its ends.
void DrawRoute(UiCanvas& canvas, const PipeData& line, float left, float top, float right,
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
    const float offsetX = (left + right) / 2 - (low.x + high.x) / 2 * scale;
    const float offsetY = (top + bottom) / 2 - (low.y + high.y) / 2 * scale;
    for (Point2& p : flat) {
        p = {p.x * scale + offsetX, p.y * scale + offsetY};
    }
    const Point2 middle = {(left + right) / 2, (top + bottom) / 2};

    TextStyle small;
    small.size = 11.0f;

    // An elbow takes this much of each run on the drawing. As on any
    // isometric, fittings are drawn at a fixed size, not to scale.
    const auto trimAt = [&](std::size_t i) {
        if (i == 0 || i + 1 >= flat.size()) {
            return 0.0f;  // the ends of the line have no elbow
        }
        const float before = std::hypot(flat[i].x - flat[i - 1].x, flat[i].y - flat[i - 1].y);
        const float after = std::hypot(flat[i + 1].x - flat[i].x, flat[i + 1].y - flat[i].y);
        return std::min(kElbowSize, std::min(before, after) * 0.4f);
    };
    // The point of the run from "from" towards "to", "distance" away from "from".
    const auto toward = [](Point2 from, Point2 to, float distance) {
        const float length = std::max(std::hypot(to.x - from.x, to.y - from.y), 0.001f);
        return Point2{from.x + (to.x - from.x) / length * distance,
                      from.y + (to.y - from.y) / length * distance};
    };

    for (std::size_t i = 0; i + 1 < flat.size(); ++i) {
        const Point2 a = flat[i], b = flat[i + 1];
        // The pipe itself stops where the elbows begin.
        const Point2 pipeStart = toward(a, b, trimAt(i));
        const Point2 pipeEnd = toward(b, a, trimAt(i + 1));
        canvas.Line(pipeStart.x, pipeStart.y, pipeEnd.x, pipeEnd.y, kInk, 2.6f);

        // Dimension: a thin line beside the run, on the side away from the
        // middle of the drawing, with the length between the two points.
        const float length = std::hypot(b.x - a.x, b.y - a.y);
        if (length < 1.0f) {
            continue;
        }
        Point2 normal = {-(b.y - a.y) / length, (b.x - a.x) / length};
        const Point2 center = {(a.x + b.x) / 2, (a.y + b.y) / 2};
        if ((center.x - middle.x) * normal.x + (center.y - middle.y) * normal.y < 0.0f) {
            normal = {-normal.x, -normal.y};
        }
        const Point2 da = {a.x + normal.x * kDimensionOffset, a.y + normal.y * kDimensionOffset};
        const Point2 db = {b.x + normal.x * kDimensionOffset, b.y + normal.y * kDimensionOffset};
        const float reach = kDimensionOffset + 5.0f;
        canvas.Line(a.x + normal.x * 5, a.y + normal.y * 5, a.x + normal.x * reach,
                    a.y + normal.y * reach, kThinInk);
        canvas.Line(b.x + normal.x * 5, b.y + normal.y * 5, b.x + normal.x * reach,
                    b.y + normal.y * reach, kThinInk);
        canvas.Line(da.x, da.y, db.x, db.y, kThinInk);
        Dot(canvas, da, 2.5f);
        Dot(canvas, db, 2.5f);
        Label(canvas, Millimeters(Length(line.points[i + 1] - line.points[i])),
              {(da.x + db.x) / 2, (da.y + db.y) / 2}, small);
    }

    // Elbows: a curve from one run to the next, with a weld at each end.
    for (std::size_t i = 1; i + 1 < flat.size(); ++i) {
        const float trim = trimAt(i);
        const Point2 start = toward(flat[i], flat[i - 1], trim);
        const Point2 end = toward(flat[i], flat[i + 1], trim);
        const int steps = 10;
        Point2 previous = start;
        for (int step = 1; step <= steps; ++step) {
            // A curve pulled towards the corner (quadratic Bezier).
            const float t = static_cast<float>(step) / steps;
            const float u = 1.0f - t;
            const Point2 next = {u * u * start.x + 2 * u * t * flat[i].x + t * t * end.x,
                                 u * u * start.y + 2 * u * t * flat[i].y + t * t * end.y};
            canvas.Line(previous.x, previous.y, next.x, next.y, kInk, 2.6f);
            previous = next;
        }
        Weld(canvas, start);
        Weld(canvas, end);
    }
    const std::size_t last = flat.size() - 1;
    const std::pair<std::size_t, std::size_t> ends[] = {{0, 1}, {last, last - 1}};
    const bool connected[] = {line.startConnected, line.endConnected};
    for (int e = 0; e < 2; ++e) {
        const Point2 end = flat[ends[e].first];
        const Point2 next = flat[ends[e].second];
        const float length = std::max(std::hypot(next.x - end.x, next.y - end.y), 1.0f);
        const Point2 along = {(next.x - end.x) / length, (next.y - end.y) / length};
        const Point2 across = {-along.y, along.x};
        // A flange is drawn as two strokes across the line; a free end as one.
        const int strokes = connected[e] ? 2 : 1;
        for (int s = 0; s < strokes; ++s) {
            const Point2 at = {end.x - along.x * 4.0f * s, end.y - along.y * 4.0f * s};
            canvas.Line(at.x - across.x * 8, at.y - across.y * 8, at.x + across.x * 8,
                        at.y + across.y * 8, kInk, 2.0f);
        }
        const Vec3 model = line.points[ends[e].first];
        Label(canvas, Level(model.z), {end.x - along.x * 34.0f, end.y - along.y * 34.0f - 8.0f},
              small);
    }
}

// An arrow towards the north, as the projection shows it.
void DrawNorthArrow(UiCanvas& canvas, float x, float y) {
    const Point2 direction = {0.8660254f, -0.5f};
    const Point2 across = {0.5f, 0.8660254f};
    const Point2 tip = {x + direction.x * 44, y + direction.y * 44};
    canvas.Line(x, y, tip.x, tip.y, kInk, 1.6f);
    canvas.FillPolygon({{tip.x, tip.y},
                        {tip.x - direction.x * 12 + across.x * 5, tip.y - direction.y * 12 + across.y * 5},
                        {tip.x - direction.x * 12 - across.x * 5, tip.y - direction.y * 12 - across.y * 5}},
                       kInk);
    TextStyle style;
    style.size = 14.0f;
    style.bold = true;
    style.horizontal = TextStyle::Align::Center;
    canvas.Text(L"N", tip.x + 2, tip.y - 22, tip.x + 22, tip.y - 2, kInk, style);
}

// The column on the right: list of material on top, title block at the bottom.
void DrawSidePanel(UiCanvas& canvas, const PipeData& line, float left, float top, float right,
                   float bottom) {
    TextStyle heading;
    heading.size = 12.0f;
    heading.bold = true;
    TextStyle cell;
    cell.size = 11.0f;
    TextStyle cellEnd = cell;
    cellEnd.horizontal = TextStyle::Align::End;

    canvas.Line(left, top, left, bottom, kInk);

    // List of material.
    float y = top;
    canvas.Text(L"BILL OF MATERIAL", left + 8, y, right - 8, y + kRowHeight + 4, kInk, heading);
    y += kRowHeight + 4;
    canvas.Line(left, y, right, y, kInk);
    const float sizeColumn = left + 112;
    const float quantityColumn = left + 172;
    canvas.Text(L"Description", left + 8, y, sizeColumn, y + kRowHeight, kThinInk, cell);
    canvas.Text(L"Size", sizeColumn, y, quantityColumn, y + kRowHeight, kThinInk, cell);
    canvas.Text(L"Qty", quantityColumn, y, right - 8, y + kRowHeight, kThinInk, cellEnd);
    y += kRowHeight;
    canvas.Line(left, y, right, y, kThinInk);
    for (const BomRow& row : BillOfMaterial(line)) {
        canvas.Text(row.description, left + 8, y, sizeColumn, y + kRowHeight, kInk, cell);
        canvas.Text(row.size, sizeColumn, y, quantityColumn, y + kRowHeight, kInk, cell);
        canvas.Text(row.quantity, quantityColumn, y, right - 8, y + kRowHeight, kInk, cellEnd);
        y += kRowHeight;
        canvas.Line(left, y, right, y, kThinInk);
    }

    // Title block.
    const float titleTop = bottom - 4 * kRowHeight - 8;
    canvas.Line(left, titleTop, right, titleTop, kInk);
    TextStyle title;
    title.size = 15.0f;
    title.bold = true;
    canvas.Text(L"PIPING ISOMETRIC", left + 8, titleTop + 2, right - 8, titleTop + kRowHeight + 8,
                kInk, title);
    float rowTop = titleTop + kRowHeight + 8;
    const std::pair<const wchar_t*, std::wstring> rows[] = {
        {L"Line", line.tag}, {L"Size", line.size}, {L"Units", L"millimeters"}};
    for (const auto& [name, value] : rows) {
        canvas.Line(left, rowTop, right, rowTop, kThinInk);
        canvas.Text(name, left + 8, rowTop, left + 70, rowTop + kRowHeight, kThinInk, cell);
        canvas.Text(value, left + 70, rowTop, right - 8, rowTop + kRowHeight, kInk, heading);
        rowTop += kRowHeight;
    }
}

}  // namespace

void DrawIsoSheet(UiCanvas& canvas, const PipeData& line, float left, float top, float right,
                  float bottom) {
    if (line.points.size() < 2) {
        return;
    }
    // The paper, with its frame.
    left += kSheetMargin;
    top += kSheetMargin;
    right -= kSheetMargin;
    bottom -= kSheetMargin;
    canvas.FillRect(left, top, right, bottom, kPaper);
    left += kFrameMargin;
    top += kFrameMargin;
    right -= kFrameMargin;
    bottom -= kFrameMargin;
    canvas.StrokeRect(left, top, right, bottom, kInk, 1.5f);

    const float sideLeft = std::max(right - kSideWidth, left + 100.0f);
    DrawRoute(canvas, line, left, top, sideLeft, bottom);
    DrawNorthArrow(canvas, left + 24, top + 60);
    DrawSidePanel(canvas, line, sideLeft, top, right, bottom);
}
