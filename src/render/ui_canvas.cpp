#include "render/ui_canvas.h"

#include <dwrite_3.h>

#include <algorithm>

namespace {

// The typeface of the interface is the one of Windows 11 ("Segoe UI
// Variable", cut for small text on a screen). Where it is not installed:
// the typeface of the Idem company, carried in the executable (res/app.rc),
// then the Segoe UI of older Windows.
const wchar_t kSystemFamily[] = L"Segoe UI Variable Text";
const wchar_t kFontFamily[] = L"Idem Text";
const wchar_t kFallbackFamily[] = L"Segoe UI";
const wchar_t kPlainFamily[] = L"Arial";
const int kFontResources[] = {101, 102};  // regular, semi-bold

// The pictogram font of Windows 11, or the one of Windows 10 when it is not
// installed: both hold the same glyphs at the same places.
const wchar_t* IconFontFamily(IDWriteFactory* factory) {
    ComPtr<IDWriteFontCollection> fonts;
    UINT32 index = 0;
    BOOL exists = FALSE;
    if (SUCCEEDED(factory->GetSystemFontCollection(fonts.Put(), FALSE)) &&
        SUCCEEDED(fonts->FindFamilyName(L"Segoe Fluent Icons", &index, &exists)) && exists) {
        return L"Segoe Fluent Icons";
    }
    return L"Segoe MDL2 Assets";
}

bool HasSystemFamily(IDWriteFactory* factory) {
    static int known = -1;  // asked once: the installed fonts do not change under us
    if (known < 0) {
        ComPtr<IDWriteFontCollection> fonts;
        UINT32 index = 0;
        BOOL exists = FALSE;
        known = SUCCEEDED(factory->GetSystemFontCollection(fonts.Put(), FALSE)) &&
                SUCCEEDED(fonts->FindFamilyName(kSystemFamily, &index, &exists)) && exists;
    }
    return known == 1;
}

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
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.Put())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(textFactory_.Put())))) {
        return false;
    }
    LoadEmbeddedFonts();
    return true;
}

void UiCanvas::LoadEmbeddedFonts() {
    // Fonts read from memory need DirectWrite as of Windows 10 (1703).
    ComPtr<IDWriteFactory5> factory;
    ComPtr<IDWriteInMemoryFontFileLoader> loader;
    ComPtr<IDWriteFontSetBuilder1> builder;
    if (FAILED(textFactory_->QueryInterface(__uuidof(IDWriteFactory5),
                                            reinterpret_cast<void**>(factory.Put()))) ||
        FAILED(factory->CreateInMemoryFontFileLoader(loader.Put())) ||
        FAILED(factory->RegisterFontFileLoader(loader.Get())) ||
        FAILED(factory->CreateFontSetBuilder(builder.Put()))) {
        return;
    }
    // Kept to be unregistered when the canvas is released.
    loader->AddRef();
    *fontLoader_.Put() = loader.Get();

    for (const int id : kFontResources) {
        const HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
        const HGLOBAL handle = resource ? LoadResource(nullptr, resource) : nullptr;
        const void* data = handle ? LockResource(handle) : nullptr;
        ComPtr<IDWriteFontFile> file;
        // The bytes belong to the executable: they stay valid as long as it runs.
        if (data && SUCCEEDED(loader->CreateInMemoryFontFileReference(
                        factory.Get(), data, SizeofResource(nullptr, resource), nullptr,
                        file.Put()))) {
            builder->AddFontFile(file.Get());
        }
    }

    ComPtr<IDWriteFontSet> set;
    ComPtr<IDWriteFontCollection1> collection;
    UINT32 index = 0;
    BOOL exists = FALSE;
    if (SUCCEEDED(builder->CreateFontSet(set.Put())) &&
        SUCCEEDED(factory->CreateFontCollectionFromFontSet(set.Get(), collection.Put())) &&
        SUCCEEDED(collection->FindFamilyName(kFontFamily, &index, &exists)) && exists) {
        collection->AddRef();
        *fonts_.Put() = collection.Get();
    }
}

void UiCanvas::Release() {
    DropRecording();
    ReleaseTarget();
    for (auto& entry : formats_) {
        entry.second->Release();
    }
    formats_.clear();
    fonts_.Reset();
    if (fontLoader_ && textFactory_) {
        textFactory_->UnregisterFontFileLoader(fontLoader_.Get());
    }
    fontLoader_.Reset();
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
    if (FAILED(factory_->CreateDxgiSurfaceRenderTarget(surface, &properties, target_.Put()))) {
        ReleaseTarget();
        return false;
    }
    return PrepareTarget(true);
}

bool UiCanvas::AttachToWindow(HWND hwnd) {
    ReleaseTarget();
    if (!factory_) {
        return false;
    }
    RECT client = {};
    GetClientRect(hwnd, &client);
    const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
    ComPtr<ID2D1HwndRenderTarget> window;
    if (FAILED(factory_->CreateHwndRenderTarget(
            properties,
            D2D1::HwndRenderTargetProperties(
                hwnd, D2D1::SizeU(std::max<LONG>(client.right, 1), std::max<LONG>(client.bottom, 1))),
            window.Put()))) {
        return false;
    }
    window->AddRef();
    *target_.Put() = window.Get();
    windowTarget_ = window.Get();
    return PrepareTarget(true);
}

void UiCanvas::ResizeWindowTarget(UINT width, UINT height) {
    if (windowTarget_) {
        windowTarget_->Resize(D2D1::SizeU(std::max<UINT>(width, 1), std::max<UINT>(height, 1)));
    }
}

bool UiCanvas::AttachToBitmap(IWICBitmap* bitmap) {
    ReleaseTarget();
    if (!factory_) {
        return false;
    }
    const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f,
        96.0f);
    if (FAILED(factory_->CreateWicBitmapRenderTarget(bitmap, properties, target_.Put()))) {
        ReleaseTarget();
        return false;
    }
    // Grey smoothing: the colored fringes of ClearType are made for one
    // screen, not for a picture that will be printed or zoomed.
    return PrepareTarget(false);
}

bool UiCanvas::PrepareTarget(bool clearType) {
    if (FAILED(target_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), brush_.Put()))) {
        ReleaseTarget();
        return false;
    }
    // On a screen (ClearType), small text is set on the pixels: its stems
    // and bars fall on whole rows and columns ("natural"), and it is given
    // more contrast than Windows does by default, for light text on dark.
    // In a picture, the outlines are smoothed in both directions ("natural
    // symmetric"), where the default only smooths them horizontally and
    // leaves steps on the curves of large or bold text.
    ComPtr<IDWriteRenderingParams> defaults;
    ComPtr<IDWriteRenderingParams> symmetric;
    if (SUCCEEDED(textFactory_->CreateRenderingParams(defaults.Put())) &&
        SUCCEEDED(textFactory_->CreateCustomRenderingParams(
            defaults->GetGamma(),
            clearType ? std::max(defaults->GetEnhancedContrast(), 1.0f)
                      : defaults->GetEnhancedContrast(),
            defaults->GetClearTypeLevel(), defaults->GetPixelGeometry(),
            clearType ? DWRITE_RENDERING_MODE_NATURAL : DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
            symmetric.Put()))) {
        target_->SetTextRenderingParams(symmetric.Get());
    }
    target_->SetTextAntialiasMode(clearType ? D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE
                                            : D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    return true;
}

void UiCanvas::SetGreyText(bool grey) {
    if (target_ && !recorder_) {
        target_->SetTextAntialiasMode(grey ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE
                                           : D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    }
}

float UiCanvas::Pen(float width) const {
    const float scale = view_.m11 > 0.0f ? view_.m11 : 1.0f;
    return std::max(width, minStroke_ / scale);
}

bool UiCanvas::BeginPicture(float width, float height) {
    if (!target_ || pictureParent_ || recorder_) {
        return false;
    }
    const D2D1_SIZE_F size = {width, height};
    ID2D1BitmapRenderTarget* picture = nullptr;
    if (FAILED(target_->CreateCompatibleRenderTarget(
            &size, nullptr, nullptr, D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, &picture))) {
        return false;
    }
    pictureView_ = view_;
    pictureParent_ = target_.Detach();
    target_.Attach(picture);
    target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target_->BeginDraw();
    target_->Clear(D2D1::ColorF(D2D1::ColorF::White));
    SetView(1.0f, 0.0f, 0.0f);
    return true;
}

int UiCanvas::EndPicture() {
    if (!pictureParent_) {
        return -1;
    }
    ID2D1BitmapRenderTarget* picture = static_cast<ID2D1BitmapRenderTarget*>(target_.Get());
    ID2D1Bitmap* bitmap = nullptr;
    const bool drawn = SUCCEEDED(picture->EndDraw()) && SUCCEEDED(picture->GetBitmap(&bitmap));
    target_.Attach(pictureParent_);  // releases the picture's own target
    pictureParent_ = nullptr;
    view_ = pictureView_;
    transform_ = view_;
    target_->SetTransform(view_);
    if (!drawn || !bitmap) {
        return -1;
    }
    pictures_.push_back(bitmap);
    return static_cast<int>(pictures_.size()) - 1;
}

void UiCanvas::DrawPicture(int picture, float left, float top, float right, float bottom) {
    if (recorder_ || picture < 0 || picture >= static_cast<int>(pictures_.size())) {
        return;
    }
    const D2D1_RECT_F box = D2D1::RectF(left, top, right, bottom);
    target_->DrawBitmap(pictures_[static_cast<std::size_t>(picture)], &box, 1.0f,
                        D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, nullptr);
}

void UiCanvas::ClearPictures() {
    for (ID2D1Bitmap* picture : pictures_) {
        picture->Release();
    }
    pictures_.clear();
}

void UiCanvas::ReleaseTarget() {
    if (pictureParent_) {
        target_.Attach(pictureParent_);
        pictureParent_ = nullptr;
    }
    ClearPictures();
    ++pictureGeneration_;
    brush_.Reset();
    windowTarget_ = nullptr;
    target_.Reset();
}

void UiCanvas::Begin() {
    target_->BeginDraw();
    SetView(1.0f, 0.0f, 0.0f);
}

void UiCanvas::SetView(float scale, float x, float y) {
    view_ = D2D1::Matrix3x2F(scale, 0.0f, 0.0f, scale, x, y);
    transform_ = view_;
    if (recorder_) {
        return;
    }
    target_->SetTransform(view_);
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
    transform_ = D2D1::Matrix3x2F::Rotation(degrees, D2D1::Point2F(centerX, centerY)) *
                 D2D1::Matrix3x2F(view_.m11, view_.m12, view_.m21, view_.m22, view_.dx, view_.dy);
    if (!recorder_) {
        target_->SetTransform(transform_);
    }
    Text(text, centerX - 400.0f, centerY - 20.0f, centerX + 400.0f, centerY + 20.0f, color,
         centered);
    transform_ = view_;
    if (!recorder_) {
        target_->SetTransform(view_);
    }
}

void UiCanvas::Dim(float left, float top, float right, float bottom, float opacity) {
    if (recorder_) {
        return;  // shadows and veils belong to the screen
    }
    brush_->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, opacity));
    target_->FillRectangle(D2D1::RectF(left, top, right, bottom), brush_.Get());
}

void UiCanvas::FillRect(float left, float top, float right, float bottom, COLORREF color) {
    if (recorder_) {
        Record(VectorOp::Kind::Fill, RectPath(left, top, right, bottom), color);
        return;
    }
    target_->FillRectangle(D2D1::RectF(left, top, right, bottom), Brush(color));
}

// Outlines are drawn through pixel centers, so a one-pixel line stays sharp.
void UiCanvas::StrokeRect(float left, float top, float right, float bottom, COLORREF color,
                          float width) {
    if (recorder_) {
        Record(VectorOp::Kind::Stroke,
               RectPath(left + 0.5f, top + 0.5f, right - 0.5f, bottom - 0.5f), color, width);
        return;
    }
    target_->DrawRectangle(D2D1::RectF(left + 0.5f, top + 0.5f, right - 0.5f, bottom - 0.5f),
                           Brush(color), Pen(width));
}

void UiCanvas::FillRoundedRect(float left, float top, float right, float bottom, float radius,
                               COLORREF color) {
    if (recorder_) {
        Record(VectorOp::Kind::Fill, RoundedPath(left, top, right, bottom, radius, radius), color);
        return;
    }
    target_->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(left, top, right, bottom), radius, radius), Brush(color));
}

void UiCanvas::StrokeRoundedRect(float left, float top, float right, float bottom, float radius,
                                 COLORREF color, float width) {
    if (recorder_) {
        Record(VectorOp::Kind::Stroke,
               RoundedPath(left + 0.5f, top + 0.5f, right - 0.5f, bottom - 0.5f, radius, radius),
               color, width);
        return;
    }
    target_->DrawRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(left + 0.5f, top + 0.5f, right - 0.5f, bottom - 0.5f),
                          radius, radius),
        Brush(color), Pen(width));
}

void UiCanvas::Line(float x1, float y1, float x2, float y2, COLORREF color, float width) {
    if (recorder_) {
        VectorPath path;
        path.MoveTo(x1, y1);
        path.LineTo(x2, y2);
        Record(VectorOp::Kind::Stroke, std::move(path), color, width);
        return;
    }
    target_->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), Brush(color), Pen(width));
}

void UiCanvas::StrokeEllipse(float centerX, float centerY, float radiusX, float radiusY,
                             COLORREF color, float width) {
    if (recorder_) {
        // A rectangle with corners as large as itself.
        Record(VectorOp::Kind::Stroke,
               RoundedPath(centerX - radiusX, centerY - radiusY, centerX + radiusX,
                           centerY + radiusY, radiusX, radiusY),
               color, width);
        return;
    }
    target_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(centerX, centerY), radiusX, radiusY),
                         Brush(color), Pen(width));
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
    if (recorder_) {
        if (corners.size() >= 3) {
            Record(VectorOp::Kind::Fill, PolygonPath(corners), color);
        }
        return;
    }
    ComPtr<ID2D1PathGeometry> geometry;
    if (BuildPolygon(corners, geometry)) {
        target_->FillGeometry(geometry.Get(), Brush(color));
    }
}

void UiCanvas::StrokePolygon(const std::vector<std::pair<float, float>>& corners, COLORREF color,
                             float width) {
    if (recorder_) {
        if (corners.size() >= 3) {
            Record(VectorOp::Kind::Stroke, PolygonPath(corners), color, width);
        }
        return;
    }
    ComPtr<ID2D1PathGeometry> geometry;
    if (BuildPolygon(corners, geometry)) {
        target_->DrawGeometry(geometry.Get(), Brush(color), Pen(width));
    }
}

IDWriteTextFormat* UiCanvas::Format(const TextStyle& style) {
    const std::pair<int, int> key(static_cast<int>(style.size * 4.0f),
                                  (style.bold ? 1 : 0) | (style.icons ? 2 : 0) |
                                      (style.plain ? 4 : 0));
    auto found = formats_.find(key);
    if (found == formats_.end()) {
        IDWriteTextFormat* format = nullptr;
        const bool system = HasSystemFamily(textFactory_.Get());
        if (FAILED(textFactory_->CreateTextFormat(
                style.icons ? IconFontFamily(textFactory_.Get())
                            : style.plain ? kPlainFamily
                                          : system ? kSystemFamily
                                                   : (fonts_ ? kFontFamily : kFallbackFamily),
                style.icons || style.plain || system ? nullptr : fonts_.Get(),
                style.bold ? (style.plain ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_SEMI_BOLD)
                           : DWRITE_FONT_WEIGHT_NORMAL,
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
    if (recorder_) {
        RecordText(text, left, top, right, bottom, color, style);
        return;
    }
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

std::vector<float> UiCanvas::TextEdges(const std::wstring& text, const TextStyle& style) {
    std::vector<float> edges(text.size() + 1, 0.0f);
    TextStyle singleLine = style;
    singleLine.wrap = false;
    singleLine.horizontal = TextStyle::Align::Start;
    IDWriteTextFormat* format = Format(singleLine);
    ComPtr<IDWriteTextLayout> layout;
    if (text.empty() || !format ||
        FAILED(textFactory_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                              format, 100000.0f, 100.0f, layout.Put()))) {
        return edges;
    }
    for (std::size_t i = 0; i <= text.size(); ++i) {
        // The last position is the trailing side of the last character.
        const bool trailing = i == text.size();
        FLOAT x = 0.0f, y = 0.0f;
        DWRITE_HIT_TEST_METRICS metrics = {};
        if (SUCCEEDED(layout->HitTestTextPosition(static_cast<UINT32>(trailing ? i - 1 : i),
                                                  trailing, &x, &y, &metrics))) {
            edges[i] = x;
        }
    }
    return edges;
}

void UiCanvas::PushClip(float left, float top, float right, float bottom) {
    if (recorder_) {
        Record(VectorOp::Kind::PushClip, RectPath(left, top, right, bottom), 0);
        return;
    }
    target_->PushAxisAlignedClip(D2D1::RectF(left, top, right, bottom),
                                 D2D1_ANTIALIAS_MODE_ALIASED);
}

void UiCanvas::PopClip() {
    if (recorder_) {
        Record(VectorOp::Kind::PopClip, VectorPath(), 0);
        return;
    }
    target_->PopAxisAlignedClip();
}
