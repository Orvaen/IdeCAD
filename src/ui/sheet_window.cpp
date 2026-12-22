#include "ui/sheet_window.h"

#include <windowsx.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <utility>

#include "ui/theme.h"

namespace {

const wchar_t kWindowClass[] = L"IdeCADSheetWindow";
const int kIconResourceId = 1;  // see res/app.rc
const UINT_PTR kToastTimer = 1;
const UINT kToastMilliseconds = 5000;

// --- Sizes ---
const float kBarHeight = 52.0f;
const float kLeftWidth = 216.0f;    // the thumbnails
const float kRightWidth = 324.0f;   // the properties
const float kSideHead = 44.0f;      // the title of a side
const float kThumbnailWidth = 168.0f;
const float kThumbnailLabel = 30.0f;
const float kThumbnailGap = 10.0f;
const float kThumbnailScale = 2.0f;  // drawn twice as large as shown: smoother
const float kPropertyRow = 26.0f;
const float kExportRow = 40.0f;
const float kOptionRow = 36.0f;
const float kStripHeight = 44.0f;
const float kStripMargin = 22.0f;   // under the floating strip
const float kFitMargin = 36.0f;     // around the sheet when it is shown whole
const float kMinZoom = 0.1f;
const float kMaxZoom = 12.0f;
const float kMinPen = 0.85f;        // thinnest line of a sheet on screen, in pixels
const int kMinWidth = 980;
const int kMinHeight = 600;

// --- Colors: the dark of the application, a shade apart per layer ---
const COLORREF& kDesk = theme::kDesk;      // under the paper
const COLORREF& kSide = theme::kSide;      // the two sides and the bar
const COLORREF& kCard = theme::kCard;      // what stands on them
const COLORREF& kCardLit = theme::kCardLit;
const COLORREF& kEdge = theme::kEdge;      // hairlines between areas
const COLORREF kPaper = RGB(0xFF, 0xFF, 0xFF);
const COLORREF kError = RGB(0xE8, 0x6A, 0x6A);

// Attributes of the window frame that Windows 11 knows.
const DWORD kDwmUseImmersiveDarkMode = 20;
const DWORD kDwmCaptionColor = 35;

// Glyphs of "Segoe Fluent Icons".
const wchar_t kGlyphPages[] = L"\uE8A0";
const wchar_t kGlyphInfo[] = L"\uE946";
const wchar_t kGlyphSave[] = L"\uE74E";
const wchar_t kGlyphOpen[] = L"\uE8A7";
const wchar_t kGlyphCopy[] = L"\uE8C8";
const wchar_t kGlyphFit[] = L"\uE9A6";
const wchar_t kGlyphZoomIn[] = L"\uE710";
const wchar_t kGlyphZoomOut[] = L"\uE738";
const wchar_t kGlyphPrevious[] = L"\uE76B";
const wchar_t kGlyphNext[] = L"\uE76C";
const wchar_t kGlyphPdf[] = L"\uEA90";
const wchar_t kGlyphPicture[] = L"\uEB9F";

// The kinds of file of "Save as", in the order of its list.
const SheetFormat kSaveFormats[] = {SheetFormat::Pdf,  SheetFormat::Png, SheetFormat::Jpeg,
                                    SheetFormat::Bmp,  SheetFormat::Tiff, SheetFormat::Gif};
const wchar_t kSaveFilter[] =
    L"Document PDF (*.pdf)\0*.pdf\0"
    L"Image PNG (*.png)\0*.png\0"
    L"Image JPEG (*.jpg)\0*.jpg;*.jpeg\0"
    L"Image BMP (*.bmp)\0*.bmp\0"
    L"Image TIFF (*.tif)\0*.tif;*.tiff\0"
    L"Image GIF (*.gif)\0*.gif\0";

// The ways out of the right side, from top to bottom.
struct ExportChoice {
    int action;  // a SheetWindow::Action, kept as a number here
    const wchar_t* glyph;
    const wchar_t* name;
    const wchar_t* what;  // what goes out
};

TextStyle Glyph(float size) {
    TextStyle style;
    style.icons = true;
    style.size = size;
    style.horizontal = TextStyle::Align::Center;
    return style;
}

TextStyle Label(float size, bool bold = false,
                TextStyle::Align horizontal = TextStyle::Align::Start) {
    TextStyle style;
    style.size = size;
    style.bold = bold;
    style.horizontal = horizontal;
    return style;
}

}  // namespace

SheetWindow::~SheetWindow() {
    Close();
    canvas_.Release();
}

bool SheetWindow::Show(HWND beside, SheetDocument document, const std::wstring& folder) {
    if (document.pages.empty()) {
        return false;
    }
    document_ = std::move(document);
    page_ = 0;
    folder_ = folder;
    toast_.clear();
    fitted_ = true;
    thumbnailScroll_ = 0.0f;
    thumbnails_.clear();  // of the sheets shown before

    const std::wstring title = document_.title + L" - IdeCAD";
    if (hwnd_) {
        // Already open: the same window takes the new sheets.
        SetWindowTextW(hwnd_, title.c_str());
        Fit();
        if (IsIconic(hwnd_)) {
            ShowWindow(hwnd_, SW_RESTORE);
        }
        SetForegroundWindow(hwnd_);
        Redraw();
        return true;
    }

    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {};
    if (!GetClassInfoExW(instance, kWindowClass, &wc)) {
        wc = {};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = WindowProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kWindowClass;
        wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(kIconResourceId));
        wc.hIconSm = static_cast<HICON>(LoadImageW(
            instance, MAKEINTRESOURCEW(kIconResourceId), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
        if (!RegisterClassExW(&wc)) {
            return false;
        }
    }
    if (!canvasReady_) {
        canvasReady_ = canvas_.Initialize();
        if (!canvasReady_) {
            return false;
        }
    }

    // On the screen the model is on. A sheet of paper needs all the room it
    // can get: the window opens over the whole screen, and when it is put
    // back to a window it takes most of it.
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromWindow(beside, MONITOR_DEFAULTTOPRIMARY), &monitor);
    const RECT work = monitor.rcWork;
    const int width = std::max<int>(kMinWidth, (work.right - work.left) * 9 / 10);
    const int height = std::max<int>(kMinHeight, (work.bottom - work.top) * 9 / 10);
    // No owner: the drawing can stay open beside the model, or under it.
    if (!CreateWindowExW(0, kWindowClass, title.c_str(), WS_OVERLAPPEDWINDOW,
                         (work.left + work.right - width) / 2,
                         (work.top + work.bottom - height) / 2, width, height, nullptr, nullptr,
                         instance, this)) {
        return false;
    }
    ShowWindow(hwnd_, SW_SHOWMAXIMIZED);
    UpdateWindow(hwnd_);
    return true;
}

void SheetWindow::Close() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
    }
}

LRESULT CALLBACK SheetWindow::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const CREATESTRUCTW* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SheetWindow* self = static_cast<SheetWindow*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    SheetWindow* self = reinterpret_cast<SheetWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self ? self->HandleMessage(message, wParam, lParam)
                : DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT SheetWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE: {
            // A title bar of the theme, of the color of the bar under it.
            const BOOL dark = theme::kLight ? FALSE : TRUE;
            DwmSetWindowAttribute(hwnd_, kDwmUseImmersiveDarkMode, &dark, sizeof(dark));
            const COLORREF caption = kSide;
            DwmSetWindowAttribute(hwnd_, kDwmCaptionColor, &caption, sizeof(caption));
            return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd_, kToastTimer);
            canvas_.ReleaseTarget();
            thumbnails_.clear();
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            hwnd_ = nullptr;
            panning_ = false;
            return 0;
        case WM_GETMINMAXINFO: {
            MINMAXINFO* limits = reinterpret_cast<MINMAXINFO*>(lParam);
            limits->ptMinTrackSize = {kMinWidth, kMinHeight};
            return 0;
        }
        case WM_SIZE:
            width_ = LOWORD(lParam);
            height_ = HIWORD(lParam);
            canvas_.ResizeWindowTarget(static_cast<UINT>(width_), static_cast<UINT>(height_));
            if (fitted_) {
                Fit();
            }
            ScrollThumbnails(0.0f);  // back in range
            Redraw();
            return 0;
        case WM_ERASEBKGND:
            return 1;  // everything is painted in WM_PAINT
        case WM_PAINT:
            Paint();
            return 0;
        case WM_TIMER:
            if (wParam == kToastTimer) {
                KillTimer(hwnd_, kToastTimer);
                toast_.clear();
                Redraw();
            }
            return 0;

        case WM_MOUSEMOVE: {
            const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (!trackingLeave_) {
                TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, hwnd_, 0};
                trackingLeave_ = TrackMouseEvent(&track) != FALSE;
            }
            if (panning_) {
                panX_ += static_cast<float>(x - panFrom_.x);
                panY_ += static_cast<float>(y - panFrom_.y);
                panFrom_ = {x, y};
                fitted_ = false;
                Redraw();
                return 0;
            }
            const Target target = HitTest(x, y);
            if (!(target == hovered_)) {
                hovered_ = target;
                Redraw();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            trackingLeave_ = false;
            if (!(hovered_ == Target())) {
                hovered_ = Target();
                Redraw();
            }
            return 0;
        case WM_LBUTTONDOWN:
        case WM_MBUTTONDOWN: {
            const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            SetFocus(hwnd_);
            const Target target = message == WM_LBUTTONDOWN ? HitTest(x, y) : Target();
            if (target.action != Action::None) {
                pressed_ = target;
                SetCapture(hwnd_);
            } else if (CanvasRect().Contains(x, y) && !StripRect().Contains(x, y)) {
                // The sheet is taken by the hand and moved.
                panning_ = true;
                panFrom_ = {x, y};
                SetCapture(hwnd_);
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
            }
            Redraw();
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_MBUTTONUP: {
            const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (GetCapture() == hwnd_) {
                ReleaseCapture();
            }
            if (panning_) {
                panning_ = false;
                return 0;
            }
            const Target pressed = pressed_;
            pressed_ = Target();
            Redraw();
            if (message == WM_LBUTTONUP && pressed.action != Action::None &&
                HitTest(x, y) == pressed) {
                Press(pressed);
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (HitTest(x, y).action != Action::None) {
                // A quick second click on a button is a click like the first.
                return HandleMessage(WM_LBUTTONDOWN, wParam, lParam);
            }
            if (CanvasRect().Contains(x, y)) {
                Fit();
                Redraw();
            }
            return 0;
        }
        case WM_SETCURSOR:
            if (panning_ && LOWORD(lParam) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                return TRUE;
            }
            break;
        case WM_MOUSEWHEEL: {
            POINT cursor = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd_, &cursor);
            const double notches = GET_WHEEL_DELTA_WPARAM(wParam) / static_cast<double>(WHEEL_DELTA);
            if (cursor.x < LeftWidth()) {
                ScrollThumbnails(static_cast<float>(-notches * 90.0));  // through the sheets
            } else if (CanvasRect().Contains(cursor.x, cursor.y)) {
                ZoomAt(static_cast<float>(cursor.x), static_cast<float>(cursor.y),
                       static_cast<float>(std::pow(1.2, notches)));
            }
            return 0;
        }
        case WM_KEYDOWN: {
            const bool control = GetKeyState(VK_CONTROL) < 0;
            const Rect canvas = CanvasRect();
            const float centerX = (canvas.left + canvas.right) / 2.0f;
            const float centerY = (canvas.top + canvas.bottom) / 2.0f;
            if (wParam == VK_ESCAPE) {
                Close();
            } else if (wParam == VK_NEXT || wParam == VK_RIGHT || wParam == VK_DOWN) {
                GoToPage(page_ + 1);
            } else if (wParam == VK_PRIOR || wParam == VK_LEFT || wParam == VK_UP) {
                GoToPage(page_ - 1);
            } else if (wParam == VK_END) {
                GoToPage(static_cast<int>(document_.pages.size()) - 1);
            } else if (control && wParam == 'S') {
                SaveAs();
            } else if (control && wParam == 'C') {
                CopyPicture();
            } else if (wParam == 'F' || (control && wParam == '0')) {
                Fit();
                Redraw();
            } else if (wParam == VK_HOME) {
                GoToPage(0);
            } else if (wParam == VK_ADD || wParam == VK_OEM_PLUS) {
                ZoomAt(centerX, centerY, 1.25f);
            } else if (wParam == VK_SUBTRACT || wParam == VK_OEM_MINUS) {
                ZoomAt(centerX, centerY, 0.8f);
            }
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

// --- Where things are -------------------------------------------------------

float SheetWindow::LeftWidth() const {
    return pagesOpen_ ? kLeftWidth : 0.0f;
}

float SheetWindow::RightWidth() const {
    return infoOpen_ ? kRightWidth : 0.0f;
}

SheetWindow::Rect SheetWindow::CanvasRect() const {
    return {LeftWidth(), kBarHeight, static_cast<float>(width_) - RightWidth(),
            static_cast<float>(height_)};
}

// The floating strip: the sheets when there are several, then the zoom.
SheetWindow::Rect SheetWindow::StripRect() const {
    const Rect canvas = CanvasRect();
    const float width = (ManyPages() ? 32.0f + 64.0f + 32.0f + 17.0f : 0.0f) + 32.0f + 56.0f +
                        32.0f + 17.0f + 36.0f + 16.0f;
    const float left = std::round((canvas.left + canvas.right - width) / 2.0f);
    const float bottom = canvas.bottom - kStripMargin;
    return {left, bottom - kStripHeight, left + width, bottom};
}

SheetWindow::Rect SheetWindow::ThumbnailRect(int page) const {
    float top = kBarHeight + kSideHead - thumbnailScroll_;
    const float left = (kLeftWidth - kThumbnailWidth) / 2.0f;
    for (int i = 0; i <= page && i < static_cast<int>(document_.pages.size()); ++i) {
        const SheetPage& sheet = document_.pages[static_cast<std::size_t>(i)];
        const float height = std::round(kThumbnailWidth * sheet.height / std::max(sheet.width, 1.0f));
        if (i == page) {
            return {left, top, left + kThumbnailWidth, top + height};
        }
        top += height + kThumbnailLabel + kThumbnailGap;
    }
    return {};
}

float SheetWindow::ThumbnailsHeight() const {
    float height = 0.0f;
    for (const SheetPage& sheet : document_.pages) {
        height += std::round(kThumbnailWidth * sheet.height / std::max(sheet.width, 1.0f)) +
                  kThumbnailLabel + kThumbnailGap;
    }
    return height + 8.0f;
}

// Where the options of the views start, under the properties.
float SheetWindow::OptionsTop() const {
    const float rows = static_cast<float>(document_.properties.size() + 3);  // + sheet, paper, zoom
    return kBarHeight + kSideHead + rows * kPropertyRow + 18.0f + kSideHead;
}

// Where the list of the ways out starts, under the options when there are some.
float SheetWindow::ExportTop() const {
    if (document_.options.empty()) {
        return OptionsTop();
    }
    return OptionsTop() + static_cast<float>(document_.options.size()) * kOptionRow + 14.0f +
           kSideHead;
}

namespace {
const ExportChoice* ExportChoices(int& count);
}

std::vector<SheetWindow::Hot> SheetWindow::Hots() const {
    std::vector<Hot> hots;
    const float width = static_cast<float>(width_);
    // The bar: the two sides can be folded, and the main way out.
    hots.push_back({{12.0f, 10.0f, 44.0f, 42.0f}, {Action::TogglePages, 0}});
    hots.push_back({{width - 44.0f, 10.0f, width - 12.0f, 42.0f}, {Action::ToggleInfo, 0}});
    hots.push_back({{width - 206.0f, 10.0f, width - 56.0f, 42.0f}, {Action::Save, 0}});

    // The strip.
    const Rect strip = StripRect();
    float x = strip.left + 8.0f;
    const float top = strip.top + 6.0f, bottom = strip.bottom - 6.0f;
    if (ManyPages()) {
        hots.push_back({{x, top, x + 32.0f, bottom}, {Action::PreviousPage, 0}});
        x += 32.0f + 64.0f;
        hots.push_back({{x, top, x + 32.0f, bottom}, {Action::NextPage, 0}});
        x += 32.0f + 17.0f;
    }
    hots.push_back({{x, top, x + 32.0f, bottom}, {Action::ZoomOut, 0}});
    x += 32.0f + 56.0f;
    hots.push_back({{x, top, x + 32.0f, bottom}, {Action::ZoomIn, 0}});
    x += 32.0f + 17.0f;
    hots.push_back({{x, top, x + 36.0f, bottom}, {Action::Fit, 0}});

    if (pagesOpen_) {
        for (int page = 0; page < static_cast<int>(document_.pages.size()); ++page) {
            Rect box = ThumbnailRect(page);
            box.left -= 8.0f;
            box.right += 8.0f;
            box.top -= 6.0f;
            box.bottom += kThumbnailLabel - 2.0f;
            // Only what shows under the title of the side.
            box.top = std::max(box.top, kBarHeight + kSideHead - 4.0f);
            if (box.bottom > box.top) {
                hots.push_back({box, {Action::Thumbnail, page}});
            }
        }
    }
    if (infoOpen_) {
        int count = 0;
        const ExportChoice* choices = ExportChoices(count);
        const float left = width - kRightWidth + 12.0f;
        for (int i = 0; i < static_cast<int>(document_.options.size()); ++i) {
            const float rowTop = OptionsTop() + static_cast<float>(i) * kOptionRow;
            hots.push_back({{left, rowTop, width - 12.0f, rowTop + kOptionRow - 4.0f},
                            {Action::Option, i}});
        }
        for (int i = 0; i < count; ++i) {
            const float rowTop = ExportTop() + static_cast<float>(i) * kExportRow;
            hots.push_back({{left, rowTop, width - 12.0f, rowTop + kExportRow - 4.0f},
                            {static_cast<Action>(choices[i].action), 0}});
        }
    }
    return hots;
}

SheetWindow::Target SheetWindow::HitTest(int x, int y) const {
    // The strip floats over the sheet, the bar over the sides.
    for (const Hot& hot : Hots()) {
        if (hot.box.Contains(x, y)) {
            if (hot.target.action == Action::Thumbnail && (y < kBarHeight || x >= LeftWidth())) {
                continue;
            }
            return hot.target;
        }
    }
    return {};
}

namespace {
const ExportChoice* ExportChoices(int& count) {
    // The numbers are those of SheetWindow::Action (ExportPdf is its 10th
    // name, and the five that follow it), which this file alone can spell.
    static const ExportChoice choices[] = {
        {10, kGlyphPdf, L"Enregistrer en PDF", L"toutes les feuilles"},
        {11, kGlyphPicture, L"Enregistrer en image PNG", L"cette feuille"},
        {12, kGlyphPicture, L"Enregistrer en image JPEG", L"cette feuille"},
        {13, kGlyphCopy, L"Copier dans le presse-papiers", L"cette feuille"},
        {14, kGlyphOpen, L"Ouvrir le PDF avec...", L"toutes les feuilles"},
        {15, kGlyphOpen, L"Ouvrir l'image avec...", L"cette feuille"},
    };
    count = 6;
    return choices;
}
}  // namespace

// --- The view -----------------------------------------------------------------

void SheetWindow::Fit() {
    const Rect canvas = CanvasRect();
    // The strip keeps a band of its own under the sheet.
    const float bandBottom = kStripHeight + kStripMargin + 14.0f;
    const float areaWidth = std::max(canvas.Width() - 2 * kFitMargin, 50.0f);
    const float areaHeight = std::max(canvas.Height() - kFitMargin - bandBottom, 50.0f);
    const SheetPage& page = Page();
    zoom_ = std::min(areaWidth / page.width, areaHeight / page.height);
    panX_ = std::round(canvas.left + (canvas.Width() - page.width * zoom_) / 2.0f);
    panY_ = std::round(canvas.top + kFitMargin + (areaHeight - page.height * zoom_) / 2.0f);
    fitted_ = true;
}

void SheetWindow::ZoomAt(float x, float y, float factor) {
    const float zoom = std::clamp(zoom_ * factor, kMinZoom, kMaxZoom);
    panX_ = x - (x - panX_) * zoom / zoom_;
    panY_ = y - (y - panY_) * zoom / zoom_;
    zoom_ = zoom;
    fitted_ = false;
    Redraw();
}

void SheetWindow::GoToPage(int page) {
    page = std::clamp(page, 0, static_cast<int>(document_.pages.size()) - 1);
    if (page == page_) {
        return;
    }
    page_ = page;
    Fit();
    // Its thumbnail comes in sight.
    const Rect box = ThumbnailRect(page);
    const float top = kBarHeight + kSideHead;
    if (box.top < top) {
        ScrollThumbnails(box.top - top - 8.0f);
    } else if (box.bottom + kThumbnailLabel > static_cast<float>(height_)) {
        ScrollThumbnails(box.bottom + kThumbnailLabel + 8.0f - static_cast<float>(height_));
    }
    Redraw();
}

void SheetWindow::ScrollThumbnails(float by) {
    const float room = static_cast<float>(height_) - kBarHeight - kSideHead;
    const float most = std::max(0.0f, ThumbnailsHeight() - room);
    thumbnailScroll_ = std::clamp(thumbnailScroll_ + by, 0.0f, most);
    Redraw();
}

// --- Drawing --------------------------------------------------------------------

// The thumbnails are drawn once and kept as pictures: a sheet holds
// thousands of lines, too many to draw them all again at each move.
void SheetWindow::MakeThumbnails() {
    if (thumbnails_.size() == document_.pages.size() &&
        thumbnailGeneration_ == canvas_.PictureGeneration()) {
        return;
    }
    canvas_.ClearPictures();
    thumbnails_.clear();
    for (const SheetPage& page : document_.pages) {
        const float scale = kThumbnailWidth * kThumbnailScale / std::max(page.width, 1.0f);
        int picture = -1;
        if (page.draw && canvas_.BeginPicture(page.width * scale, page.height * scale)) {
            canvas_.SetMinStroke(0.7f);
            canvas_.SetView(scale, 0.0f, 0.0f);
            page.draw(canvas_);
            canvas_.SetMinStroke(0.0f);
            picture = canvas_.EndPicture();
        }
        thumbnails_.push_back(picture);
    }
    thumbnailGeneration_ = canvas_.PictureGeneration();
}

void SheetWindow::PaintSheet() {
    const Rect canvas = CanvasRect();
    canvas_.FillRect(canvas.left, canvas.top, canvas.right, canvas.bottom, kDesk);
    canvas_.PushClip(canvas.left, canvas.top, canvas.right, canvas.bottom);
    const SheetPage& page = Page();
    const float right = panX_ + page.width * zoom_;
    const float bottom = panY_ + page.height * zoom_;
    // A soft shadow: wider and lighter, layer after layer.
    for (int layer = 4; layer >= 1; --layer) {
        const float spread = static_cast<float>(layer) * 3.0f;
        // (Much lighter on a light desk, where black soon looks dirty.)
        canvas_.Dim(panX_ - spread, panY_ - spread + 4.0f, right + spread, bottom + spread + 4.0f,
                    theme::kLight ? 0.025f : 0.10f);
    }
    canvas_.FillRect(panX_, panY_, right, bottom, kPaper);
    canvas_.SetView(zoom_, panX_, panY_);
    canvas_.SetMinStroke(kMinPen);
    canvas_.SetGreyText(true);
    if (page.draw) {
        page.draw(canvas_);
    }
    canvas_.SetGreyText(false);
    canvas_.SetMinStroke(0.0f);
    canvas_.SetView(1.0f, 0.0f, 0.0f);
    canvas_.PopClip();
}

void SheetWindow::PaintPages() {
    if (!pagesOpen_) {
        return;
    }
    const float height = static_cast<float>(height_);
    canvas_.FillRect(0.0f, kBarHeight, kLeftWidth, height, kSide);
    canvas_.PushClip(0.0f, kBarHeight + kSideHead - 4.0f, kLeftWidth, height);
    for (int page = 0; page < static_cast<int>(document_.pages.size()); ++page) {
        const Rect box = ThumbnailRect(page);
        if (box.bottom + kThumbnailLabel < kBarHeight || box.top > height) {
            continue;
        }
        const bool current = page == page_;
        const Target target = {Action::Thumbnail, page};
        if (current || Lit(target)) {
            canvas_.FillRoundedRect(box.left - 8.0f, box.top - 6.0f, box.right + 8.0f,
                                    box.bottom + kThumbnailLabel - 2.0f, 8.0f,
                                    current ? kCardLit : kCard);
        }
        canvas_.FillRect(box.left, box.top, box.right, box.bottom, kPaper);
        if (page < static_cast<int>(thumbnails_.size())) {
            canvas_.DrawPicture(thumbnails_[static_cast<std::size_t>(page)], box.left, box.top,
                                box.right, box.bottom);
        }
        if (current) {
            canvas_.StrokeRect(box.left - 1.0f, box.top - 1.0f, box.right + 1.0f,
                               box.bottom + 1.0f, theme::kAccent, 2.0f);
        }
        // Its number, then what it shows.
        const std::wstring number = std::to_wstring(page + 1);
        canvas_.Text(number, box.left, box.bottom + 2.0f, box.left + 20.0f,
                     box.bottom + kThumbnailLabel - 6.0f,
                     current ? theme::kAccent : theme::kTextDim, Label(11.0f, true));
        canvas_.PushClip(box.left + 20.0f, box.bottom, box.right, box.bottom + kThumbnailLabel);
        canvas_.Text(document_.pages[static_cast<std::size_t>(page)].name, box.left + 20.0f,
                     box.bottom + 2.0f, box.right + 400.0f, box.bottom + kThumbnailLabel - 6.0f,
                     current ? theme::kText : theme::kTextDim, Label(11.5f));
        canvas_.PopClip();
    }
    canvas_.PopClip();
    canvas_.Text(L"FEUILLES", 24.0f, kBarHeight, kLeftWidth, kBarHeight + kSideHead - 4.0f,
                 theme::kTextDim, Label(10.5f, true));
    canvas_.Text(std::to_wstring(document_.pages.size()), 0.0f, kBarHeight, kLeftWidth - 24.0f,
                 kBarHeight + kSideHead - 4.0f, theme::kTextDim,
                 Label(10.5f, false, TextStyle::Align::End));
    canvas_.Line(kLeftWidth - 0.5f, kBarHeight, kLeftWidth - 0.5f, height, kEdge);
}

void SheetWindow::PaintInfo() {
    if (!infoOpen_) {
        return;
    }
    const float width = static_cast<float>(width_), height = static_cast<float>(height_);
    const float left = width - kRightWidth;
    canvas_.FillRect(left, kBarHeight, width, height, kSide);
    canvas_.Line(left + 0.5f, kBarHeight, left + 0.5f, height, kEdge);

    // --- What the document is ---
    float y = kBarHeight;
    canvas_.Text(L"DOCUMENT", left + 24.0f, y, width, y + kSideHead - 4.0f, theme::kTextDim,
                 Label(10.5f, true));
    y += kSideHead;
    const auto row = [&](const std::wstring& name, const std::wstring& value) {
        canvas_.Text(name, left + 24.0f, y, left + 116.0f, y + kPropertyRow, theme::kTextDim,
                     Label(12.0f));
        canvas_.PushClip(left + 116.0f, y, width - 16.0f, y + kPropertyRow);
        canvas_.Text(value, left + 116.0f, y, width + 400.0f, y + kPropertyRow, theme::kText,
                     Label(12.0f));
        canvas_.PopClip();
        y += kPropertyRow;
    };
    for (const auto& [name, value] : document_.properties) {
        row(name, value);
    }
    const SheetPage& page = Page();
    row(L"Feuille",
        std::to_wstring(page_ + 1) + L" / " + std::to_wstring(document_.pages.size()) +
            (page.name.empty() ? L"" : L"  \u00B7  " + page.name));
    wchar_t paper[64];
    std::swprintf(paper, 64, L"%.0f \u00D7 %.0f mm", page.paperWidthMm,
                  page.paperWidthMm * page.height / std::max(page.width, 1.0f));
    row(L"Papier", paper);
    row(L"Zoom", std::to_wstring(std::lround(zoom_ * 100.0f)) + L" %");

    // --- The views that can be turned: a click takes the next choice ---
    if (!document_.options.empty()) {
        y = OptionsTop() - kSideHead;
        canvas_.Line(left + 24.0f, y + 0.5f, width - 24.0f, y + 0.5f, kEdge);
        canvas_.Text(L"VUES", left + 24.0f, y, width, y + kSideHead - 2.0f, theme::kTextDim,
                     Label(10.5f, true));
        for (int i = 0; i < static_cast<int>(document_.options.size()); ++i) {
            const SheetOption& option = document_.options[static_cast<std::size_t>(i)];
            const float top = OptionsTop() + static_cast<float>(i) * kOptionRow;
            const Rect box = {left + 12.0f, top, width - 12.0f, top + kOptionRow - 4.0f};
            const Target target = {Action::Option, i};
            canvas_.FillRoundedRect(box.left, box.top, box.right, box.bottom, 8.0f,
                                    Lit(target) ? kCardLit : kCard);
            canvas_.Text(option.name, box.left + 12.0f, box.top, box.right, box.bottom,
                         theme::kTextDim, Label(12.0f));
            const std::size_t chosen = static_cast<std::size_t>(option.chosen);
            canvas_.Text(chosen < option.choices.size() ? option.choices[chosen] : L"",
                         box.left, box.top, box.right - 30.0f, box.bottom, theme::kText,
                         Label(12.5f, true, TextStyle::Align::End));
            canvas_.Text(kGlyphNext, box.right - 28.0f, box.top, box.right - 6.0f, box.bottom,
                         Lit(target) ? theme::kAccent : theme::kTextDim, Glyph(11.0f));
        }
    }

    // --- The ways out ---
    y = ExportTop() - kSideHead;
    canvas_.Line(left + 24.0f, y + 0.5f, width - 24.0f, y + 0.5f, kEdge);
    canvas_.Text(L"EXPORT", left + 24.0f, y, width, y + kSideHead - 2.0f, theme::kTextDim,
                 Label(10.5f, true));
    int count = 0;
    const ExportChoice* choices = ExportChoices(count);
    for (int i = 0; i < count; ++i) {
        const float top = ExportTop() + static_cast<float>(i) * kExportRow;
        const Rect box = {left + 12.0f, top, width - 12.0f, top + kExportRow - 4.0f};
        const Target target = {static_cast<Action>(choices[i].action), 0};
        canvas_.FillRoundedRect(box.left, box.top, box.right, box.bottom, 8.0f,
                                Lit(target) ? kCardLit : kCard);
        canvas_.Text(choices[i].glyph, box.left + 6.0f, box.top, box.left + 38.0f, box.bottom,
                     Lit(target) ? theme::kAccent : theme::kText, Glyph(15.0f));
        canvas_.Text(choices[i].name, box.left + 42.0f, box.top, box.right, box.bottom,
                     theme::kText, Label(12.5f));
        canvas_.Text(choices[i].what, box.left, box.top, box.right - 12.0f, box.bottom,
                     theme::kTextDim, Label(11.0f, false, TextStyle::Align::End));
    }

    // --- How to move around, at the bottom when there is room ---
    const wchar_t* hints[][2] = {{L"Molette", L"zoom"},
                                 {L"Glisser", L"d\u00E9placer la feuille"},
                                 {L"Double-clic, F", L"feuille enti\u00E8re"},
                                 {L"Pg pr\u00E9c. / Pg suiv.", L"autres feuilles"},
                                 {L"Ctrl+S", L"enregistrer sous"}};
    const float hintsTop = height - 5 * 22.0f - 16.0f;
    if (hintsTop > ExportTop() + static_cast<float>(count) * kExportRow + 16.0f) {
        for (int i = 0; i < 5; ++i) {
            const float top = hintsTop + static_cast<float>(i) * 22.0f;
            canvas_.Text(hints[i][0], left + 24.0f, top, left + 130.0f, top + 22.0f,
                         theme::kTextDim, Label(11.0f, true));
            canvas_.Text(hints[i][1], left + 130.0f, top, width, top + 22.0f, theme::kTextDim,
                         Label(11.0f));
        }
    }
}

void SheetWindow::PaintBar() {
    const float width = static_cast<float>(width_);
    canvas_.FillRect(0.0f, 0.0f, width, kBarHeight, kSide);
    canvas_.Line(0.0f, kBarHeight - 0.5f, width, kBarHeight - 0.5f, kEdge);

    // The two buttons that fold the sides, lit while their side is open.
    const auto toggle = [&](Action action, const wchar_t* glyph, float left, bool open) {
        const Target target = {action, 0};
        if (open || Lit(target)) {
            canvas_.FillRoundedRect(left, 10.0f, left + 32.0f, 42.0f, 7.0f,
                                    Lit(target) ? kCardLit : kCard);
        }
        canvas_.Text(glyph, left, 10.0f, left + 32.0f, 42.0f,
                     open ? theme::kAccent : theme::kTextDim, Glyph(14.0f));
    };
    toggle(Action::TogglePages, kGlyphPages, 12.0f, pagesOpen_);
    toggle(Action::ToggleInfo, kGlyphInfo, width - 44.0f, infoOpen_);

    const Rect save = {width - 206.0f, 10.0f, width - 56.0f, 42.0f};
    canvas_.FillRoundedRect(save.left, save.top, save.right, save.bottom, 8.0f,
                            Lit({Action::Save, 0}) ? theme::kAccentHover : theme::kAccentStrong);
    canvas_.Text(kGlyphSave, save.left + 8.0f, save.top, save.left + 38.0f, save.bottom,
                 theme::kOnAccent, Glyph(14.0f));
    canvas_.Text(L"Enregistrer sous...", save.left + 40.0f, save.top, save.right, save.bottom,
                 theme::kOnAccent, Label(13.0f, true));

    // The name of the drawing, then what it belongs to.
    canvas_.PushClip(56.0f, 0.0f, save.left - 16.0f, kBarHeight);
    const float titleWidth = canvas_.TextWidth(document_.title, Label(15.0f, true));
    canvas_.Text(document_.title, 60.0f, 0.0f, 3000.0f, kBarHeight, theme::kText,
                 Label(15.0f, true));
    canvas_.Text(document_.details, 60.0f + titleWidth + 16.0f, 1.0f, 3000.0f, kBarHeight,
                 theme::kTextDim, Label(12.5f));
    canvas_.PopClip();
}

void SheetWindow::PaintStrip() {
    const Rect strip = StripRect();
    const float radius = kStripHeight / 2.0f;
    if (!theme::kLight) {
        canvas_.Dim(strip.left + 2.0f, strip.top + 6.0f, strip.right - 2.0f, strip.bottom + 5.0f,
                    0.28f);
    }
    canvas_.FillRoundedRect(strip.left, strip.top, strip.right, strip.bottom, radius, kCard);
    canvas_.StrokeRoundedRect(strip.left, strip.top, strip.right, strip.bottom, radius, kEdge);

    const std::vector<Hot> hots = Hots();
    const auto box = [&](Action action) {
        for (const Hot& hot : hots) {
            if (hot.target.action == action) {
                return hot.box;
            }
        }
        return Rect();
    };
    const auto button = [&](Action action, const wchar_t* glyph, bool enabled = true) {
        const Rect r = box(action);
        if (enabled && Lit({action, 0})) {
            canvas_.FillRoundedRect(r.left, r.top, r.right, r.bottom, 16.0f, kCardLit);
        }
        canvas_.Text(glyph, r.left, r.top, r.right, r.bottom,
                     enabled ? theme::kText : kEdge, Glyph(12.0f));
    };
    const auto divider = [&](float x) {
        canvas_.Line(x + 0.5f, strip.top + 12.0f, x + 0.5f, strip.bottom - 12.0f, kEdge);
    };
    if (ManyPages()) {
        const int last = static_cast<int>(document_.pages.size()) - 1;
        button(Action::PreviousPage, kGlyphPrevious, page_ > 0);
        button(Action::NextPage, kGlyphNext, page_ < last);
        canvas_.Text(std::to_wstring(page_ + 1) + L" / " + std::to_wstring(last + 1),
                     box(Action::PreviousPage).right, strip.top, box(Action::NextPage).left,
                     strip.bottom, theme::kText, Label(12.5f, true, TextStyle::Align::Center));
        divider(box(Action::NextPage).right + 8.0f);
    }
    button(Action::ZoomOut, kGlyphZoomOut);
    button(Action::ZoomIn, kGlyphZoomIn);
    canvas_.Text(std::to_wstring(std::lround(zoom_ * 100.0f)) + L"%", box(Action::ZoomOut).right,
                 strip.top, box(Action::ZoomIn).left, strip.bottom, theme::kText,
                 Label(12.5f, false, TextStyle::Align::Center));
    divider(box(Action::ZoomIn).right + 8.0f);
    button(Action::Fit, kGlyphFit);
}

// What just happened, in a pill over the top of the sheet.
void SheetWindow::PaintToast() {
    if (toast_.empty()) {
        return;
    }
    const Rect canvas = CanvasRect();
    const float textWidth =
        std::min(canvas_.TextWidth(toast_, Label(12.5f)), canvas.Width() - 80.0f);
    const float width = textWidth + 36.0f;
    const float left = std::round((canvas.left + canvas.right - width) / 2.0f);
    const float top = canvas.top + 14.0f;
    if (!theme::kLight) {
        canvas_.Dim(left + 2.0f, top + 5.0f, left + width - 2.0f, top + 39.0f, 0.28f);
    }
    canvas_.FillRoundedRect(left, top, left + width, top + 34.0f, 17.0f, kCard);
    canvas_.StrokeRoundedRect(left, top, left + width, top + 34.0f, 17.0f,
                              toastIsError_ ? kError : kEdge);
    canvas_.PushClip(left + 16.0f, top, left + width - 16.0f, top + 34.0f);
    canvas_.Text(toast_, left + 18.0f, top, left + 4000.0f, top + 34.0f,
                 toastIsError_ ? kError : theme::kText, Label(12.5f));
    canvas_.PopClip();
}

// Over everything while a file is written: its name, and how far it is.
void SheetWindow::PaintBusy() {
    if (!busy_) {
        return;
    }
    RECT client;
    GetClientRect(hwnd_, &client);
    const float width = static_cast<float>(client.right), height = static_cast<float>(client.bottom);
    canvas_.Dim(0.0f, 0.0f, width, height, 0.40f);
    const float left = std::floor(width / 2.0f) - 210.0f, top = std::floor(height / 2.0f) - 46.0f;
    canvas_.FillRoundedRect(left, top, left + 420.0f, top + 92.0f, 10.0f, kCard);
    canvas_.StrokeRoundedRect(left + 0.5f, top + 0.5f, left + 419.5f, top + 91.5f, 10.0f, kEdge);
    canvas_.PushClip(left + 24.0f, top, left + 396.0f, top + 92.0f);
    canvas_.Text(busyText_, left + 24.0f, top + 14.0f, left + 4000.0f, top + 46.0f, theme::kText,
                 Label(13.0f));
    canvas_.PopClip();
    canvas_.FillRoundedRect(left + 24.0f, top + 56.0f, left + 396.0f, top + 66.0f, 5.0f, kCardLit);
    const float done = std::clamp(busyDone_, 0.0f, 1.0f);
    if (done > 0.02f) {
        canvas_.FillRoundedRect(left + 24.0f, top + 56.0f, left + 24.0f + 372.0f * done,
                                top + 66.0f, 5.0f, theme::kAccent);
    }
}

void SheetWindow::Progress(float done) {
    busyDone_ = done;
    Redraw();
    UpdateWindow(hwnd_);
}

void SheetWindow::Paint() {
    PAINTSTRUCT paint;
    BeginPaint(hwnd_, &paint);
    EndPaint(hwnd_, &paint);  // Direct2D draws by itself: the area is only marked as done
    if (!canvasReady_ || (!canvas_.HasTarget() && !canvas_.AttachToWindow(hwnd_))) {
        return;
    }
    MakeThumbnails();
    canvas_.Begin();
    PaintSheet();
    PaintStrip();
    PaintToast();
    PaintPages();
    PaintInfo();
    PaintBar();
    PaintBusy();
    if (!canvas_.End()) {
        // The screen was lost (driver, remote session): it is made again.
        canvas_.ReleaseTarget();
        Redraw();
    }
}

// --- What the buttons do ------------------------------------------------------------

void SheetWindow::Tell(const std::wstring& message, bool error) {
    toast_ = message;
    toastIsError_ = error;
    SetTimer(hwnd_, kToastTimer, kToastMilliseconds, nullptr);
    Redraw();
}

bool SheetWindow::Write(const std::wstring& path, SheetFormat format) const {
    return format == SheetFormat::Pdf ? ExportPdf(document_.pages, path)
                                      : ExportSheet(Page(), path, format);
}

std::wstring SheetWindow::FileName() const {
    std::wstring name = document_.fileName.empty() ? document_.title : document_.fileName;
    for (wchar_t& c : name) {
        if (c < 32 || std::wcschr(L"\\/:*?\"<>|", c)) {
            c = L'-';  // what a file name cannot hold
        }
    }
    return name;
}

void SheetWindow::Press(Target target) {
    const Rect canvas = CanvasRect();
    const float centerX = (canvas.left + canvas.right) / 2.0f;
    const float centerY = (canvas.top + canvas.bottom) / 2.0f;
    switch (target.action) {
        case Action::TogglePages:
        case Action::ToggleInfo: {
            (target.action == Action::TogglePages ? pagesOpen_ : infoOpen_) ^= true;
            // The sheet keeps its place in the room that changed.
            if (fitted_) {
                Fit();
            }
            Redraw();
            break;
        }
        case Action::Save:       SaveAs(); break;
        case Action::ExportPdf:  SaveAs(1); break;
        case Action::ExportPng:  SaveAs(2); break;
        case Action::ExportJpeg: SaveAs(3); break;
        case Action::Copy:       CopyPicture(); break;
        case Action::OpenPdf:    OpenWith(SheetFormat::Pdf); break;
        case Action::OpenPng:    OpenWith(SheetFormat::Png); break;
        case Action::Thumbnail:  GoToPage(target.index); break;
        case Action::Option:     NextChoice(target.index); break;
        case Action::NextPage:   GoToPage(page_ + 1); break;
        case Action::PreviousPage: GoToPage(page_ - 1); break;
        case Action::Fit:
            Fit();
            Redraw();
            break;
        case Action::ZoomIn:  ZoomAt(centerX, centerY, 1.25f); break;
        case Action::ZoomOut: ZoomAt(centerX, centerY, 0.8f); break;
        default: break;
    }
}

void SheetWindow::NextChoice(int option) {
    if (!document_.rebuild || option < 0 ||
        option >= static_cast<int>(document_.options.size())) {
        return;
    }
    std::vector<int> chosen;
    for (const SheetOption& each : document_.options) {
        chosen.push_back(each.chosen);
    }
    const SheetOption& turned = document_.options[static_cast<std::size_t>(option)];
    int& choice = chosen[static_cast<std::size_t>(option)];
    choice = (choice + 1) % std::max<int>(1, static_cast<int>(turned.choices.size()));

    // The function is of the document it replaces: kept apart meanwhile.
    const auto rebuild = document_.rebuild;
    const HCURSOR before = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    SheetDocument next = rebuild(chosen);
    SetCursor(before);
    if (next.pages.empty()) {
        Tell(L"Les feuilles n'ont pas pu \u00EAtre redessin\u00E9es.", true);
        return;
    }
    if (!next.rebuild) {
        next.rebuild = rebuild;
    }
    document_ = std::move(next);
    page_ = std::min(page_, static_cast<int>(document_.pages.size()) - 1);
    thumbnails_.clear();
    if (fitted_) {
        Fit();
    }
    Redraw();
}

void SheetWindow::SaveAs(int kind) {
    wchar_t file[MAX_PATH] = {};
    wcsncpy_s(file, FileName().c_str(), _TRUNCATE);
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = hwnd_;
    dialog.lpstrFilter = kSaveFilter;
    dialog.nFilterIndex = static_cast<DWORD>(std::clamp(kind, 1, 6));
    dialog.lpstrFile = file;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrInitialDir = folder_.empty() ? nullptr : folder_.c_str();
    dialog.lpstrTitle = L"Enregistrer le plan sous";
    // The dialog puts the extension of the chosen kind.
    dialog.lpstrDefExt = SheetExtension(kSaveFormats[dialog.nFilterIndex - 1]);
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetSaveFileNameW(&dialog)) {
        return;  // given up
    }
    // The extension typed decides; without one that is known, the kind
    // chosen in the list does.
    std::wstring path = file;
    SheetFormat format = SheetFormat::Pdf;
    if (!SheetFormatOf(path, format)) {
        const DWORD index = std::clamp<DWORD>(dialog.nFilterIndex, 1, 6);
        format = kSaveFormats[index - 1];
        path += std::wstring(L".") + SheetExtension(format);
    }
    const HCURSOR before = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    const std::size_t nameAt = path.find_last_of(L"\\/");
    busy_ = true;
    busyText_ = L"Enregistrement de " +
                (nameAt == std::wstring::npos ? path : path.substr(nameAt + 1)) + L"\u2026";
    Progress(0.04f);
    const bool saved =
        format == SheetFormat::Pdf
            ? ExportPdf(document_.pages, path, [this](float done) { Progress(done); })
            : Write(path, format);
    Progress(1.0f);
    busy_ = false;
    SetCursor(before);
    if (saved) {
        const std::size_t slash = path.find_last_of(L"\\/");
        if (slash != std::wstring::npos) {
            folder_ = path.substr(0, slash);  // the next one goes beside it
        }
        Tell(L"Enregistr\u00E9  " + path);
    } else {
        Tell(L"Le fichier n'a pas pu \u00EAtre \u00E9crit : " + path, true);
    }
}

void SheetWindow::OpenWith(SheetFormat format) {
    // The other application is given a file of its own, in the temporary
    // folder of the user: nothing of the project is handed over.
    wchar_t temp[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, temp) == 0) {
        Tell(L"Aucun dossier temporaire o\u00F9 \u00E9crire le fichier.", true);
        return;
    }
    const std::wstring folder = std::wstring(temp) + L"IdeCAD";
    CreateDirectoryW(folder.c_str(), nullptr);  // fails when it exists: fine
    const std::wstring path = folder + L"\\" + FileName() + L"." + SheetExtension(format);
    const HCURSOR before = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    const bool written = Write(path, format);
    SetCursor(before);
    if (!written) {
        Tell(L"Le fichier n'a pas pu \u00EAtre \u00E9crit : " + path, true);
        return;
    }
    // The "Open with" of Windows: the applications that read this kind of file.
    OPENASINFO choice = {};
    choice.pcszFile = path.c_str();
    choice.oaifInFlags = OAIF_EXEC | OAIF_HIDE_REGISTRATION;
    const HRESULT result = SHOpenWithDialog(hwnd_, &choice);
    if (SUCCEEDED(result)) {
        Tell(L"Ouvert  " + path);
    } else if (result != HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
        Tell(L"Aucune application n'a pu \u00EAtre lanc\u00E9e pour ce fichier.", true);
    }
}

void SheetWindow::CopyPicture() {
    const HCURSOR before = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    const bool copied = CopySheet(Page(), hwnd_);
    SetCursor(before);
    Tell(copied ? L"Copi\u00E9 : collez l'image l\u00E0 o\u00F9 vous en avez besoin."
                : L"L'image n'a pas pu \u00EAtre plac\u00E9e dans le presse-papiers.",
         !copied);
}
