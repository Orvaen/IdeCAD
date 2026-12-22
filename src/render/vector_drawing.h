#pragma once

#include <windows.h>

#include <string>
#include <vector>

// A drawing kept as shapes instead of pixels: what a canvas records when it
// is asked to (UiCanvas::StartRecording), and what a PDF is written from.
// Lines stay lines whatever the zoom or the printer.

// An outline. "verbs" holds one letter per step and "points" their
// coordinates in order: 'M' move to (x y), 'L' line to (x y), 'C' curve to
// (two control points then the end: 6 numbers), 'Z' close the figure.
struct VectorPath {
    std::string verbs;
    std::vector<float> points;
    bool evenOdd = false;  // how a filled outline that crosses itself is filled

    void MoveTo(float x, float y) {
        verbs += 'M';
        points.insert(points.end(), {x, y});
    }
    void LineTo(float x, float y) {
        verbs += 'L';
        points.insert(points.end(), {x, y});
    }
    void CurveTo(float x1, float y1, float x2, float y2, float x, float y) {
        verbs += 'C';
        points.insert(points.end(), {x1, y1, x2, y2, x, y});
    }
    void Close() { verbs += 'Z'; }
};

struct VectorOp {
    enum class Kind {
        Fill,      // "path" filled with "color"
        Stroke,    // "path" drawn with a pen of "width"
        Glyph,     // one character: the outline "glyph" of the document, placed by "matrix"
        PushClip,  // nothing is drawn outside "path" until PopClip
        PopClip,
    };
    Kind kind = Kind::Fill;
    COLORREF color = 0;
    float width = 1.0f;
    VectorPath path;  // in units of the page, Y pointing down
    int glyph = 0;
    // From the units of the glyph to those of the page:
    // x' = x*m[0] + y*m[2] + m[4], y' = x*m[1] + y*m[3] + m[5].
    float matrix[6] = {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
};

struct VectorPage {
    float width = 0.0f;  // in its own units
    float height = 0.0f;
    float paperWidthMm = 420.0f;
    std::vector<VectorOp> ops;
};

struct VectorDocument {
    std::vector<VectorPage> pages;
    // The outline of each character in use, drawn once and placed many
    // times. Text is kept as outlines: the file needs no font.
    std::vector<VectorPath> glyphs;
};
