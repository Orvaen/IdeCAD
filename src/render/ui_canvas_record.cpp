// The recording side of the canvas: the same drawing calls, kept as shapes
// (see vector_drawing.h) instead of being painted. Text becomes outlines,
// asked from DirectWrite one character at a time.

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <utility>

#include "render/ui_canvas.h"

namespace {

// Outlines are asked at this size and scaled where they are placed.
const float kGlyphUnits = 1000.0f;

// Receives the outline of a glyph from DirectWrite.
class OutlineSink final : public ID2D1SimplifiedGeometrySink {
public:
    explicit OutlineSink(VectorPath& path) : path_(path) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) noexcept override {
        if (IsEqualIID(id, IID_IUnknown)) {
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    // Lives on the stack of its only user: not counted.
    ULONG STDMETHODCALLTYPE AddRef() noexcept override { return 1; }
    ULONG STDMETHODCALLTYPE Release() noexcept override { return 1; }

    void STDMETHODCALLTYPE SetFillMode(D2D1_FILL_MODE mode) noexcept override {
        path_.evenOdd = mode == D2D1_FILL_MODE_ALTERNATE;
    }
    void STDMETHODCALLTYPE SetSegmentFlags(D2D1_PATH_SEGMENT) noexcept override {}
    void STDMETHODCALLTYPE BeginFigure(D2D1_POINT_2F start, D2D1_FIGURE_BEGIN) noexcept override {
        path_.MoveTo(start.x, start.y);
    }
    void STDMETHODCALLTYPE AddLines(const D2D1_POINT_2F* points, UINT32 count) noexcept override {
        for (UINT32 i = 0; i < count; ++i) {
            path_.LineTo(points[i].x, points[i].y);
        }
    }
    void STDMETHODCALLTYPE AddBeziers(const D2D1_BEZIER_SEGMENT* beziers, UINT32 count) noexcept override {
        for (UINT32 i = 0; i < count; ++i) {
            path_.CurveTo(beziers[i].point1.x, beziers[i].point1.y, beziers[i].point2.x,
                          beziers[i].point2.y, beziers[i].point3.x, beziers[i].point3.y);
        }
    }
    void STDMETHODCALLTYPE EndFigure(D2D1_FIGURE_END) noexcept override { path_.Close(); }
    HRESULT STDMETHODCALLTYPE Close() noexcept override { return S_OK; }

private:
    VectorPath& path_;
};

// Receives a laid out text from DirectWrite, run by run, and hands over each
// of its glyphs with the place of its origin on the baseline.
class GlyphCollector final : public IDWriteTextRenderer {
public:
    using Receiver =
        std::function<void(IDWriteFontFace* face, UINT16 glyph, float emSize, float x, float y)>;
    explicit GlyphCollector(Receiver receiver) : receiver_(std::move(receiver)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) noexcept override {
        if (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, __uuidof(IDWritePixelSnapping)) ||
            IsEqualIID(id, __uuidof(IDWriteTextRenderer))) {
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() noexcept override { return 1; }
    ULONG STDMETHODCALLTYPE Release() noexcept override { return 1; }

    // Outlines are placed exactly: no rounding to the pixels of a screen.
    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* disabled) noexcept override {
        *disabled = TRUE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* transform) noexcept override {
        *transform = {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* pixels) noexcept override {
        *pixels = 1.0f;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT originX, FLOAT originY,
                                           DWRITE_MEASURING_MODE, const DWRITE_GLYPH_RUN* run,
                                           const DWRITE_GLYPH_RUN_DESCRIPTION*,
                                           IUnknown*) noexcept override {
        float x = originX;
        for (UINT32 i = 0; i < run->glyphCount; ++i) {
            float glyphX = x, glyphY = originY;
            if (run->glyphOffsets) {
                glyphX += run->glyphOffsets[i].advanceOffset;
                glyphY -= run->glyphOffsets[i].ascenderOffset;
            }
            receiver_(run->fontFace, run->glyphIndices[i], run->fontEmSize, glyphX, glyphY);
            if (run->glyphAdvances) {
                x += run->glyphAdvances[i];
            }
        }
        return S_OK;
    }
    // The interface draws no underlined or struck text, and no objects in it.
    HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*,
                                            IUnknown*) noexcept override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*,
                                                IUnknown*) noexcept override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL,
                                               BOOL, IUnknown*) noexcept override {
        return S_OK;
    }

private:
    Receiver receiver_;
};

}  // namespace

struct UiCanvas::Recorder {
    VectorDocument document;
    // Where the outlines of a (font, glyph) already met are in the document.
    std::map<std::pair<IDWriteFontFace*, UINT16>, int> glyphs;
    // The fonts met, held so that their addresses keep naming them.
    std::vector<IDWriteFontFace*> faces;

    ~Recorder() {
        for (IDWriteFontFace* face : faces) {
            face->Release();
        }
    }

    // -1 for a glyph that draws nothing (a space).
    int GlyphOf(IDWriteFontFace* face, UINT16 glyph) {
        const auto key = std::make_pair(face, glyph);
        const auto found = glyphs.find(key);
        if (found != glyphs.end()) {
            return found->second;
        }
        bool known = false;
        for (IDWriteFontFace* held : faces) {
            known = known || held == face;
        }
        if (!known) {
            face->AddRef();
            faces.push_back(face);
        }
        VectorPath path;
        OutlineSink sink(path);
        int index = -1;
        if (SUCCEEDED(face->GetGlyphRunOutline(kGlyphUnits, &glyph, nullptr, nullptr, 1, FALSE,
                                               FALSE, &sink)) &&
            !path.verbs.empty()) {
            index = static_cast<int>(document.glyphs.size());
            document.glyphs.push_back(std::move(path));
        }
        glyphs.emplace(key, index);
        return index;
    }
};

void UiCanvas::StartRecording() {
    delete recorder_;
    recorder_ = new Recorder;
    view_ = D2D1::Matrix3x2F::Identity();
    transform_ = view_;
}

void UiCanvas::NewRecordedPage(float width, float height, float paperWidthMm) {
    if (!recorder_) {
        return;
    }
    VectorPage page;
    page.width = width;
    page.height = height;
    page.paperWidthMm = paperWidthMm;
    recorder_->document.pages.push_back(std::move(page));
    view_ = D2D1::Matrix3x2F::Identity();
    transform_ = view_;
}

VectorDocument UiCanvas::FinishRecording() {
    VectorDocument document;
    if (recorder_) {
        document = std::move(recorder_->document);
        delete recorder_;
        recorder_ = nullptr;
    }
    return document;
}

void UiCanvas::DropRecording() {
    delete recorder_;
    recorder_ = nullptr;
}

// Moves an outline given in the coordinates of the drawing calls to those of
// the page.
void UiCanvas::ToPage(VectorPath& path) const {
    for (std::size_t i = 0; i + 1 < path.points.size(); i += 2) {
        const float x = path.points[i], y = path.points[i + 1];
        path.points[i] = x * transform_.m11 + y * transform_.m21 + transform_.dx;
        path.points[i + 1] = x * transform_.m12 + y * transform_.m22 + transform_.dy;
    }
}

float UiCanvas::PageScale() const {
    return std::sqrt(std::abs(transform_.m11 * transform_.m22 - transform_.m12 * transform_.m21));
}

void UiCanvas::Record(VectorOp::Kind kind, VectorPath path, COLORREF color, float width) {
    if (!recorder_ || recorder_->document.pages.empty()) {
        return;
    }
    ToPage(path);
    VectorOp op;
    op.kind = kind;
    op.color = color;
    op.width = width * PageScale();
    op.path = std::move(path);
    recorder_->document.pages.back().ops.push_back(std::move(op));
}

void UiCanvas::RecordText(const std::wstring& text, float left, float top, float right,
                          float bottom, COLORREF color, const TextStyle& style) {
    IDWriteTextFormat* format = Format(style);
    ComPtr<IDWriteTextLayout> layout;
    if (!recorder_ || recorder_->document.pages.empty() || text.empty() || !format ||
        FAILED(textFactory_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                              format, std::max(right - left, 0.0f),
                                              std::max(bottom - top, 0.0f), layout.Put()))) {
        return;
    }
    std::vector<VectorOp>& ops = recorder_->document.pages.back().ops;
    GlyphCollector collector(
        [&](IDWriteFontFace* face, UINT16 glyph, float emSize, float x, float y) {
            const int index = recorder_->GlyphOf(face, glyph);
            if (index < 0) {
                return;
            }
            const float scale = emSize / kGlyphUnits;
            VectorOp op;
            op.kind = VectorOp::Kind::Glyph;
            op.color = color;
            op.glyph = index;
            // The glyph scaled and put at its origin, then the view.
            op.matrix[0] = scale * transform_.m11;
            op.matrix[1] = scale * transform_.m12;
            op.matrix[2] = scale * transform_.m21;
            op.matrix[3] = scale * transform_.m22;
            op.matrix[4] = x * transform_.m11 + y * transform_.m21 + transform_.dx;
            op.matrix[5] = x * transform_.m12 + y * transform_.m22 + transform_.dy;
            ops.push_back(std::move(op));
        });
    layout->Draw(nullptr, &collector, left, top);
}

// --- Outlines of the shapes of the canvas -------------------------------------

VectorPath UiCanvas::RectPath(float left, float top, float right, float bottom) {
    VectorPath path;
    path.MoveTo(left, top);
    path.LineTo(right, top);
    path.LineTo(right, bottom);
    path.LineTo(left, bottom);
    path.Close();
    return path;
}

// A quarter of a circle is close to a curve whose control points stand at
// this part of the radius from its ends.
VectorPath UiCanvas::RoundedPath(float left, float top, float right, float bottom, float radiusX,
                                 float radiusY) {
    const float k = 0.5522848f;
    const float rx = std::min(radiusX, (right - left) / 2.0f);
    const float ry = std::min(radiusY, (bottom - top) / 2.0f);
    const float cx = rx * (1.0f - k), cy = ry * (1.0f - k);
    VectorPath path;
    path.MoveTo(left + rx, top);
    path.LineTo(right - rx, top);
    path.CurveTo(right - cx, top, right, top + cy, right, top + ry);
    path.LineTo(right, bottom - ry);
    path.CurveTo(right, bottom - cy, right - cx, bottom, right - rx, bottom);
    path.LineTo(left + rx, bottom);
    path.CurveTo(left + cx, bottom, left, bottom - cy, left, bottom - ry);
    path.LineTo(left, top + ry);
    path.CurveTo(left, top + cy, left + cx, top, left + rx, top);
    path.Close();
    return path;
}

VectorPath UiCanvas::PolygonPath(const std::vector<std::pair<float, float>>& corners) {
    VectorPath path;
    path.evenOdd = true;  // as Direct2D fills them
    for (std::size_t i = 0; i < corners.size(); ++i) {
        if (i == 0) {
            path.MoveTo(corners[i].first, corners[i].second);
        } else {
            path.LineTo(corners[i].first, corners[i].second);
        }
    }
    path.Close();
    return path;
}
