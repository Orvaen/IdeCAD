#include "render/ui_canvas.h"

namespace {

const wchar_t kFontFamily[] = L"Segoe UI";

D2D1_COLOR_F ToColor(COLORREF color) {
    return D2D1::ColorF(GetRValue(color) / 255.0f, GetGValue(color) / 255.0f,
                        GetBValue(color) / 255.0f);
}

DWRITE_TEXT_ALIGNMENT ToTextAlignment(TextStyle::Align align) {
    switch (align) {
        case TextStyle::Align::Center: return DWRITE_TEXT_ALIGNMENT_CENTER;
        case TextStyle::Align::End:    return DWRITE_TEXT_ALIGNMENT_TRAILING;
        default:                       return DWRITE_TEXT_ALIGNMENT_LEADING;
    }
}

DWRITE_PARAGRAPH_ALIGNMENT ToParagraphAlignment(TextStyle::Align align) {
    switch (align) {
        case TextStyle::Align::Center: return DWRITE_PARAGRAPH_ALIGNMENT_CENTER;
        case TextStyle::Align::End:    return DWRITE_PARAGRAPH_ALIGNMENT_FAR;
        default:                       return DWRITE_PARAGRAPH_ALIGNMENT_NEAR;
    }
}

}  // namespace

bool UiCanvas::Initialize() {
    Release();
    return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.Put())) &&
           SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                         reinterpret_cast<IUnknown**>(textFactory_.Put())));
}

void UiCanvas::Release() {
    ReleaseTarget();
    for (auto& entry : formats_) {
        entry.second->Release();
    }
    formats_.clear();
    textFactory_.Reset();
    factory_.Reset();
}

bool UiCanvas::AttachTo(IDXGISurface* surface) {
    ReleaseTarget();
    if (!factory_) {
        return false;
    }
    // 96 DPI: one Direct2D unit is exactly one pixel.
    const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
    if (FAILED(factory_->CreateDxgiSurfaceRenderTarget(surface, &properties, target_.Put())) ||
        FAILED(target_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), brush_.Put()))) {
        ReleaseTarget();
        return false;
    }
    return true;
}

void UiCanvas::ReleaseTarget() {
    brush_.Reset();
    target_.Reset();
}

void UiCanvas::Begin() {
    target_->BeginDraw();
    target_->SetTransform(D2D1::Matrix3x2F::Identity());
}

bool UiCanvas::End() {
    return SUCCEEDED(target_->EndDraw());
}

ID2D1SolidColorBrush* UiCanvas::Brush(COLORREF color) {
    brush_->SetColor(ToColor(color));
    return brush_.Get();
}

void UiCanvas::RotatedText(const std::wstring& text, float centerX, float centerY,
                           float degrees, COLORREF color, const TextStyle& style) {
    TextStyle centered = style;
    centered.horizontal = TextStyle::Align::Center;
    centered.vertical = TextStyle::Align::Center;
    centered.wrap = false;
    target_->SetTransform(D2D1::Matrix3x2F::Rotation(degrees, D2D1::Point2F(centerX, centerY)));
    Text(text, centerX - 400.0f, centerY - 20.0f, centerX + 400.0f, centerY + 20.0f, color,
         centered);
    target_->SetTransform(D2D1::Matrix3x2F::Identity());
}

void UiCanvas::Dim(float left, float top, float right, float bottom, float opacity) {
    brush_->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, opacity));
    target_->FillRectangle(D2D1::RectF(left, top, right, bottom), brush_.Get());
}

void UiCanvas::FillRect(float left, float top, float right, float bottom, COLORREF color) {
    target_->FillRectangle(D2D1::RectF(left, top, right, bottom), Brush(color));
}

// Outlines are drawn through pixel centers, so a one-pixel line stays sharp.
void UiCanvas::StrokeRect(float left, float top, float right, float bottom, COLORREF color,
                          float width) {
    target_->DrawRectangle(D2D1::RectF(left + 0.5f, top + 0.5f, right - 0.5f, bottom - 0.5f),
                           Brush(color), width);
}

void UiCanvas::FillRoundedRect(float left, float top, float right, float bottom, float radius,
                               COLORREF color) {
    target_->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(left, top, right, bottom), radius, radius), Brush(color));
}

void UiCanvas::StrokeRoundedRect(float left, float top, float right, float bottom, float radius,
                                 COLORREF color, float width) {
    target_->DrawRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(left + 0.5f, top + 0.5f, right - 0.5f, bottom - 0.5f),
                          radius, radius),
        Brush(color), width);
}

void UiCanvas::Line(float x1, float y1, float x2, float y2, COLORREF color, float width) {
    target_->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), Brush(color), width);
}

void UiCanvas::StrokeEllipse(float centerX, float centerY, float radiusX, float radiusY,
                             COLORREF color, float width) {
    target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(centerX, centerY), radiusX, radiusY),
                         Brush(color), width);
}

bool UiCanvas::BuildPolygon(const std::vector<std::pair<float, float>>& corners,
                            ComPtr<ID2D1PathGeometry>& geometry) {
    if (corners.size() < 3 || FAILED(factory_->CreatePathGeometry(geometry.Put()))) {
        return false;
    }
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geometry->Open(sink.Put()))) {
        return false;
    }
    sink->BeginFigure(D2D1::Point2F(corners[0].first, corners[0].second),
                      D2D1_FIGURE_BEGIN_FILLED);
    for (std::size_t i = 1; i < corners.size(); ++i) {
        sink->AddLine(D2D1::Point2F(corners[i].first, corners[i].second));
    }
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    return SUCCEEDED(sink->Close());
}

void UiCanvas::FillPolygon(const std::vector<std::pair<float, float>>& corners, COLORREF color) {
    ComPtr<ID2D1PathGeometry> geometry;
    if (BuildPolygon(corners, geometry)) {
        target_->FillGeometry(geometry.Get(), Brush(color));
    }
}

void UiCanvas::StrokePolygon(const std::vector<std::pair<float, float>>& corners, COLORREF color,
                             float width) {
    ComPtr<ID2D1PathGeometry> geometry;
    if (BuildPolygon(corners, geometry)) {
        target_->DrawGeometry(geometry.Get(), Brush(color), width);
    }
}

IDWriteTextFormat* UiCanvas::Format(const TextStyle& style) {
    const std::pair<int, bool> key(static_cast<int>(style.size * 4.0f), style.bold);
    auto found = formats_.find(key);
    if (found == formats_.end()) {
        IDWriteTextFormat* format = nullptr;
        if (FAILED(textFactory_->CreateTextFormat(
                kFontFamily, nullptr,
                style.bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, style.size, L"",
                &format))) {
            return nullptr;
        }
        found = formats_.emplace(key, format).first;
    }
    // Formats are shared: the alignment is set again for each use.
    IDWriteTextFormat* format = found->second;
    format->SetTextAlignment(ToTextAlignment(style.horizontal));
    format->SetParagraphAlignment(ToParagraphAlignment(style.vertical));
    format->SetWordWrapping(style.wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    return format;
}

void UiCanvas::Text(const std::wstring& text, float left, float top, float right, float bottom,
                    COLORREF color, const TextStyle& style) {
    IDWriteTextFormat* format = Format(style);
    if (!format || text.empty()) {
        return;
    }
    target_->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format,
                      D2D1::RectF(left, top, right, bottom), Brush(color));
}

float UiCanvas::TextWidth(const std::wstring& text, const TextStyle& style) {
    TextStyle singleLine = style;
    singleLine.wrap = false;
    IDWriteTextFormat* format = Format(singleLine);
    ComPtr<IDWriteTextLayout> layout;
    if (!format || FAILED(textFactory_->CreateTextLayout(
                       text.c_str(), static_cast<UINT32>(text.size()), format, 10000.0f,
                       100.0f, layout.Put()))) {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS metrics = {};
    layout->GetMetrics(&metrics);
    return metrics.widthIncludingTrailingWhitespace;
}
