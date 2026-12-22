#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/com_ptr.h"
#include "render/vector_drawing.h"

// How a piece of text is drawn inside its rectangle.
struct TextStyle {
    float size = 12.0f;  // in pixels
    bool bold = false;
    enum class Align { Start, Center, End };
    Align horizontal = Align::Start;
    Align vertical = Align::Center;
    bool wrap = false;  // continue on the next line when the text is too wide
    // Windows' own pictogram font instead of the text font: the characters
    // are the glyphs of "Segoe Fluent Icons" (Windows 11), e.g. L"\uE8BB".
    bool icons = false;
    // The plain typeface of technical drawings (Arial) instead of the one of
    // the interface: what a sheet of paper is lettered with.
    bool plain = false;
};

// The drawing surface of the 2D interface (ribbon, buttons, text), on top of
// the 3D scene. Coordinates are pixels of the window, origin top-left.
// Built on Direct2D and DirectWrite.
class UiCanvas {
public:
    UiCanvas() = default;
    ~UiCanvas() { DropRecording(); }
    UiCanvas(const UiCanvas&) = delete;
    UiCanvas& operator=(const UiCanvas&) = delete;

    bool Initialize();
    void Release();

    // From StartRecording to FinishRecording nothing is painted: what is
    // drawn is kept as shapes, page after page, to be written as a PDF. No
    // target is needed, and Begin and End are not called.
    void StartRecording();
    void NewRecordedPage(float width, float height, float paperWidthMm);
    VectorDocument FinishRecording();

    // Draws on the given image until ReleaseTarget.
    bool AttachTo(IDXGISurface* surface);
    // Draws straight in a window of its own (one that has no 3D scene), and
    // follows its size.
    bool AttachToWindow(HWND hwnd);
    void ResizeWindowTarget(UINT width, UINT height);
    // Draws in a picture held in memory, to be written to a file.
    bool AttachToBitmap(IWICBitmap* bitmap);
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
    // Where a caret stands in a single line of text: x of each position
    // between characters, from 0 (before the first) to the full width (after
    // the last). One more entry than the text has characters.
    std::vector<float> TextEdges(const std::wstring& text, const TextStyle& style = {});

    // From here to the next Begin or SetView, everything is drawn "scale"
    // times larger and moved by (x, y) pixels: a sheet keeps its own
    // coordinates whatever the zoom it is looked at.
    void SetView(float scale, float x, float y);

    // Pens are never thinner than this many pixels on screen, whatever the
    // view: the fine lines of a sheet looked at from afar stay visible.
    // 0 (the default) leaves them as asked.
    void SetMinStroke(float pixels) { minStroke_ = pixels; }
    // Text smoothed in grey instead of the colored fringes of ClearType:
    // for black text on white paper, zoomed at will.
    void SetGreyText(bool grey);

    // Small pictures kept by the target and drawn again at no cost (the
    // thumbnails of sheets). Between BeginPicture and EndPicture everything
    // is drawn in a new picture of the given size, on white; EndPicture
    // returns its number for DrawPicture. They are lost with the target:
    // PictureGeneration changes when they must be made again.
    bool BeginPicture(float width, float height);
    int EndPicture();
    void DrawPicture(int picture, float left, float top, float right, float bottom);
    void ClearPictures();
    unsigned PictureGeneration() const { return pictureGeneration_; }

    // Nothing is drawn outside this rectangle until PopClip.
    void PushClip(float left, float top, float right, float bottom);
    void PopClip();

private:
    struct Recorder;
    void DropRecording();
    void ToPage(VectorPath& path) const;
    float PageScale() const;
    void Record(VectorOp::Kind kind, VectorPath path, COLORREF color, float width = 1.0f);
    void RecordText(const std::wstring& text, float left, float top, float right, float bottom,
                    COLORREF color, const TextStyle& style);
    static VectorPath RectPath(float left, float top, float right, float bottom);
    static VectorPath RoundedPath(float left, float top, float right, float bottom, float radiusX,
                                  float radiusY);
    static VectorPath PolygonPath(const std::vector<std::pair<float, float>>& corners);

    ID2D1SolidColorBrush* Brush(COLORREF color);
    IDWriteTextFormat* Format(const TextStyle& style);
    bool BuildPolygon(const std::vector<std::pair<float, float>>& corners,
                      ComPtr<ID2D1PathGeometry>& geometry);

    // Loads the typeface carried in the executable. Without it (an old
    // Windows, a damaged file), the text falls back on Segoe UI.
    void LoadEmbeddedFonts();
    // What every target needs once created: its brush and how text is smoothed.
    bool PrepareTarget(bool clearType);

    ComPtr<ID2D1Factory> factory_;
    ComPtr<IDWriteFactory> textFactory_;
    // Our own fonts, apart from those installed in Windows; empty when they
    // could not be loaded.
    ComPtr<IDWriteFontCollection> fonts_;
    ComPtr<IDWriteFontFileLoader> fontLoader_;
    ComPtr<ID2D1RenderTarget> target_;
    // target_ again when it is the one of a window (it alone can be resized);
    // not counted: target_ holds the object.
    ID2D1HwndRenderTarget* windowTarget_ = nullptr;
    ComPtr<ID2D1SolidColorBrush> brush_;
    D2D1_MATRIX_3X2_F view_ = {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};  // see SetView
    float minStroke_ = 0.0f;
    float Pen(float width) const;
    std::vector<ID2D1Bitmap*> pictures_;
    unsigned pictureGeneration_ = 0;
    ID2D1RenderTarget* pictureParent_ = nullptr;  // the target, while a picture is drawn
    D2D1_MATRIX_3X2_F pictureView_ = {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
    // While recording: what is kept, and the view with the turn of the text
    // being drawn, if any.
    Recorder* recorder_ = nullptr;
    D2D1_MATRIX_3X2_F transform_ = {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
    // One text format per (size, font and weight) in use.
    std::map<std::pair<int, int>, IDWriteTextFormat*> formats_;
};
