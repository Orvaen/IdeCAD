#include "ui/steel_sheet.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <utility>
#include <variant>

#include "core/parallel.h"
#include "geometry/hidden_lines.h"
#include "geometry/mesh.h"
#include "geometry/tessellator.h"
#include "model/steel.h"

namespace {

// --- The paper ------------------------------------------------------------------
// The look is the one of workshop drawings: black on white, heavy lines for
// the parts, thin ones for all that is written about them, plain lettering.

const float kWidth = kIsoSheetWidth;
const float kHeight = kIsoSheetHeight;
const float kUnitsPerMm = kWidth / 420.0f;  // an A3 sheet is 420 mm wide
const float kFrameMargin = 8.0f;
const float kFrameLeft = kFrameMargin;
const float kFrameTop = kFrameMargin;
const float kFrameRight = kWidth - kFrameMargin;
const float kFrameBottom = kHeight - kFrameMargin;
const float kTitleWidth = 620.0f;
const float kTitleRow = 20.0f;
const float kTitleHeight = 5 * kTitleRow;
const float kTitleLeft = kFrameRight - kTitleWidth;
const float kTitleTop = kFrameBottom - kTitleHeight;

const COLORREF kPaper = RGB(0xFF, 0xFF, 0xFF);
const COLORREF kInk = RGB(0x00, 0x00, 0x00);

const float kOutline = 1.15f;  // pen of the parts: 0.35 mm
const float kThin = 0.42f;     // pen of the dimensions, leaders and tables
const float kTagHeight = 14.0f;
const float kArrow = 7.0f;     // length of an arrowhead
const wchar_t kAssemblyMark[] = L"S.1";

// The scales a drawing is made at: 1 to each of these.
const double kScales[] = {1, 2, 2.5, 5, 7.5, 10, 12.5, 15, 20, 25, 30, 100.0 / 3.0, 40, 50, 60,
                          75, 100, 125, 150, 200, 250, 300, 400, 500, 750, 1000};

TextStyle Style(float size, bool bold = false,
                TextStyle::Align horizontal = TextStyle::Align::Center) {
    TextStyle style;
    style.size = size;
    style.bold = bold;
    style.horizontal = horizontal;
    style.plain = true;
    return style;
}

const TextStyle::Align kStart = TextStyle::Align::Start;
const TextStyle::Align kEnd = TextStyle::Align::End;

// A length in millimeters as a drawing writes it: whole when it is.
std::wstring Mm(double value) {
    const double rounded = std::round(value);
    wchar_t text[32];
    if (std::abs(value - rounded) < 0.05) {
        std::swprintf(text, 32, L"%.0f", rounded == 0.0 ? 0.0 : rounded);
    } else {
        std::swprintf(text, 32, L"%.1f", value);
    }
    return text;
}

std::wstring Kg(double value) {
    wchar_t text[32];
    std::swprintf(text, 32, L"%.2f", value);
    return text;
}

std::wstring Today() {
    SYSTEMTIME now = {};
    GetLocalTime(&now);
    wchar_t text[32];
    std::swprintf(text, 32, L"%02u/%02u/%04u", now.wDay, now.wMonth, now.wYear);
    return text;
}

// "1:25", "1:33 1/3".
std::wstring ScaleText(double oneTo) {
    if (oneTo <= 0.0) {
        return L"-";
    }
    if (std::abs(oneTo - 100.0 / 3.0) < 0.01) {
        return L"1:33 1/3";
    }
    return L"1:" + Mm(oneTo);
}

// --- What a view holds ----------------------------------------------------------

// The mark of a part, written in a tag beside it.
struct Balloon {
    double x = 0.0, y = 0.0;  // where its leader points, in the view
    int mark = 0;
    int count = 1;  // how many parts of the view carry this mark
};

enum Side : unsigned { kTop = 1, kRight = 2, kLeft = 4 };

// Where the section of a line of columns is cut, on the plan.
struct Cut {
    double x = 0.0;
    wchar_t letter = L'A';
};

// One view with all that is written around it.
struct Drawing {
    LineView view;
    std::vector<ViewLine> axes;  // the middle lines of the members
    std::wstring title;
    float titleSize = 17.0f;
    std::wstring note;  // a line under the title
    std::vector<double> stationsX;  // a chain of dimensions under the view
    std::vector<double> stationsY;  // ... and on its left
    bool levels = false;            // the left chain measures heights
    std::vector<Balloon> balloons;
    unsigned sides = kTop;          // where the tags may stand
    std::vector<Cut> cuts;
};

// The room the writings take around the lines of a view, in sheet units.
struct Margins {
    float left, top, right, bottom;
};

float ChainDepth(const std::vector<double>& stations) {
    if (stations.size() < 2) {
        return 8.0f;
    }
    return stations.size() > 2 ? 70.0f : 38.0f;  // with the running totals, or without
}

float TitleDepth(const Drawing& drawing) {
    return drawing.titleSize + 18.0f + (drawing.note.empty() ? 0.0f : 13.0f);
}

Margins MarginsOf(const Drawing& drawing) {
    Margins m = {16.0f, 12.0f, 16.0f, 0.0f};
    if (drawing.stationsY.size() >= 2) {
        m.left = (drawing.stationsY.size() > 2 || drawing.levels) ? 84.0f : 42.0f;
    }
    m.bottom = ChainDepth(drawing.stationsX) + TitleDepth(drawing);
    if (!drawing.balloons.empty()) {
        if (drawing.sides & kTop) {
            m.top += 46.0f;
        }
        if (drawing.sides & kRight) {
            m.right += 70.0f;
        }
        if (drawing.sides & kLeft) {
            m.left += 70.0f;
        }
    }
    if (!drawing.cuts.empty()) {
        m.top += 46.0f;
    }
    return m;
}

// A view put on the sheet: where its lower left corner is, and its scale in
// sheet units per millimeter of the model.
struct Placed {
    const Drawing* drawing = nullptr;
    float left = 0.0f;
    float bottom = 0.0f;
    float scale = 1.0f;
    double oneTo = 1.0;  // the scale as written: 1:25
};

struct Area {
    float left, top, right, bottom;
    float Width() const { return right - left; }
    float Height() const { return bottom - top; }
};

// Puts the views side by side (or one above the other) in an area, all at
// the largest of the usual scales that lets them fit. Returns the scale, or
// 0 when even the smallest does not fit.
double Arrange(const std::vector<const Drawing*>& drawings, const Area& area, bool inRow,
               std::vector<Placed>& placed) {
    const float gap = 30.0f;
    for (const double oneTo : kScales) {
        const float scale = kUnitsPerMm / static_cast<float>(oneTo);
        float along = gap * (static_cast<float>(drawings.size()) - 1.0f);
        float across = 0.0f;
        for (const Drawing* drawing : drawings) {
            const Margins m = MarginsOf(*drawing);
            const float w = static_cast<float>(drawing->view.Width()) * scale + m.left + m.right;
            const float h = static_cast<float>(drawing->view.Height()) * scale + m.top + m.bottom;
            along += inRow ? w : h;
            across = std::max(across, inRow ? h : w);
        }
        if (along > (inRow ? area.Width() : area.Height()) ||
            across > (inRow ? area.Height() : area.Width())) {
            continue;
        }
        placed.clear();
        // What is left over is shared out between the views.
        const float spare = ((inRow ? area.Width() : area.Height()) - along) /
                            static_cast<float>(drawings.size() + 1);
        float cursor = (inRow ? area.left : area.top) + spare;
        for (const Drawing* drawing : drawings) {
            const Margins m = MarginsOf(*drawing);
            const float viewW = static_cast<float>(drawing->view.Width()) * scale;
            const float viewH = static_cast<float>(drawing->view.Height()) * scale;
            const float w = viewW + m.left + m.right;
            const float h = viewH + m.top + m.bottom;
            Placed p;
            p.drawing = drawing;
            p.scale = scale;
            p.oneTo = oneTo;
            if (inRow) {
                p.left = cursor + m.left;
                p.bottom = area.top + (area.Height() - h) / 2.0f + m.top + viewH;
                cursor += w + gap + spare;
            } else {
                p.left = area.left + (area.Width() - w) / 2.0f + m.left;
                p.bottom = cursor + m.top + viewH;
                cursor += h + gap + spare;
            }
            placed.push_back(p);
        }
        return oneTo;
    }
    return 0.0;
}

// The best of the arrangements in these areas: the one that gives the
// largest drawing.
double ArrangeBest(const std::vector<const Drawing*>& drawings, const std::vector<Area>& areas,
                   std::vector<Placed>& placed) {
    double best = 0.0;
    for (const Area& area : areas) {
        for (const bool inRow : {true, false}) {
            std::vector<Placed> attempt;
            const double oneTo = Arrange(drawings, area, inRow, attempt);
            if (oneTo != 0.0 && (best == 0.0 || oneTo < best)) {
                best = oneTo;
                placed = std::move(attempt);
            }
        }
    }
    return best;
}

// --- Drawing a view -------------------------------------------------------------

// A slender filled arrowhead, its tip at (tipX, tipY), pointing along (dirX, dirY).
void Arrowhead(UiCanvas& canvas, float tipX, float tipY, float dirX, float dirY,
               float size = kArrow) {
    const float length = std::max(std::hypot(dirX, dirY), 0.0001f);
    dirX /= length;
    dirY /= length;
    const float nx = -dirY * size * 0.17f, ny = dirX * size * 0.17f;
    canvas.FillPolygon({{tipX, tipY},
                        {tipX - dirX * size + nx, tipY - dirY * size + ny},
                        {tipX - dirX * size - nx, tipY - dirY * size - ny}},
                       kInk);
}

// A long dash, a short one: the line of an axis.
void DashDot(UiCanvas& canvas, float x1, float y1, float x2, float y2, float width) {
    const float length = std::hypot(x2 - x1, y2 - y1);
    if (length < 0.5f) {
        return;
    }
    const float ux = (x2 - x1) / length, uy = (y2 - y1) / length;
    const float pattern[] = {16.0f, 3.0f, 3.0f, 3.0f};
    float at = 0.0f;
    for (int i = 0; at < length; ++i) {
        const float step = pattern[i % 4];
        if (i % 2 == 0) {
            const float end = std::min(at + step, length);
            canvas.Line(x1 + ux * at, y1 + uy * at, x1 + ux * end, y1 + uy * end, kInk, width);
        }
        at += step;
    }
}

// The two ends of a span of a chain of dimensions: arrows when there is
// room for them, strokes across the line when there is not.
void SpanEnds(UiCanvas& canvas, float x1, float y1, float x2, float y2) {
    const float length = std::hypot(x2 - x1, y2 - y1);
    if (length >= 2.6f * kArrow) {
        Arrowhead(canvas, x1, y1, x1 - x2, y1 - y2);
        Arrowhead(canvas, x2, y2, x2 - x1, y2 - y1);
    } else {
        for (const auto& [x, y] : {std::pair{x1, y1}, std::pair{x2, y2}}) {
            canvas.Line(x - 2.6f, y + 2.6f, x + 2.6f, y - 2.6f, kInk, 0.9f);
        }
    }
}

// The mark of a part in its tag: a box with round ends, centered on a point.
void Tag(UiCanvas& canvas, const std::wstring& text, float cx, float cy) {
    const float half = std::max(kTagHeight, canvas.TextWidth(text, Style(9.0f)) + 9.0f) / 2.0f;
    const float r = kTagHeight / 2.0f;
    canvas.FillRoundedRect(cx - half, cy - r, cx + half, cy + r, r, kPaper);
    canvas.StrokeRoundedRect(cx - half - 0.5f, cy - r - 0.5f, cx + half + 0.5f, cy + r + 0.5f, r,
                             kInk, 0.7f);
    canvas.Text(text, cx - 40.0f, cy - r, cx + 40.0f, cy + r, kInk, Style(9.0f));
}

float TagHalfWidth(UiCanvas& canvas, int mark) {
    return std::max(kTagHeight,
                    canvas.TextWidth(std::to_wstring(mark), Style(9.0f)) + 9.0f) / 2.0f;
}

// The tags stand close to their parts, on the side away from the middle of
// the view, and move apart where they would cover each other. They keep to
// the sides where the view left them room.
void DrawBalloons(UiCanvas& canvas, const Drawing& drawing, float left, float top, float right,
                  float bottom, const std::function<float(double)>& sx,
                  const std::function<float(double)>& sy) {
    struct Item {
        const Balloon* balloon;
        float anchorX, anchorY;
        float x, y;  // the middle of the tag
    };
    const float lowX = left - ((drawing.sides & kLeft) ? 44.0f : -10.0f);
    const float highX = right + ((drawing.sides & kRight) ? 44.0f : -10.0f);
    const float lowY = top - ((drawing.sides & kTop) ? 32.0f : -10.0f);
    const float highY = bottom - 10.0f;  // the chain of dimensions is under the view
    const auto keepIn = [&](Item& item) {
        item.x = std::clamp(item.x, std::min(lowX, highX), std::max(lowX, highX));
        item.y = std::clamp(item.y, std::min(lowY, highY), std::max(lowY, highY));
    };
    const float middleX = (left + right) / 2.0f, middleY = (top + bottom) / 2.0f;
    std::vector<Item> items;
    for (const Balloon& balloon : drawing.balloons) {
        Item item = {&balloon, sx(balloon.x), sy(balloon.y), 0.0f, 0.0f};
        float dx = item.anchorX - middleX, dy = item.anchorY - middleY;
        const float length = std::hypot(dx, dy);
        if (length < 1.0f) {
            dx = 0.7f;
            dy = -0.7f;
        } else {
            dx /= length;
            dy /= length;
        }
        // Never straight under or beside: a leader reads better at a slant.
        if (std::abs(dx) < 0.35f) {
            dx = dx < 0.0f ? -0.35f : 0.35f;
        }
        if (std::abs(dy) < 0.35f) {
            dy = dy > 0.0f ? 0.35f : -0.35f;
        }
        item.x = item.anchorX + dx * 44.0f;
        item.y = item.anchorY + dy * 34.0f;
        keepIn(item);
        items.push_back(item);
    }
    const float apartX = 46.0f, apartY = kTagHeight + 4.0f;
    for (int round = 0; round < 60; ++round) {
        bool moved = false;
        for (std::size_t i = 0; i < items.size(); ++i) {
            for (std::size_t j = i + 1; j < items.size(); ++j) {
                Item& a = items[i];
                Item& b = items[j];
                const float dy = b.y - a.y;
                if (std::abs(b.x - a.x) >= apartX || std::abs(dy) >= apartY) {
                    continue;
                }
                const float push = (apartY - std::abs(dy)) / 2.0f + 0.5f;
                const float way = dy >= 0.0f ? 1.0f : -1.0f;
                a.y -= way * push;
                b.y += way * push;
                keepIn(a);
                keepIn(b);
                moved = true;
            }
        }
        if (!moved) {
            break;
        }
    }
    for (const Item& item : items) {
        // The leader: from the tag to the part, an arrow on the part.
        const float dx = item.anchorX - item.x, dy = item.anchorY - item.y;
        if (std::hypot(dx, dy) > kTagHeight) {
            canvas.Line(item.x, item.y, item.anchorX, item.anchorY, kInk, kThin);
            Arrowhead(canvas, item.anchorX, item.anchorY, dx, dy);
        }
        Tag(canvas, std::to_wstring(item.balloon->mark), item.x, item.y);
        if (item.balloon->count > 1) {
            // How many of them, on the side away from the leader.
            const std::wstring times = std::to_wstring(item.balloon->count) + L"x";
            const float half = TagHalfWidth(canvas, item.balloon->mark);
            if (dx < 0.0f) {
                canvas.Text(times, item.x + half + 3.0f, item.y - 8.0f, item.x + half + 40.0f,
                            item.y + 8.0f, kInk, Style(8.0f, false, kStart));
            } else {
                canvas.Text(times, item.x - half - 40.0f, item.y - 8.0f, item.x - half - 3.0f,
                            item.y + 8.0f, kInk, Style(8.0f, false, kEnd));
            }
        }
    }
}

void DrawPlaced(UiCanvas& canvas, const Placed& placed) {
    const Drawing& drawing = *placed.drawing;
    const LineView& view = drawing.view;
    const std::function<float(double)> sx = [&](double x) {
        return placed.left + static_cast<float>((x - view.minX) * placed.scale);
    };
    const std::function<float(double)> sy = [&](double y) {
        return placed.bottom - static_cast<float>((y - view.minY) * placed.scale);
    };
    const float left = placed.left, bottom = placed.bottom;
    const float right = sx(view.maxX), top = sy(view.maxY);

    for (const ViewLine& line : view.lines) {
        canvas.Line(sx(line.x1), sy(line.y1), sx(line.x2), sy(line.y2), kInk, kOutline);
    }
    for (const ViewLine& axis : drawing.axes) {
        DashDot(canvas, sx(axis.x1), sy(axis.y1), sx(axis.x2), sy(axis.y2), kThin);
    }

    const float figure = 9.5f;  // size of the figures of the dimensions
    const float total = 8.5f;   // ... and of the running totals

    // --- The chain under the view: each span, then the running total -------
    const std::vector<double>& xs = drawing.stationsX;
    if (xs.size() >= 2) {
        const float y = bottom + 26.0f;
        canvas.Line(sx(xs.front()), y, sx(xs.back()), y, kInk, kThin);
        float lastTotal = -1e9f;
        for (std::size_t i = 0; i < xs.size(); ++i) {
            const float x = sx(xs[i]);
            canvas.Line(x, bottom + 5.0f, x, y + 5.0f, kInk, kThin);
            if (i + 1 < xs.size()) {
                const float next = sx(xs[i + 1]);
                SpanEnds(canvas, x, y, next, y);
                const std::wstring text = Mm(xs[i + 1] - xs[i]);
                // A span too short for its figure: the figure steps up.
                const bool narrow = canvas.TextWidth(text, Style(figure)) > next - x - 4.0f;
                const float textY = y - (narrow && i % 2 == 1 ? 17.0f : 7.0f);
                canvas.Text(text, (x + next) / 2.0f - 60.0f, textY - 7.0f,
                            (x + next) / 2.0f + 60.0f, textY + 7.0f, kInk, Style(figure));
            }
            // Totals that would be written over each other: the first only.
            if (xs.size() > 2 && x - lastTotal >= total + 1.0f) {
                const std::wstring text = Mm(xs[i] - xs.front());
                const float width = canvas.TextWidth(text, Style(total));
                canvas.RotatedText(text, x, y + 9.0f + width / 2.0f, -90.0f, kInk, Style(total));
                lastTotal = x;
            }
        }
    }

    // --- The chain on the left ---------------------------------------------------
    const std::vector<double>& ys = drawing.stationsY;
    if (ys.size() >= 2) {
        const float x = left - 26.0f;
        canvas.Line(x, sy(ys.front()), x, sy(ys.back()), kInk, kThin);
        float lastTotal = 1e9f;
        for (std::size_t i = 0; i < ys.size(); ++i) {
            const float y = sy(ys[i]);
            canvas.Line(left - 5.0f, y, x - 5.0f, y, kInk, kThin);
            if (i + 1 < ys.size()) {
                const float next = sy(ys[i + 1]);
                SpanEnds(canvas, x, y, x, next);
                const std::wstring text = Mm(ys[i + 1] - ys[i]);
                const bool narrow = canvas.TextWidth(text, Style(figure)) > y - next - 4.0f;
                canvas.RotatedText(text, x + (narrow && i % 2 == 1 ? 17.0f : 8.0f),
                                   (y + next) / 2.0f, -90.0f, kInk, Style(figure));
            }
            if ((ys.size() > 2 || drawing.levels) && lastTotal - y >= total + 1.0f) {
                const double value = ys[i] - ys.front();
                std::wstring text = Mm(value);
                if (drawing.levels && std::abs(value) >= 0.05) {
                    text = L"+" + text;
                }
                // A level stands on its line, as on a building drawing.
                const float width = canvas.TextWidth(text, Style(total));
                canvas.Line(x - 5.0f, y, x - 12.0f - width, y, kInk, kThin);
                canvas.Text(text, x - 100.0f, y - 12.0f, x - 9.0f, y - 1.0f, kInk,
                            Style(total, false, kEnd));
                lastTotal = y;
            }
        }
    }

    // --- Where the sections are cut: a bar, an arrow that looks, a letter ---------
    for (const Cut& cut : drawing.cuts) {
        const float x = sx(cut.x);
        const float y = top - 26.0f;
        canvas.Line(x, top - 44.0f, x, top - 8.0f, kInk, 0.9f);
        canvas.Line(x, y, x + 30.0f, y, kInk, 0.9f);
        Arrowhead(canvas, x, y, -1.0f, 0.0f, 11.0f);
        canvas.Text(std::wstring(1, cut.letter), x + 34.0f, y - 14.0f, x + 64.0f, y + 14.0f,
                    kInk, Style(21.0f, false, kStart));
    }

    if (!drawing.balloons.empty()) {
        const float clear = drawing.cuts.empty() ? 0.0f : 46.0f;
        DrawBalloons(canvas, drawing, left, top - clear, right, bottom, sx, sy);
    }

    // --- Its name and its scale ----------------------------------------------------
    const float center = (left + right) / 2.0f;
    float y = bottom + ChainDepth(xs) + 2.0f;
    canvas.Text(drawing.title, center - 400.0f, y, center + 400.0f, y + drawing.titleSize + 5.0f,
                kInk, Style(drawing.titleSize));
    y += drawing.titleSize + 5.0f;
    canvas.Text(L"Ech. " + ScaleText(placed.oneTo), center - 300.0f, y, center + 300.0f,
                y + 11.0f, kInk, Style(8.0f));
    if (!drawing.note.empty()) {
        canvas.Text(drawing.note, center - 300.0f, y + 12.0f, center + 300.0f, y + 24.0f, kInk,
                    Style(9.0f));
    }
}

// --- The frame, the title block, the list -----------------------------------------

struct SheetData {
    IsoSheetInfo info;
    SteelList list;
    std::wstring materials;  // "S275,S355"
    std::wstring date;
    std::vector<Drawing> drawings;  // all the views, the pages point in it
};

// A cell of the title block: what it is about, then what it says.
void TitleCell(UiCanvas& canvas, float left, float top, float right, float bottom,
               const std::wstring& label, const std::wstring& value, float size = 10.0f) {
    canvas.StrokeRect(left, top, right + 1.0f, bottom + 1.0f, kInk, kThin);
    const float labelWidth = label.empty() ? 0.0f : canvas.TextWidth(label, Style(8.0f)) + 6.0f;
    canvas.PushClip(left + 1.0f, top, right - 1.0f, bottom);
    canvas.Text(label, left + 5.0f, top, right, bottom, kInk, Style(8.0f, false, kStart));
    canvas.Text(value, left + 5.0f + labelWidth, top, right - 3.0f, bottom, kInk,
                Style(size, false, kStart));
    canvas.PopClip();
}

void DrawFrame(UiCanvas& canvas, const SheetData& data, const std::wstring& name,
               const std::wstring& scale, int page, int pageCount) {
    canvas.FillRect(0.0f, 0.0f, kWidth, kHeight, kPaper);
    canvas.StrokeRect(kFrameLeft, kFrameTop, kFrameRight, kFrameBottom, kInk, 0.9f);

    const float l = kTitleLeft, r = kFrameRight;
    const float row = kTitleRow;
    const float y0 = kTitleTop, y1 = y0 + row, y2 = y1 + row, y3 = y2 + row, y4 = y3 + row;
    canvas.FillRect(l, y0, r, kFrameBottom, kPaper);
    const float brand = r - 104.0f;  // the corner that names the software and the sheet

    TitleCell(canvas, l, y0, r, y1, L"Rep\u00E8re :", kAssemblyMark, 10.5f);
    TitleCell(canvas, l, y1, l + 50.0f, y2, L"Affaire :", L"");
    TitleCell(canvas, l + 50.0f, y1, l + 190.0f, y2, L"", data.info.project, 9.0f);
    TitleCell(canvas, l + 190.0f, y1, l + 360.0f, y2, L"D\u00E9signation :", name, 9.0f);
    TitleCell(canvas, l + 360.0f, y1, brand, y2, L"Indice :", L"0", 9.0f);

    TitleCell(canvas, l, y2, l + 50.0f, y4, L"Qt\u00E9 :", L"");
    canvas.StrokeRect(l + 50.0f, y2, l + 190.0f + 1.0f, y4 + 1.0f, kInk, kThin);
    canvas.Text(L"1", l + 50.0f, y2, l + 190.0f, y4, kInk, Style(20.0f));
    TitleCell(canvas, l + 190.0f, y2, l + 360.0f, y3, L"Date :", data.date, 9.0f);
    TitleCell(canvas, l + 360.0f, y2, brand, y3, L"Dessinateur :", data.info.drawnBy, 9.0f);
    TitleCell(canvas, l + 190.0f, y3, l + 360.0f, y4, L"Mat\u00E9riau :", data.materials, 9.5f);
    TitleCell(canvas, l + 360.0f, y3, l + 440.0f, y4, L"Finition :", L"", 9.5f);
    TitleCell(canvas, l + 440.0f, y3, brand, y4, L"Echelle :", scale, 9.5f);

    // The name of the document, its letters set wide apart.
    canvas.StrokeRect(l, y4, brand + 1.0f, kFrameBottom, kInk, kThin);
    const wchar_t heading[] = L"FICHE  D'ASSEMBLAGE";
    const float step = 15.0f;
    float x = l + (brand - l - step * 19.0f) / 2.0f;
    for (const wchar_t letter : heading) {
        if (letter == 0) {
            break;
        }
        canvas.Text(std::wstring(1, letter), x, y4, x + step, kFrameBottom, kInk, Style(15.0f));
        x += step;
    }

    canvas.StrokeRect(brand, y1, r, kFrameBottom, kInk, kThin);
    canvas.Text(L"IdeCAD", brand, y1 + 6.0f, r, y1 + 32.0f, kInk, Style(15.0f, true));
    canvas.Text(L"Folio", brand, y3 - 2.0f, r, y3 + 10.0f, kInk, Style(8.0f));
    canvas.Text(std::to_wstring(page) + L" / " + std::to_wstring(pageCount), brand, y3 + 10.0f, r,
                kFrameBottom - 4.0f, kInk, Style(14.0f));
    canvas.StrokeRect(l, y0, r, kFrameBottom, kInk, 0.9f);
}

const float kListRow = 14.5f;
const float kListWidth = 600.0f;
// Rep., Qte, Profil, Long., Materiau, Poids: shares of the width of the list.
const float kListColumns[] = {0.09f, 0.10f, 0.43f, 0.095f, 0.105f, 0.18f};
// How each column sets its text: marks and counts in the middle, names from
// the left, figures to the right.
const TextStyle::Align kListAligns[] = {TextStyle::Align::Center, TextStyle::Align::Center,
                                        TextStyle::Align::Start,  TextStyle::Align::End,
                                        TextStyle::Align::Center, TextStyle::Align::End};

void ListCells(UiCanvas& canvas, float left, float top, float width, float height,
               const std::vector<std::wstring>& texts, bool head) {
    float x = left;
    for (std::size_t i = 0; i < 6; ++i) {
        const float w = width * kListColumns[i];
        canvas.StrokeRect(x, top, x + w + 1.0f, top + height + 1.0f, kInk, kThin);
        if (i < texts.size()) {
            canvas.Text(texts[i], x + 4.0f, top, x + w - 5.0f, top + height, kInk,
                        Style(10.0f, false, head ? TextStyle::Align::Center : kListAligns[i]));
        }
        x += w;
    }
}

// How many parts fit in a list between two heights, its head and its total
// counted.
std::size_t ListRoom(float top, float bottom) {
    const float rows = (bottom - top - 18.0f - 22.0f - 20.0f) / kListRow;
    return rows < 1.0f ? 1 : static_cast<std::size_t>(rows);
}

// Rows of the list of material, from "first". Returns the bottom of what
// was drawn.
float DrawList(UiCanvas& canvas, const SteelList& list, std::size_t first, std::size_t count,
               float left, float top, float width, bool withTotal) {
    float y = top;
    ListCells(canvas, left, y, width, 18.0f,
              {L"Rep\u00E8re", L"Qt\u00E9", L"Profil", L"Long.", L"Mat\u00E9riau", L"Poids (kg)"},
              true);
    y += 18.0f;
    // What the figures are for.
    const float markEnd = left + width * kListColumns[0];
    const float quantityEnd = markEnd + width * kListColumns[1];
    canvas.StrokeRect(left, y, markEnd + 1.0f, y + 23.0f, kInk, kThin);
    canvas.StrokeRect(markEnd, y, quantityEnd + 1.0f, y + 23.0f, kInk, kThin);
    canvas.StrokeRect(quantityEnd, y, left + width + 1.0f, y + 23.0f, kInk, kThin);
    canvas.Text(kAssemblyMark, left, y, markEnd, y + 22.0f, kInk, Style(10.5f));
    canvas.Text(L"1", markEnd, y, quantityEnd, y + 22.0f, kInk, Style(12.0f));
    canvas.Text(L"Valeurs pour un assemblage", quantityEnd + 6.0f, y, left + width, y + 22.0f,
                kInk, Style(12.0f, false, kStart));
    y += 22.0f;
    for (std::size_t i = first; i < first + count && i < list.items.size(); ++i) {
        const SteelItem& item = list.items[i];
        ListCells(canvas, left, y, width, kListRow,
                  {std::to_wstring(item.mark), std::to_wstring(item.quantity), item.profile,
                   Mm(item.length), item.material, Kg(item.weight)},
                  false);
        y += kListRow;
    }
    if (withTotal) {
        const float weightLeft = left + width * (1.0f - kListColumns[5]);
        canvas.StrokeRect(left, y, weightLeft + 1.0f, y + 21.0f, kInk, kThin);
        canvas.StrokeRect(weightLeft, y, left + width + 1.0f, y + 21.0f, kInk, kThin);
        canvas.Text(L"Total pour un assemblage", left, y, weightLeft, y + 20.0f, kInk,
                    Style(12.0f));
        canvas.Text(Kg(list.totalWeight), weightLeft, y, left + width - 5.0f, y + 20.0f, kInk,
                    Style(12.0f, false, kEnd));
        y += 20.0f;
    }
    canvas.StrokeRect(left, top, left + width + 1.0f, y + 1.0f, kInk, 0.9f);
    return y;
}

// --- Reading the model --------------------------------------------------------------

// One piece of steel of the model, with what the views need of it.
struct Part {
    const SceneObject* object = nullptr;
    int mark = 0;
    Vec3 low, high;  // the box around it
    Vec3 anchor;     // where a leader points
    bool profile = false;
    Vec3 direction;  // of a profile, of length 1
};

bool Near(double a, double b) {
    return std::abs(a - b) < 0.5;
}

void AddStation(std::vector<double>& stations, double value) {
    for (const double known : stations) {
        if (Near(known, value)) {
            return;
        }
    }
    stations.push_back(value);
}

void Finish(std::vector<double>& stations) {
    std::sort(stations.begin(), stations.end());
}

bool Along(const Part& part, Vec3 axis) {
    return part.profile && std::abs(Dot(part.direction, axis)) > 0.999;
}

// One tag per mark among these parts, pointing at the one that is the
// closest to a side where tags stand: the leaders stay short.
std::vector<Balloon> BalloonsOf(const std::vector<const Part*>& parts, const LineView& view,
                                unsigned sides) {
    const auto reach = [&](double x, double y) {
        double best = std::numeric_limits<double>::max();
        if (sides & kTop) {
            best = std::min(best, view.maxY - y);
        }
        if (sides & kRight) {
            best = std::min(best, view.maxX - x);
        }
        if (sides & kLeft) {
            best = std::min(best, x - view.minX);
        }
        return best;
    };
    std::vector<Balloon> balloons;
    for (const Part* part : parts) {
        const double x = view.X(part->anchor), y = view.Y(part->anchor);
        bool known = false;
        for (Balloon& balloon : balloons) {
            if (balloon.mark == part->mark) {
                ++balloon.count;
                known = true;
                if (reach(x, y) < reach(balloon.x, balloon.y) - 0.5) {
                    balloon.x = x;
                    balloon.y = y;
                }
            }
        }
        if (!known) {
            balloons.push_back({x, y, part->mark, 1});
        }
    }
    return balloons;
}

// The middle line of each member that the view shows along its length,
// drawn a little past its ends.
std::vector<ViewLine> AxesOf(const std::vector<const Part*>& parts, const LineView& view) {
    std::vector<ViewLine> axes;
    for (const Part* part : parts) {
        if (!part->profile) {
            continue;
        }
        const SteelData& steel = *part->object->steel;
        const double x1 = view.X(steel.start), y1 = view.Y(steel.start);
        const double x2 = view.X(steel.end), y2 = view.Y(steel.end);
        const double length = std::hypot(x2 - x1, y2 - y1);
        if (length < 100.0) {
            continue;  // seen from its end
        }
        const double past = 80.0 / length;
        axes.push_back({static_cast<float>(x1 - (x2 - x1) * past),
                        static_cast<float>(y1 - (y2 - y1) * past),
                        static_cast<float>(x2 + (x2 - x1) * past),
                        static_cast<float>(y2 + (y2 - y1) * past)});
    }
    return axes;
}

// --- The views already computed --------------------------------------------------
//
// A view with its hidden lines removed is the long part of a sheet. Those
// computed are kept: choosing another corner for the general view, or opening
// the sheets again, only computes what really changed. The key of a view is
// a number made from all that it depends on: the shapes and the two directions.

std::uint64_t Mix(std::uint64_t key, double value) {
    unsigned char bytes[sizeof(double)];
    std::memcpy(bytes, &value, sizeof(double));
    for (const unsigned char byte : bytes) {
        key = (key ^ byte) * 1099511628211ull;  // FNV-1a
    }
    return key;
}

std::uint64_t Mix(std::uint64_t key, Vec3 v) {
    return Mix(Mix(Mix(key, v.x), v.y), v.z);
}

std::uint64_t ViewKey(const std::vector<const SceneObject*>& objects, Vec3 right, Vec3 up) {
    std::uint64_t key = Mix(Mix(14695981039346656037ull, right), up);
    for (const SceneObject* object : objects) {
        key = Mix(key, static_cast<double>(object->solids.size()));
        for (const Solid& solid : object->solids) {
            key = Mix(Mix(Mix(Mix(key, solid.frame.origin), solid.frame.xAxis), solid.frame.yAxis),
                      solid.frame.zAxis);
            key = Mix(key, static_cast<double>(solid.geometry.index()));
            if (const Box* box = std::get_if<Box>(&solid.geometry)) {
                key = Mix(key, Vec3{box->sizeX, box->sizeY, box->sizeZ});
            } else if (const Cylinder* cylinder = std::get_if<Cylinder>(&solid.geometry)) {
                key = Mix(Mix(key, cylinder->radius), cylinder->height);
            } else if (const Cone* cone = std::get_if<Cone>(&solid.geometry)) {
                key = Mix(key, Vec3{cone->bottomRadius, cone->topRadius, cone->height});
            } else if (const Torus* torus = std::get_if<Torus>(&solid.geometry)) {
                key = Mix(key, Vec3{torus->ringRadius, torus->tubeRadius, torus->sweepAngle});
            } else if (const Prism* prism = std::get_if<Prism>(&solid.geometry)) {
                key = Mix(key, prism->height);
                for (const auto& [x, y] : prism->outline) {
                    key = Mix(Mix(key, x), y);
                }
            }
        }
    }
    return key;
}

std::map<std::uint64_t, LineView>& KnownViews() {
    static std::map<std::uint64_t, LineView> views;
    return views;
}

LineView HiddenLines(const std::vector<const SceneObject*>& objects, Vec3 right, Vec3 up) {
    const std::uint64_t key = ViewKey(objects, right, up);
    auto& known = KnownViews();
    const auto found = known.find(key);
    if (found != known.end()) {
        return found->second;
    }
    if (known.size() > 400) {
        known.clear();  // an old model: its views are not asked for again
    }
    return known[key] = DrawHiddenLines(objects, right, up);
}

// Views that will be asked for: those not known yet are computed now, each
// on its own core, instead of one after the other when their turn comes.
struct ViewRequest {
    std::vector<const SceneObject*> objects;
    Vec3 right;
    Vec3 up;
};

void PrepareViews(const std::vector<ViewRequest>& requests) {
    auto& known = KnownViews();
    std::vector<const ViewRequest*> missing;
    std::vector<std::uint64_t> keys;
    for (const ViewRequest& request : requests) {
        const std::uint64_t key = ViewKey(request.objects, request.right, request.up);
        if (!known.count(key) && std::find(keys.begin(), keys.end(), key) == keys.end()) {
            missing.push_back(&request);
            keys.push_back(key);
        }
    }
    std::vector<LineView> made(missing.size());
    int workers = 0;
    ParallelFor(missing.size(), 1, workers, [&](std::size_t first, std::size_t last, int) {
        for (std::size_t i = first; i < last; ++i) {
            made[i] = DrawHiddenLines(missing[i]->objects, missing[i]->right, missing[i]->up);
        }
    });
    for (std::size_t i = 0; i < missing.size(); ++i) {
        known[keys[i]] = std::move(made[i]);
    }
}

std::vector<const SceneObject*> ObjectsOf(const std::vector<const Part*>& parts) {
    std::vector<const SceneObject*> objects;
    for (const Part* part : parts) {
        objects.push_back(part->object);
    }
    return objects;
}

// The heights worth a figure: the foot, the top of each beam, the top of the columns.
std::vector<double> Levels(const std::vector<const Part*>& parts) {
    std::vector<double> levels;
    double foot = std::numeric_limits<double>::infinity();
    for (const Part* part : parts) {
        if (!part->profile) {
            continue;
        }
        foot = std::min(foot, part->low.z);
        if (std::abs(part->direction.z) < 0.001 || std::abs(part->direction.z) > 0.999) {
            AddStation(levels, part->high.z);
        }
    }
    if (std::isfinite(foot)) {
        AddStation(levels, foot);
    }
    Finish(levels);
    return levels;
}

// A plate seen flat, drawn from its sizes: its outline and its holes.
Drawing PlateDrawing(const SteelData& plate) {
    Drawing drawing;
    LineView& view = drawing.view;
    view.right = {1.0, 0.0, 0.0};
    view.up = {0.0, 1.0, 0.0};
    const float w = static_cast<float>(plate.width / 2.0);
    const float l = static_cast<float>(plate.length / 2.0);
    view.lines = {{-w, -l, w, -l}, {w, -l, w, l}, {w, l, -w, l}, {-w, l, -w, -l}};
    view.minX = -w;
    view.maxX = w;
    view.minY = -l;
    view.maxY = l;
    drawing.stationsX = {-w, w};
    drawing.stationsY = {-l, l};
    double diameter = 0.0;
    for (const SteelHole& hole : plate.holes) {
        const int steps = 40;
        const double radius = hole.diameter / 2.0;
        for (int i = 0; i < steps; ++i) {
            const double a = 6.283185307179586 * i / steps;
            const double b = 6.283185307179586 * (i + 1) / steps;
            view.lines.push_back({static_cast<float>(hole.x + radius * std::cos(a)),
                                  static_cast<float>(hole.y + radius * std::sin(a)),
                                  static_cast<float>(hole.x + radius * std::cos(b)),
                                  static_cast<float>(hole.y + radius * std::sin(b))});
        }
        // The cross of its center.
        const float reach = static_cast<float>(radius + 6.0);
        const float x = static_cast<float>(hole.x), y = static_cast<float>(hole.y);
        drawing.axes.push_back({x - reach, y, x + reach, y});
        drawing.axes.push_back({x, y - reach, x, y + reach});
        AddStation(drawing.stationsX, hole.x);
        AddStation(drawing.stationsY, hole.y);
        diameter = hole.diameter;
    }
    Finish(drawing.stationsX);
    Finish(drawing.stationsY);
    drawing.note = L"\u00E9p. " + Mm(plate.thickness);
    if (!plate.holes.empty()) {
        drawing.note += L"  -  " + std::to_wstring(plate.holes.size()) + L" trous \u00D8" +
                        Mm(diameter);
    }
    return drawing;
}

// What a page draws inside the frame.
struct PageSpec {
    std::wstring name;
    std::wstring scale;
    std::function<void(UiCanvas&, const SheetData&)> draw;
};

}  // namespace

SheetDocument BuildAssemblySheets(const Scene& scene, const IsoSheetInfo& info,
                                  const AssemblyViews& views) {
    SheetDocument document;
    const auto data = std::make_shared<SheetData>();
    data->info = info;
    data->list = BuildSteelList(scene);
    data->date = Today();
    if (data->list.items.empty()) {
        return document;
    }
    for (const SteelItem& item : data->list.items) {
        if (data->materials.find(item.material) == std::wstring::npos) {
            data->materials += (data->materials.empty() ? L"" : L",") + item.material;
        }
    }

    // --- The parts ---
    std::vector<Part> parts;
    const auto& objects = scene.Objects();
    Mesh mesh;
    for (std::size_t index = 0; index < objects.size(); ++index) {
        const SceneObject& object = objects[index];
        if (!object.steel || index >= data->list.markOfObject.size()) {
            continue;
        }
        mesh.Clear();
        AppendObject(object, mesh);
        if (mesh.vertices.empty()) {
            continue;
        }
        Part part;
        part.object = &object;
        part.mark = data->list.markOfObject[index];
        part.low = {1e300, 1e300, 1e300};
        part.high = {-1e300, -1e300, -1e300};
        for (const MeshVertex& v : mesh.vertices) {
            part.low = {std::min(part.low.x, static_cast<double>(v.x)),
                        std::min(part.low.y, static_cast<double>(v.y)),
                        std::min(part.low.z, static_cast<double>(v.z))};
            part.high = {std::max(part.high.x, static_cast<double>(v.x)),
                         std::max(part.high.y, static_cast<double>(v.y)),
                         std::max(part.high.z, static_cast<double>(v.z))};
        }
        const SteelData& steel = *object.steel;
        part.profile = steel.kind == SteelData::Kind::Profile;
        if (part.profile) {
            part.anchor = (steel.start + steel.end) * 0.5;
            part.direction = Normalize(steel.end - steel.start);
        } else {
            part.anchor = steel.frame.Point(0.0, 0.0, steel.thickness / 2.0);
        }
        parts.push_back(part);
    }
    if (parts.empty()) {
        return document;
    }
    std::vector<const Part*> all;
    for (const Part& part : parts) {
        all.push_back(&part);
    }

    // The long side of the assembly runs across the elevation.
    Vec3 low = parts[0].low, high = parts[0].high;
    for (const Part& part : parts) {
        low = {std::min(low.x, part.low.x), std::min(low.y, part.low.y),
               std::min(low.z, part.low.z)};
        high = {std::max(high.x, part.high.x), std::max(high.y, part.high.y),
                std::max(high.z, part.high.z)};
    }
    // ... unless another side was asked for. Each side is a quarter turn
    // further around the vertical.
    const bool alongY = high.y - low.y > (high.x - low.x) * 1.2;
    const int side = views.elevation >= 1 && views.elevation <= 4 ? views.elevation - 1
                                                                  : (alongY ? 1 : 0);
    const double turnX[] = {1.0, 0.0, -1.0, 0.0}, turnY[] = {0.0, 1.0, 0.0, -1.0};
    const Vec3 up = {0.0, 0.0, 1.0};
    const Vec3 u = {turnX[side], turnY[side], 0.0};   // across the elevation
    const Vec3 v = {-turnY[side], turnX[side], 0.0};  // towards the back
    const int corner = views.corner >= 0 && views.corner <= 3 ? views.corner : 0;

    // The views are kept in one list and the pages point in it: room is
    // taken once for all of them (the general view, the elevation, the plan,
    // six sections at most, two views per part), so that none ever moves.
    std::vector<Drawing>& drawings = data->drawings;
    drawings.reserve(16 + 2 * data->list.items.size());
    std::vector<PageSpec> pages;

    // The room of a page: all its width above the title block, or all its
    // height beside it.
    const Area wide = {kFrameLeft + 12.0f, kFrameTop + 8.0f, kFrameRight - 12.0f,
                       kTitleTop - 8.0f};
    const Area tall = {kFrameLeft + 12.0f, kFrameTop + 8.0f, kTitleLeft - 12.0f,
                       kFrameBottom - 8.0f};

    // All the views that can be told in advance, at once on all the cores:
    // the three of the whole assembly, and two per part that has its detail.
    {
        const double r = std::sqrt(0.5), s = std::sqrt(1.0 / 6.0);
        const double c = turnX[corner], t = turnY[corner];
        std::vector<ViewRequest> ahead = {
            {ObjectsOf(all), {r * (c + t), r * (t - c), 0.0}, {s * (c - t), s * (t + c), 2.0 * s}},
            {ObjectsOf(all), u, up},
            {ObjectsOf(all), u, v}};
        // (One part per profile and length: the others are the same piece.)
        std::vector<std::pair<std::wstring, long>> seen;
        for (const Part& part : parts) {
            if (part.object->steel && part.object->steel->kind == SteelData::Kind::Profile) {
                const SteelData& steel = *part.object->steel;
                const std::pair<std::wstring, long> piece = {
                    steel.profile, std::lround(Length(steel.end - steel.start))};
                if (std::find(seen.begin(), seen.end(), piece) != seen.end()) {
                    continue;
                }
                seen.push_back(piece);
                const Frame frame = MemberFrame(steel.start, steel.end, steel.roll);
                ahead.push_back({{part.object}, frame.zAxis, frame.yAxis});
                ahead.push_back({{part.object}, frame.xAxis, frame.yAxis});
            }
        }
        PrepareViews(ahead);
    }

    // --- 1. General view and list of material ---
    {
        Drawing iso;
        const double r = std::sqrt(0.5), s = std::sqrt(1.0 / 6.0);
        // From the south-west, then a quarter turn per corner.
        const double c = turnX[corner], t = turnY[corner];
        iso.view = HiddenLines(ObjectsOf(all), {r * (c + t), r * (t - c), 0.0},
                                   {s * (c - t), s * (t + c), 2.0 * s});
        iso.title = L"Vue isom\u00E9trique";
        iso.titleSize = 13.0f;
        iso.sides = kTop | kRight | kLeft;
        iso.balloons = BalloonsOf(all, iso.view, iso.sides);
        drawings.push_back(std::move(iso));
        const std::size_t isoIndex = drawings.size() - 1;

        // The list on the left, under the name of the page; what does not
        // fit goes on pages of its own.
        const float listLeft = kFrameLeft + 14.0f;
        const float listTop = kFrameTop + 86.0f;
        const std::size_t total = data->list.items.size();
        const std::size_t onFirst = std::min(total, ListRoom(listTop, kFrameBottom - 12.0f));

        std::vector<Placed> placed;
        const Area area = {listLeft + kListWidth + 16.0f, kFrameTop + 8.0f, kFrameRight - 12.0f,
                           kTitleTop - 8.0f};
        const double oneTo = ArrangeBest({&drawings[isoIndex]}, {area}, placed);
        pages.push_back({L"Plan d'ensemble", ScaleText(oneTo),
                         [placed, onFirst, total, listLeft, listTop](UiCanvas& canvas,
                                                                     const SheetData& sheet) {
                             canvas.Text(L"Plan d'ensemble", listLeft, kFrameTop + 16.0f,
                                         listLeft + kListWidth, kFrameTop + 70.0f, kInk,
                                         Style(38.0f));
                             for (const Placed& p : placed) {
                                 DrawPlaced(canvas, p);
                             }
                             DrawList(canvas, sheet.list, 0, onFirst, listLeft, listTop,
                                      kListWidth, onFirst == total);
                         }});
        const std::size_t perPage = ListRoom(kFrameTop + 16.0f, kFrameBottom - 12.0f);
        for (std::size_t first = onFirst; first < total; first += perPage) {
            const std::size_t count = std::min(perPage, total - first);
            const bool last = first + count == total;
            pages.push_back({L"Nomenclature (suite)", L"-",
                             [first, count, last, listLeft](UiCanvas& canvas,
                                                            const SheetData& sheet) {
                                 DrawList(canvas, sheet.list, first, count, listLeft,
                                          kFrameTop + 16.0f, kListWidth, last);
                             }});
        }
    }

    // The lines of columns, where sections are cut. Lines that close to
    // each other show the same thing: one section for them.
    std::vector<double> columnLines;
    {
        std::vector<double> every;
        for (const Part& part : parts) {
            if (Along(part, up)) {
                AddStation(every, Dot(part.anchor, u));
            }
        }
        Finish(every);
        for (const double line : every) {
            if (columnLines.empty() || line - columnLines.back() > 400.0) {
                columnLines.push_back(line);
            }
        }
        if (columnLines.size() > 6) {
            columnLines.resize(6);
        }
    }

    // --- 2. Elevation and plan ---
    {
        std::vector<double> across;  // what is measured along the elevation
        std::vector<double> depth;   // ... and towards the back, on the plan
        for (const Part& part : parts) {
            if (Along(part, up) || Along(part, v)) {
                AddStation(across, Dot(part.anchor, u));
            }
            if (Along(part, up) || Along(part, u)) {
                AddStation(depth, Dot(part.anchor, v));
            }
        }
        // Too few axes to measure between: the overall size instead.
        if (across.size() < 2) {
            across = {std::min(Dot(low, u), Dot(high, u)), std::max(Dot(low, u), Dot(high, u))};
        }
        if (depth.size() < 2) {
            depth = {std::min(Dot(low, v), Dot(high, v)), std::max(Dot(low, v), Dot(high, v))};
        }
        Finish(across);
        Finish(depth);

        Drawing elevation;
        elevation.view = HiddenLines(ObjectsOf(all), u, up);
        elevation.axes = AxesOf(all, elevation.view);
        elevation.title = L"El\u00E9vation";
        elevation.stationsX = across;
        elevation.stationsY = Levels(all);
        elevation.levels = true;
        elevation.sides = kTop | kRight;
        elevation.balloons = BalloonsOf(all, elevation.view, elevation.sides);
        drawings.push_back(std::move(elevation));
        const std::size_t elevationIndex = drawings.size() - 1;

        Drawing plan;
        plan.view = HiddenLines(ObjectsOf(all), u, v);
        plan.axes = AxesOf(all, plan.view);
        plan.title = L"Vue en plan";
        plan.stationsX = across;
        plan.stationsY = depth;
        plan.sides = kRight;
        plan.balloons = BalloonsOf(all, plan.view, plan.sides);
        for (std::size_t i = 0; i < columnLines.size(); ++i) {
            plan.cuts.push_back({columnLines[i], static_cast<wchar_t>(L'A' + i)});
        }
        drawings.push_back(std::move(plan));
        const std::size_t planIndex = drawings.size() - 1;

        std::vector<Placed> placed;
        const double oneTo = ArrangeBest({&drawings[elevationIndex], &drawings[planIndex]},
                                         {wide, tall}, placed);
        pages.push_back({L"El\u00E9vation et plan", ScaleText(oneTo),
                         [placed](UiCanvas& canvas, const SheetData&) {
                             for (const Placed& p : placed) {
                                 DrawPlaced(canvas, p);
                             }
                         }});
    }

    // --- 3. A section at each line of columns ---
    {
        std::vector<std::size_t> sections;
        {
            // The sections, at once too.
            std::vector<ViewRequest> ahead;
            for (std::size_t i = 0; i < columnLines.size(); ++i) {
                std::vector<const SceneObject*> cut;
                for (const Part& part : parts) {
                    const double a = Dot(part.low, u), b = Dot(part.high, u);
                    if (std::min(a, b) <= columnLines[i] + 200.0 &&
                        std::max(a, b) >= columnLines[i] - 200.0) {
                        cut.push_back(part.object);
                    }
                }
                if (!cut.empty()) {
                    ahead.push_back({std::move(cut), v, up});
                }
            }
            PrepareViews(ahead);
        }
        for (std::size_t i = 0; i < columnLines.size(); ++i) {
            // What stands on the line, or close enough to be bolted to it.
            std::vector<const Part*> cut;
            for (const Part& part : parts) {
                const double a = Dot(part.low, u), b = Dot(part.high, u);
                if (std::min(a, b) <= columnLines[i] + 200.0 &&
                    std::max(a, b) >= columnLines[i] - 200.0) {
                    cut.push_back(&part);
                }
            }
            if (cut.empty()) {
                continue;
            }
            Drawing section;
            section.view = HiddenLines(ObjectsOf(cut), v, up);
            section.axes = AxesOf(cut, section.view);
            const std::wstring letter(1, static_cast<wchar_t>(L'A' + i));
            section.title = L"Coupe " + letter + L" - " + letter;
            section.titleSize = 22.0f;
            for (const Part* part : cut) {
                if (Along(*part, up) || Along(*part, u)) {
                    AddStation(section.stationsX, Dot(part->anchor, v));
                }
            }
            if (section.stationsX.size() < 2) {
                section.stationsX = {section.view.minX, section.view.maxX};
            }
            Finish(section.stationsX);
            section.stationsY = Levels(cut);
            section.levels = true;
            section.sides = kTop | kRight;
            section.balloons = BalloonsOf(cut, section.view, section.sides);
            drawings.push_back(std::move(section));
            sections.push_back(drawings.size() - 1);
        }
        const std::size_t perPage = 3;
        for (std::size_t first = 0; first < sections.size(); first += perPage) {
            std::vector<const Drawing*> shown;
            for (std::size_t i = first; i < std::min(first + perPage, sections.size()); ++i) {
                shown.push_back(&drawings[sections[i]]);
            }
            std::vector<Placed> placed;
            const double oneTo = ArrangeBest(shown, {wide, tall}, placed);
            pages.push_back({L"Coupes", ScaleText(oneTo),
                             [placed](UiCanvas& canvas, const SheetData&) {
                                 for (const Placed& p : placed) {
                                     DrawPlaced(canvas, p);
                                 }
                             }});
        }
    }

    // --- 4. Each part on its own ---
    {
        // Six parts a page at most; fewer share the page between them, so
        // that each is drawn as large as it can be.
        const std::size_t perPage = 6;
        const float headHeight = 30.0f;
        struct Detail {
            std::size_t item;
            Area cell;
            std::vector<Placed> placed;
        };
        const std::size_t partCount = data->list.items.size();
        std::vector<Detail> details;
        for (std::size_t i = 0; i < data->list.items.size(); ++i) {
            const SteelItem& item = data->list.items[i];
            const Part* sample = nullptr;
            for (const Part& part : parts) {
                if (part.mark == item.mark) {
                    sample = &part;
                    break;
                }
            }
            if (!sample) {
                continue;
            }
            const std::size_t slot = details.size() % perPage;
            const std::size_t onPage =
                std::min(perPage, partCount - (details.size() - slot));
            const std::size_t columns = onPage == 4 ? 2 : std::min<std::size_t>(onPage, 3);
            const std::size_t rows = (onPage + columns - 1) / columns;
            const float cellWidth = wide.Width() / static_cast<float>(columns);
            const float cellHeight = wide.Height() / static_cast<float>(rows);
            const float cellLeft = wide.left + cellWidth * static_cast<float>(slot % columns);
            const float cellTop = wide.top + cellHeight * static_cast<float>(slot / columns);
            const Area body = {cellLeft + 8.0f, cellTop + headHeight, cellLeft + cellWidth - 8.0f,
                               cellTop + cellHeight - 6.0f};
            const SteelData& steel = *sample->object->steel;
            Detail detail;
            detail.item = i;
            detail.cell = {cellLeft, cellTop, cellLeft + cellWidth, cellTop + cellHeight};
            if (sample->profile) {
                const Frame frame = MemberFrame(steel.start, steel.end, steel.roll);
                // Seen from the side, over its whole length...
                Drawing side;
                side.view = HiddenLines({sample->object}, frame.zAxis, frame.yAxis);
                side.axes = AxesOf({sample}, side.view);
                side.title = L"Vue de c\u00F4t\u00E9";
                side.titleSize = 11.0f;
                side.stationsX = {side.view.minX, side.view.maxX};
                drawings.push_back(std::move(side));
                const std::size_t sideIndex = drawings.size() - 1;
                // ... and from its end, larger.
                Drawing end;
                end.view = HiddenLines({sample->object}, frame.xAxis, frame.yAxis);
                end.title = L"Section";
                end.titleSize = 11.0f;
                end.stationsX = {end.view.minX, end.view.maxX};
                end.stationsY = {end.view.minY, end.view.maxY};
                drawings.push_back(std::move(end));
                const std::size_t endIndex = drawings.size() - 1;

                const float split = body.top + body.Height() * 0.40f;
                std::vector<Placed> one;
                if (Arrange({&drawings[sideIndex]}, {body.left, body.top, body.right, split}, true,
                            one) != 0.0) {
                    detail.placed.insert(detail.placed.end(), one.begin(), one.end());
                }
                if (Arrange({&drawings[endIndex]}, {body.left, split, body.right, body.bottom},
                            true, one) != 0.0) {
                    detail.placed.insert(detail.placed.end(), one.begin(), one.end());
                }
            } else {
                Drawing flat = PlateDrawing(steel);
                flat.title = L"Vue de face";
                flat.titleSize = 11.0f;
                drawings.push_back(std::move(flat));
                std::vector<Placed> one;
                if (Arrange({&drawings.back()}, body, true, one) != 0.0) {
                    detail.placed = one;
                }
            }
            details.push_back(std::move(detail));
        }
        for (std::size_t first = 0; first < details.size(); first += perPage) {
            std::vector<Detail> shown(
                details.begin() + static_cast<std::ptrdiff_t>(first),
                details.begin() +
                    static_cast<std::ptrdiff_t>(std::min(first + perPage, details.size())));
            pages.push_back(
                {L"D\u00E9tails des pi\u00E8ces", L"Diverses",
                 [shown, headHeight](UiCanvas& canvas, const SheetData& sheet) {
                     for (std::size_t slot = 0; slot < shown.size(); ++slot) {
                         const Detail& detail = shown[slot];
                         const SteelItem& item = sheet.list.items[detail.item];
                         const float left = detail.cell.left, top = detail.cell.top;
                         const float cellWidth = detail.cell.Width();
                         const float cellHeight = detail.cell.Height();
                         canvas.StrokeRect(left + 3.0f, top + 3.0f, left + cellWidth - 3.0f,
                                           top + cellHeight - 3.0f, kInk, kThin);
                         canvas.Line(left + 3.0f, top + headHeight - 3.0f,
                                     left + cellWidth - 3.0f, top + headHeight - 3.0f, kInk,
                                     kThin);
                         // The mark in its tag, then what the part is.
                         const float cy = top + headHeight / 2.0f;
                         Tag(canvas, std::to_wstring(item.mark), left + 24.0f, cy);
                         std::wstring line = item.profile;
                         if (!item.plate) {
                             line += L"   L = " + Mm(item.length);
                         }
                         line += L"   " + item.material + L"   Qt\u00E9 " +
                                 std::to_wstring(item.quantity) + L"   " + Kg(item.weight) +
                                 L" kg";
                         canvas.PushClip(left + 40.0f, top, left + cellWidth - 8.0f,
                                         top + headHeight);
                         canvas.Text(line, left + 46.0f, top + 3.0f, left + 2000.0f,
                                     top + headHeight - 3.0f, kInk, Style(11.0f, false, kStart));
                         canvas.PopClip();
                         for (const Placed& p : detail.placed) {
                             DrawPlaced(canvas, p);
                         }
                     }
                 }});
        }
    }

    // --- The pages, each in its frame ---
    const int pageCount = static_cast<int>(pages.size());
    for (int index = 0; index < pageCount; ++index) {
        const PageSpec& spec = pages[static_cast<std::size_t>(index)];
        SheetPage page;
        page.name = spec.name;
        page.width = kWidth;
        page.height = kHeight;
        page.draw = [data, spec, index, pageCount](UiCanvas& canvas) {
            DrawFrame(canvas, *data, spec.name, spec.scale, index + 1, pageCount);
            spec.draw(canvas, *data);
        };
        document.pages.push_back(std::move(page));
    }
    document.title = std::wstring(L"Fiches d'assemblage  ") + kAssemblyMark;
    document.details = info.project.empty() ? std::wstring(L"A3 paysage")
                                            : info.project + L"  \u00B7  A3 paysage";
    document.fileName = std::wstring(L"Fiche d'assemblage ") + kAssemblyMark;
    int pieces = 0;
    for (const SteelItem& item : data->list.items) {
        pieces += item.quantity;
    }
    // In the order of the members of AssemblyViews.
    const wchar_t* sides[] = {L"Face", L"Droite", L"Arri\u00E8re", L"Gauche"};
    document.options = {
        {L"\u00C9l\u00E9vation vue de",
         {std::wstring(L"Auto (") + sides[side] + L")", sides[0], sides[1], sides[2], sides[3]},
         views.elevation >= 1 && views.elevation <= 4 ? views.elevation : 0},
        {L"Iso vue de", {L"Sud-ouest", L"Sud-est", L"Nord-est", L"Nord-ouest"}, corner},
    };
    document.properties = {
        {L"Projet", info.project.empty() ? L"-" : info.project},
        {L"Assemblage", kAssemblyMark},
        {L"Pi\u00E8ces", std::to_wstring(pieces) + L" en " +
                            std::to_wstring(data->list.items.size()) + L" rep\u00E8res"},
        {L"Poids total", Kg(data->list.totalWeight) + L" kg"},
        {L"Mat\u00E9riaux", data->materials},
        {L"Dessin\u00E9 par", info.drawnBy.empty() ? L"-" : info.drawnBy},
        {L"Date", data->date},
    };
    return document;
}
