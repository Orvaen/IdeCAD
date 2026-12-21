#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/com_ptr.h"

// How a piece of text is drawn inside its rectangle.
struct TextStyle {
    float size = 12.0f;  // in pixels
    bool bold = false;
    enum class Align { Start, Center, End };
    Align horizontal = Align::Start;
    Align vertical = Align::Center;
    bool wrap = false;  // continue on the next line when the text is too wide
};

// The drawing surface of the 2D interface (ribbon, buttons, text), on top of
// the 3D scene. Coordinates are pixels of the window, origin top-left.
// Built on Direct2D and DirectWrite.
class UiCanvas {
public:
    bool Initialize();
    void Release();

    // Draws on the given image until ReleaseTarget.
    bool AttachTo(IDXGISurface* surface);
    void ReleaseTarget();
    bool HasTarget() const { return static_cast<bool>(target_); }

    void Begin();
    // Returns false when the target was lost and must be attached again.
    bool End();

    // Darkens a rectangle: black at the given opacity (0 to 1).
    void Dim(float left, float top, float right, float bottom, float opacity);
    void FillRect(float left, float top, float right, float bottom, COLORREF color);
    void StrokeRect(float left, float top, float right, float bottom, COLORREF color,
                    float width = 1.0f);
    void FillRoundedRect(float left, float top, float right, float bottom, float radius,
                         COLORREF color);
    void StrokeRoundedRect(float left, float top, float right, float bottom, float radius,
                           COLORREF color, float width = 1.0f);
    void Line(float x1, float y1, float x2, float y2, COLORREF color, float width = 1.0f);
    void StrokeEllipse(float centerX, float centerY, float radiusX, float radiusY, COLORREF color,
                       float width = 1.0f);
    // A closed shape given by its corners, as (x, y) pairs.
    void FillPolygon(const std::vector<std::pair<float, float>>& corners, COLORREF color);
    void StrokePolygon(const std::vector<std::pair<float, float>>& corners, COLORREF color,
                       float width = 1.0f);

    void Text(const std::wstring& text, float left, float top, float right, float bottom,
              COLORREF color, const TextStyle& style = {});
    // One line of text centered on a point and turned by an angle in degrees
    // (clockwise on screen).
    void RotatedText(const std::wstring& text, float centerX, float centerY, float degrees,
                     COLORREF color, const TextStyle& style = {});
    // Width in pixels of a single line of text.
    float TextWidth(const std::wstring& text, const TextStyle& style = {});

private:
    ID2D1SolidColorBrush* Brush(COLORREF color);
    IDWriteTextFormat* Format(const TextStyle& style);
    bool BuildPolygon(const std::vector<std::pair<float, float>>& corners,
                      ComPtr<ID2D1PathGeometry>& geometry);

    ComPtr<ID2D1Factory> factory_;
    ComPtr<IDWriteFactory> textFactory_;
    ComPtr<ID2D1RenderTarget> target_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    // One text format per (size, weight) in use.
    std::map<std::pair<int, bool>, IDWriteTextFormat*> formats_;
};
