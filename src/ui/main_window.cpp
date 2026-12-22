#include "ui/theme.h"
#include "ui/main_window.h"

#include <commdlg.h>

#include "commands/cursor_math.h"
#include "core/text.h"

#include <windowsx.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <cwchar>
#include <cwctype>
#include <memory>
#include <thread>
#include <utility>

#include "account/browser_sign_in.h"
#include "geometry/bounds.h"
#include "geometry/mesh.h"
#include "geometry/picking.h"
#include "geometry/snapping.h"
#include "geometry/tessellator.h"
#include "io/model_file.h"
#include "io/recent_projects.h"
#include "model/demo_scene.h"
#include "commands/point_input.h"
#include "model/steel.h"
#include "model/bill_of_material.h"
#include "model/pipe_catalog.h"
#include "model/pipe_route.h"
#include "ui/iso_sheet.h"
#include "ui/steel_sheet.h"

namespace {

const wchar_t kWindowClass[] = L"IdeCADMainWindow";
const int kIconResourceId = 1;  // see res/app.rc

// The top edge of the window stays a resize border over the buttons, but
// only on this many pixels so the buttons remain easy to click.
const int kResizeEdgeOverButtons = 2;

// Color of the pipe lines drawn by the user.

// The cursor snaps to a nozzle when it is closer than this, in pixels.
const double kNozzleSnapPixels = 14.0;

// Undocumented messages that make Windows draw its themed title bar.
const UINT kNcUahDrawCaption = 0x00AE;
const UINT kNcUahDrawFrame = 0x00AF;

// Posted by the thread that asked the Idem server: lParam is its AuthResult.
const UINT kAuthDone = WM_APP + 1;
// Rings when the token of the session has run out.
const UINT_PTR kSessionTimer = 1;
// Rings at each half-period of the blinking of the text caret.
const UINT_PTR kCaretTimer = 2;
// Shows the whole scan once the view has been still for a moment.
const UINT_PTR kRefineTimer = 3;
const UINT kRefineMilliseconds = 180;

const double kRadiansPerDegree = 3.14159265358979323846 / 180.0;

// Angle above the horizon of AutoCAD's isometric views: atan(1 / sqrt(2)).
const double kIsometricPitch = 35.2643896828;

// Position and size of a window centered on the primary monitor, never
// larger than its work area.
RECT CenteredOnPrimaryMonitor(int width, int height) {
    RECT workArea = {0, 0, width, height};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    width = std::min(width, static_cast<int>(workArea.right - workArea.left));
    height = std::min(height, static_cast<int>(workArea.bottom - workArea.top));
    const int x = workArea.left + (workArea.right - workArea.left - width) / 2;
    const int y = workArea.top + (workArea.bottom - workArea.top - height) / 2;
    return {x, y, x + width, y + height};
}

}  // namespace

MainWindow::MainWindow(AppConfig& config)
    : config_(config), frame_(config), scene_(BuildDemoScene()), controller_(camera_) {
    const PipeSize& size = PipeSizes()[DefaultPipeSize()];
    pipeCommand_.SetSpec(ToSpec(size));
    pipeSize_ = size.name;
    // The demo scene already holds lines: numbering goes on after them.
    ResetModelState();
}

bool MainWindow::Create(HINSTANCE instance, int showCommand) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;  // double-clicks are reported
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

    const RECT bounds = CenteredOnPrimaryMonitor(config_.width, config_.height);
    // "this" travels with the creation request; WindowProc stores it.
    if (!CreateWindowExW(0, kWindowClass, config_.title.c_str(), WindowFrame::kStyle,
                         bounds.left, bounds.top,
                         bounds.right - bounds.left, bounds.bottom - bounds.top,
                         nullptr, nullptr, instance, this)) {
        return false;
    }

    ShowWindow(hwnd_, showCommand);
    UpdateWindow(hwnd_);
    return true;
}

// Windows calls this plain function; it finds the MainWindow object attached
// to the window and forwards the message to it.
LRESULT CALLBACK MainWindow::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        auto* self = static_cast<MainWindow*>(
            reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    return self->HandleMessage(message, wParam, lParam);
}

LRESULT MainWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        // --- Lifetime ---
        case WM_CREATE:
            return OnCreate() ? 0 : -1;  // -1 aborts the creation
        case WM_CLOSE:
            if (ConfirmDiscard()) {
                DestroyWindow(hwnd_);
            }
            return 0;
        case WM_DESTROY:
            isoWindow_.Close();
            assemblyWindow_.Close();
            PostQuitMessage(0);
            return 0;

        // --- Account ---
        case kAuthDone: {
            const std::unique_ptr<AuthResult> result(reinterpret_cast<AuthResult*>(lParam));
            OnAuthDone(static_cast<unsigned>(wParam), *result);
            return 0;
        }
        case WM_TIMER:
            if (wParam == kSessionTimer) {
                EndSession(L"Votre session a expir\u00E9. Reconnectez-vous.");
                return 0;
            }
            if (wParam == kRefineTimer) {
                KillTimer(hwnd_, kRefineTimer);
                renderer_.Refine();
                Redraw();
                return 0;
            }
            if (wParam == kCaretTimer) {
                if (loginDialog_.IsOpen()) {
                    // no field there
                } else if (projectDialog_.IsOpen()) {
                    OnProjectResult(projectDialog_.OnBlink());
                } else if (projectManager_.IsOpen() && !profileDialog_.IsOpen()) {
                    OnManagerResult(projectManager_.OnBlink());
                }
                return 0;
            }
            break;

        // --- Frame ---
        case WM_ACTIVATE:
            frame_.SetFocused(LOWORD(wParam) != WA_INACTIVE);
            if (LOWORD(wParam) == WA_INACTIVE) {
                const bool list = ribbon_.CloseList();
                if (account_.CloseMenu() || list) {
                    Redraw();
                }
            }
            return 0;
        case WM_NCCALCSIZE:
            return frame_.OnNcCalcSize(wParam, lParam);
        case WM_NCHITTEST:
            return OnNcHitTest(lParam);

        // --- Window buttons. They belong to the frame ("non-client" area),
        //     so Windows reports the mouse there with separate messages. ---
        case WM_NCACTIVATE:
            // -1 keeps Windows from repainting its own title bar over ours.
            return DefWindowProcW(hwnd_, message, wParam, -1);
        case kNcUahDrawCaption:
        case kNcUahDrawFrame:
            return 0;  // same: no themed title bar drawn behind our back
        case WM_NCMOUSEMOVE:
            OnCaptionHover(CaptionButtons::FromHitCode(wParam));
            if (CaptionButtons::FromHitCode(wParam) != CaptionButton::None) {
                return 0;  // Windows would draw its old buttons when hovering
            }
            break;
        case WM_NCMOUSELEAVE:
            OnCaptionHover(CaptionButton::None);
            return 0;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (OnCaptionPress(wParam)) {
                return 0;
            }
            break;
        case WM_NCLBUTTONUP:
            if (OnCaptionRelease(wParam)) {
                return 0;
            }
            break;

        // --- Drawing ---
        case WM_SIZE:
            OnSize(wParam, LOWORD(lParam), HIWORD(lParam));
            return 0;
        case WM_ERASEBKGND:
            return 1;  // the renderer clears the whole window in WM_PAINT
        case WM_PAINT:
            OnPaint();
            return 0;

        // --- Ribbon, selection and commands ---
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            OnLeftDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_LBUTTONUP:
            OnLeftUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_RBUTTONDOWN:
            // As in AutoCAD, the right button means Enter; dragged, it turns
            // the view. Which one it is shows when it moves or is released.
            if (!ModalOpen() && InView(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)) &&
                !controller_.Dragging()) {
                rightDown_ = true;
                rightFrom_ = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                SetCapture(hwnd_);
            }
            return 0;
        case WM_RBUTTONUP: {
            const bool pressed = rightDown_;
            const bool turned = pressed && controller_.Dragging();
            rightDown_ = false;
            if (pressed) {
                ReleaseCapture();  // sends WM_CAPTURECHANGED
            }
            if (turned) {
                TrackCommandCursor(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            } else if (pressed) {
                OnEnter();
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (OnKeyDown(wParam)) {
                return 0;
            }
            break;
        case WM_KEYUP:
            if (wParam == VK_SHIFT) {
                TrackCommandCursor(lastCursor_.x, lastCursor_.y);  // back to horizontal
            }
            break;
        case WM_CHAR:
            OnChar(static_cast<wchar_t>(wParam));
            return 0;
        case WM_SETCURSOR:
            // The text cursor over a field that is typed in.
            if (LOWORD(lParam) == HTCLIENT && !loginDialog_.IsOpen() && !profileDialog_.IsOpen() &&
                (projectDialog_.IsOpen() || projectManager_.IsOpen())) {
                POINT cursor = {};
                GetCursorPos(&cursor);
                ScreenToClient(hwnd_, &cursor);
                if (projectDialog_.IsOpen() ? projectDialog_.OverText(cursor.x, cursor.y)
                                            : projectManager_.OverText(cursor.x, cursor.y)) {
                    SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                    return TRUE;
                }
            }
            // A cross while drawing, over the 3D view only.
            if (CommandActive() && !ModalOpen() && LOWORD(lParam) == HTCLIENT &&
                InView(lastCursor_.x, lastCursor_.y)) {
                SetCursor(LoadCursorW(nullptr, IDC_CROSS));
                return TRUE;
            }
            break;

        // --- Camera: middle button pans, Shift + middle orbits, wheel zooms,
        //     double-click on the middle button shows everything ---
        case WM_MBUTTONDOWN:
            if (!ModalOpen() && InView(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam))) {
                OnMiddleButtonDown(wParam, lParam);
            }
            return 0;
        case WM_MBUTTONDBLCLK:
            if (!ModalOpen() && InView(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam))) {
                ZoomExtents();
            }
            return 0;
        case WM_MOUSEMOVE:
            OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MOUSELEAVE:
            trackingLeave_ = false;
            if (bool account = account_.OnMouseLeave(); ribbon_.OnMouseLeave() || account) {
                Redraw();
            }
            return 0;
        case WM_MBUTTONUP:
            if (controller_.Dragging()) {
                ReleaseCapture();  // sends WM_CAPTURECHANGED
                // The view moved under the cursor: put the point being placed back under it.
                TrackCommandCursor(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            }
            return 0;
        case WM_CAPTURECHANGED:
            controller_.EndDrag();
            rightDown_ = false;
            if (boxing_) {
                Redraw();  // the rectangle goes
            }
            boxDown_ = boxing_ = false;
            grabDown_ = grabbing_ = false;
            return 0;
        case WM_MOUSEWHEEL:
            OnMouseWheel(wParam, lParam);
            return 0;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

bool MainWindow::OnCreate() {
    frame_.Attach(hwnd_);
    ApplySettings();
    // Camera gestures are anchored on the object under the cursor.
    controller_.SetSurfaceFinder([this](const Ray& ray) -> std::optional<double> {
        if (const std::optional<PickHit> hit = PickScene(scene_, meshes_, ray)) {
            return hit->distance;
        }
        return std::nullopt;
    });
    if (!renderer_.Initialize(hwnd_)) {
        return false;
    }
    // At the pace chosen in Windows; some turn the blinking off (INFINITE).
    const UINT blink = GetCaretBlinkTime();
    if (blink != 0 && blink != INFINITE) {
        SetTimer(hwnd_, kCaretTimer, blink, nullptr);
    }
    // No project is opened by itself: the Project Manager asks which one.
    ShowProjectManager();
    BeginSession();
    return true;
}

void MainWindow::OnSize(WPARAM kind, int width, int height) {
    frame_.Refresh();  // maximized <-> restored
    if (kind == SIZE_MINIMIZED || width <= 0 || height <= 0) {
        return;
    }
    renderer_.Resize(static_cast<UINT>(width), static_cast<UINT>(height));
    // The 3D view takes all that is under the ribbon.
    const int viewHeight = std::max(1, height - Ribbon::kHeight);
    controller_.SetViewport({0, Ribbon::kHeight, width, viewHeight});
    buttons_.SetWindowWidth(width);
    account_.SetWindowWidth(width);
    settings_.SetWindowSize(width, height);
    projectDialog_.SetWindowSize(width, height);
    projectManager_.SetWindowSize(width, height);
    loginDialog_.SetWindowSize(width, height);
    profileDialog_.SetWindowSize(width, height);
    if (fitPending_) {
        fitPending_ = false;
        ZoomExtents();
    }
    Redraw();
    // Paint now, not "when there is time": while the window is being resized
    // with the mouse, an area left unpainted shows Windows' own title bar.
    UpdateWindow(hwnd_);
}

void MainWindow::OnPaint() {
    PAINTSTRUCT ps;
    BeginPaint(hwnd_, &ps);
    RECT client = {};
    GetClientRect(hwnd_, &client);
    const float width = static_cast<float>(client.right);
    const float height = static_cast<float>(client.bottom);

    const std::optional<SceneObject> preview =
        steelCommand_.Active()       ? steelCommand_.Preview(config_.selection)
        : equipmentCommand_.Active() ? equipmentCommand_.Preview(config_.selection)
                                     : pipeCommand_.Preview(config_.selection);
    renderer_.Render(
        {camera_, scene_, meshes_, selection_, preview ? &*preview : nullptr,
         CommandRevision(), controller_.GetViewport()},
        config_, [&](UiCanvas& canvas) {
            if (boxing_) {
                // Blue and plain for a window, green for a crossing, as in AutoCAD.
                const bool window = boxTo_.x >= boxFrom_.x;
                const float left = static_cast<float>(std::min(boxFrom_.x, boxTo_.x));
                const float top = static_cast<float>(std::min(boxFrom_.y, boxTo_.y));
                const float right = static_cast<float>(std::max(boxFrom_.x, boxTo_.x));
                const float bottom = static_cast<float>(std::max(boxFrom_.y, boxTo_.y));
                canvas.Dim(left, top, right, bottom, 0.25f);
                canvas.StrokeRect(left, top, right, bottom,
                                  window ? RGB(0x4A, 0x97, 0xF0) : RGB(0x4F, 0xC0, 0x80), 1.0f);
            }
            ribbon_.Draw(canvas, client.right, Title());
            buttons_.Draw(canvas, frame_.Focused(), frame_.Maximized());
            commandLine_.Draw(canvas, 0.0f, height - CommandLine::kHeight, width, Prompt());
            projectManager_.Draw(canvas);
            settings_.Draw(canvas);
            projectDialog_.Draw(canvas);
            profileDialog_.Draw(canvas);
            loginDialog_.Draw(canvas);
            // Last: its menu opens over the ribbon, and "Sign in" stays in
            // reach over the Sign in window.
            account_.Draw(canvas);
            if (loading_) {
                // Over everything: what is being loaded, and how far it is.
                canvas.Dim(0.0f, 0.0f, width, height, 0.45f);
                const float left = std::floor(width / 2.0f) - 210.0f;
                const float top = std::floor(height / 2.0f) - 46.0f;
                canvas.FillRoundedRect(left, top, left + 420.0f, top + 92.0f, 10.0f, theme::kPanel);
                canvas.StrokeRoundedRect(left + 0.5f, top + 0.5f, left + 419.5f, top + 91.5f, 10.0f,
                                         theme::kSeparator);
                canvas.Text(loadingText_, left + 24.0f, top + 14.0f, left + 396.0f, top + 46.0f,
                            theme::kText);
                canvas.FillRoundedRect(left + 24.0f, top + 56.0f, left + 396.0f, top + 66.0f, 5.0f,
                                       theme::kHover);
                const float done = std::clamp(loadingDone_, 0.0f, 1.0f);
                if (done > 0.02f) {
                    canvas.FillRoundedRect(left + 24.0f, top + 56.0f, left + 24.0f + 372.0f * done,
                                           top + 66.0f, 5.0f, theme::kAccent);
                }
            }
        });
    if (renderer_.TakeCoarse()) {
        // The scan was drawn thinner: all of it once the view stays still.
        SetTimer(hwnd_, kRefineTimer, kRefineMilliseconds, nullptr);
    }
    EndPaint(hwnd_, &ps);
}

LRESULT MainWindow::OnNcHitTest(LPARAM lParam) {
    POINT cursor = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};  // screen coordinates
    ScreenToClient(hwnd_, &cursor);

    const CaptionButton button = buttons_.HitTest(cursor.x, cursor.y);
    if (button != CaptionButton::None) {
        const bool onResizeEdge =
            !frame_.Maximized() && (cursor.y < kResizeEdgeOverButtons ||
                                    cursor.x >= buttons_.WindowWidth() - kResizeEdgeOverButtons);
        if (!onResizeEdge) {
            return CaptionButtons::ToHitCode(button);
        }
    }
    const LRESULT hit = frame_.OnNcHitTest(lParam);
    // The account button sits in the title bar but is clicked, not dragged.
    if (hit == HTCAPTION && account_.OnButton(cursor.x, cursor.y)) {
        return HTCLIENT;
    }
    return hit;
}

void MainWindow::OnCaptionHover(CaptionButton button) {
    bool changed = buttons_.SetHovered(button);
    if (button == CaptionButton::None) {
        // Leaving a button cancels a click in progress.
        changed = buttons_.SetPressed(CaptionButton::None) || changed;
    } else {
        // Ask to be told when the cursor leaves the frame (WM_NCMOUSELEAVE).
        TRACKMOUSEEVENT track = {};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE | TME_NONCLIENT;
        track.hwndTrack = hwnd_;
        TrackMouseEvent(&track);
    }
    if (changed) {
        Redraw();
    }
}

// Returns true when the click was on a window button and has been handled.
bool MainWindow::OnCaptionPress(WPARAM hitCode) {
    const CaptionButton button = CaptionButtons::FromHitCode(hitCode);
    if (button == CaptionButton::None) {
        return false;
    }
    if (buttons_.SetPressed(button)) {
        Redraw();
    }
    return true;
}

bool MainWindow::OnCaptionRelease(WPARAM hitCode) {
    const CaptionButton button = CaptionButtons::FromHitCode(hitCode);
    if (button == CaptionButton::None) {
        return false;
    }
    // The action runs only if the press started on this same button.
    const bool clicked = buttons_.Pressed() == button;
    if (buttons_.SetPressed(CaptionButton::None)) {
        Redraw();
    }
    if (clicked) {
        // System commands, so Windows plays its usual animations.
        WPARAM command = SC_CLOSE;
        if (button == CaptionButton::Minimize) {
            command = SC_MINIMIZE;
        } else if (button == CaptionButton::Maximize) {
            command = frame_.Maximized() ? SC_RESTORE : SC_MAXIMIZE;
        }
        PostMessageW(hwnd_, WM_SYSCOMMAND, command, 0);
    }
    return true;
}

void MainWindow::OnMouseMove(int x, int y) {
    OnCaptionHover(CaptionButton::None);  // the cursor is back inside the window
    if (!trackingLeave_) {
        // Ask to be told when the cursor leaves the window (WM_MOUSELEAVE).
        TRACKMOUSEEVENT track = {};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE;
        track.hwndTrack = hwnd_;
        trackingLeave_ = TrackMouseEvent(&track) != FALSE;
    }
    if (AccountReachable() && account_.OnMouseMove(x, y)) {
        Redraw();
    }
    if (loginDialog_.IsOpen()) {
        OnLoginResult(loginDialog_.OnMouseMove(x, y));
        return;
    }
    if (profileDialog_.IsOpen()) {
        OnProfileResult(profileDialog_.OnMouseMove(x, y));
        return;
    }
    if (projectDialog_.IsOpen()) {
        OnProjectResult(projectDialog_.OnMouseMove(x, y));
        return;
    }
    if (projectManager_.IsOpen()) {
        OnManagerResult(projectManager_.OnMouseMove(x, y));
        return;
    }
    if (settings_.IsOpen()) {
        OnSettingsResult(settings_.OnMouseMove(x, y));
        return;
    }
    if (grabDown_ && (grabbing_ || std::abs(x - boxFrom_.x) > 4 || std::abs(y - boxFrom_.y) > 4)) {
        grabbing_ = true;
        MoveSelectionTo(x, y);
        return;
    }
    if (movingParts_ && moveFrom_ && InView(x, y) && !controller_.Dragging()) {
        MoveSelectionTo(x, y);
    }
    if (boxDown_ && (boxing_ || std::abs(x - boxFrom_.x) > 4 || std::abs(y - boxFrom_.y) > 4)) {
        boxing_ = true;
        boxTo_ = {x, y};
        Redraw();
        return;
    }
    if (rightDown_ && !controller_.Dragging() &&
        (std::abs(x - rightFrom_.x) > 4 || std::abs(y - rightFrom_.y) > 4)) {
        // The right button has moved: it is turning the view, around what
        // was under the cursor when it was pressed.
        controller_.BeginDrag(rightFrom_.x, rightFrom_.y, true);
    }
    if (controller_.Dragging()) {
        // Moving the camera: nothing else reacts to the mouse meanwhile.
        lastCursor_ = {x, y};
        if (controller_.MoveTo(x, y)) {
            Redraw();
        }
        return;
    }
    if (ribbon_.OnMouseMove(x, y)) {
        Redraw();
    }
    TrackCommandCursor(x, y);
}

void MainWindow::OnLeftDown(int x, int y) {
    if (AccountReachable() && (account_.Covers(x, y) || account_.MenuOpen())) {
        // (With its menu open, a click elsewhere only closes the menu.)
        account_.OnMouseDown(x, y);
        Redraw();
        return;
    }
    if (loginDialog_.IsOpen()) {
        OnLoginResult(loginDialog_.OnMouseDown(x, y));
        return;
    }
    if (profileDialog_.IsOpen()) {
        OnProfileResult(profileDialog_.OnMouseDown(x, y));
        return;
    }
    if (projectDialog_.IsOpen()) {
        SetCapture(hwnd_);  // a selection goes on when the mouse leaves the window
        OnProjectResult(projectDialog_.OnMouseDown(x, y));
        return;
    }
    if (projectManager_.IsOpen()) {
        SetCapture(hwnd_);  // a selection in the search goes on outside the window
        OnManagerResult(projectManager_.OnMouseDown(x, y));
        return;
    }
    if (settings_.IsOpen()) {
        OnSettingsResult(settings_.OnMouseDown(x, y));
        return;
    }
    if (controller_.Dragging()) {
        return;
    }
    if (ribbon_.Covers(x, y) || ribbon_.HasOpenList()) {
        // (With a list open, a click in the view only closes the list.)
        if (ribbon_.OnMouseDown(x, y)) {
            SetCapture(hwnd_);  // to see the button released, even outside the window
            Redraw();
        }
        return;
    }
    if (!InView(x, y)) {
        return;
    }
    if (CommandActive()) {
        commandLine_.Clear();  // the click answers the command: typed text is dropped
    }
    if (valving_) {
        const Ray ray = controller_.PixelRay(x, y);
        const std::optional<PickHit> hit = PickScene(scene_, meshes_, ray);
        if (!hit || !scene_.Objects()[hit->object].pipe) {
            commandLine_.SetMessage(L"Cliquez sur un tuyau.");
        } else {
            const Vec3 at = ray.origin + ray.direction * hit->distance;
            SceneObject line = scene_.Objects()[hit->object];
            const std::vector<Vec3>& points = line.pipe->points;
            // The run that was clicked: the nearest one. The valve keeps
            // clear of its two ends, where the elbows are.
            double nearest = 1e300;
            std::optional<Vec3> center;
            Vec3 direction;
            const double clear = ValveHalfLength(line.pipe->spec) + line.pipe->spec.elbowRadius;
            for (std::size_t i = 0; i + 1 < points.size(); ++i) {
                const double length = Length(points[i + 1] - points[i]);
                if (length < 2.0 * clear) {
                    continue;
                }
                const Vec3 axis = Normalize(points[i + 1] - points[i]);
                const double along = std::clamp(Dot(at - points[i], axis), clear, length - clear);
                const Vec3 point = points[i] + axis * std::round(along);
                if (Length(at - point) < nearest) {
                    nearest = Length(at - point);
                    center = point;
                    direction = axis;
                }
            }
            if (!center) {
                commandLine_.SetMessage(L"Ce tuyau est trop court pour une vanne.");
            } else {
                AppendValve(line, *center, direction);
                scene_.Replace(hit->object, std::move(line));
            }
        }
        Redraw();
        return;
    }
    if (linking_) {
        const Ray ray = controller_.PixelRay(x, y);
        const std::optional<PickHit> hit = PickScene(scene_, meshes_, ray);
        std::optional<SteelData> member;
        Vec3 at;
        if (hit) {
            at = ray.origin + ray.direction * hit->distance;
            const auto& objects = scene_.Objects();
            const SceneObject& object = objects[hit->object];
            if (object.steel && object.steel->kind == SteelData::Kind::Profile) {
                member = *object.steel;
            } else if (object.steel) {
                // A plate: the member it is on, the nearest one.
                double nearest = 1e300;
                for (const SceneObject& other : objects) {
                    if (!other.steel || other.steel->kind != SteelData::Kind::Profile) {
                        continue;
                    }
                    const Vec3 axis = Normalize(other.steel->end - other.steel->start);
                    const double along =
                        std::clamp(Dot(at - other.steel->start, axis), 0.0,
                                   Length(other.steel->end - other.steel->start));
                    const double away = Length(at - (other.steel->start + axis * along));
                    if (away < nearest) {
                        nearest = away;
                        member = *other.steel;
                    }
                }
            }
        }
        if (!member) {
            commandLine_.SetMessage(L"Cliquez sur un poteau ou une poutre.");
        } else if (!linkFirst_) {
            linkFirst_ = member;
            linkAt_ = at;
        } else {
            // On the line of each member; between uprights the beam is level,
            // at the height clicked on the first, its top no higher than theirs.
            const auto onLine = [](const SteelData& steel, Vec3 close, std::optional<double> level) {
                const Vec3 axis = Normalize(steel.end - steel.start);
                double along = Dot(close - steel.start, axis);
                if (level && std::abs(axis.z) > 0.5) {
                    along = (*level - steel.start.z) / axis.z;
                }
                return steel.start +
                       axis * std::clamp(along, 0.0, Length(steel.end - steel.start));
            };
            double level = std::round(onLine(*linkFirst_, linkAt_, std::nullopt).z);
            const double half = steelCommand_.Profile().h / 2.0;
            for (const SteelData* steel : {&*linkFirst_, &*member}) {
                if (std::abs(Normalize(steel->end - steel->start).z) > 0.5) {
                    level = std::min(level, std::max(steel->start.z, steel->end.z) - half);
                }
            }
            std::optional<SceneObject> made =
                steelCommand_.Link(onLine(*linkFirst_, linkAt_, level), *linkFirst_,
                                   onLine(*member, at, level), *member);
            if (made) {
                made->steel->material = steelMaterial_;
                wchar_t text[160];
                std::swprintf(text, 160, L"Poutre %ls pos\u00E9e entre les deux : longueur %.0f mm.",
                              made->steel->profile.c_str(),
                              Length(made->steel->end - made->steel->start));
                commandLine_.SetMessage(text);
                scene_.Add(std::move(*made));
            } else {
                commandLine_.SetMessage(L"Ces deux pi\u00E8ces sont trop proches pour une poutre.");
            }
            linkFirst_.reset();
        }
        Redraw();
        return;
    }
    if (movingScan_ || movingParts_) {
        std::optional<Vec3> point = PointUnder(x, y);
        if (movingParts_ && moveFrom_) {
            point = *moveFrom_;  // where it is dropped comes from the cursor, below
        }
        if (!point && (moveFrom_ || movingParts_)) {
            point = OnLevel(controller_.PixelRay(x, y), 0.0);  // on the floor
        }
        if (!point) {
            commandLine_.SetMessage(movingParts_
                                        ? L"Rien sous le curseur : cliquez sur une pi\u00E8ce ou le scan."
                                        : L"Rien sous le curseur : cliquez sur le scan.");
        } else if (!moveFrom_) {
            moveFrom_ = point;
            moveApplied_ = Vec3{};
        } else if (movingParts_) {
            MoveSelectionTo(x, y);  // already following the cursor: dropped here
            EndMove(true);
        } else {
            const Vec3 by = *point - *moveFrom_;
            scan_.offset = scan_.offset + by;
            renderer_.SetPointCloudOffset(scan_.offset);
            SaveScanLink();
            wchar_t text[160];
            std::swprintf(text, 160, L"Scan d\u00E9plac\u00E9 de dX = %.1f  dY = %.1f  dZ = %.1f mm.",
                          by.x, by.y, by.z);
            commandLine_.SetMessage(text);
            movingScan_ = false;
            moveFrom_.reset();
        }
        Redraw();
        return;
    }
    if (measuring_) {
        const std::optional<Vec3> point = PointUnder(x, y);
        if (!point) {
            commandLine_.SetMessage(L"Rien sous le curseur : cliquez sur le scan ou une pi\u00E8ce.");
        } else if (!measureFrom_) {
            measureFrom_ = point;
        } else {
            const Vec3 d = *point - *measureFrom_;
            wchar_t text[200];
            std::swprintf(text, 200,
                          L"Distance = %.1f mm   dX = %.1f   dY = %.1f   dZ = %.1f   "
                          L"(horizontale = %.1f)",
                          Length(d), d.x, d.y, d.z, std::sqrt(d.x * d.x + d.y * d.y));
            commandLine_.SetMessage(text);
            measuring_ = false;
            measureFrom_.reset();
        }
        Redraw();
        return;
    }
    if (pickingIsoLine_) {
        const std::optional<std::size_t> picked =
            PickObject(scene_, meshes_, controller_.PixelRay(x, y));
        if (picked && scene_.Objects()[*picked].pipe) {
            Select(picked);
            ShowIso();
        } else {
            commandLine_.SetMessage(
                L"Ce n'est pas une ligne de tuyauterie. S\u00E9lectionnez une ligne :");
            Redraw();
        }
        return;
    }
    if (steelCommand_.Active()) {
        if (steelCommand_.PicksMember()) {
            // A plate or stiffeners: on the member that is clicked.
            const Ray ray = controller_.PixelRay(x, y);
            if (const std::optional<PickHit> hit = PickScene(scene_, meshes_, ray)) {
                std::wstring message;
                std::vector<SceneObject> made = steelCommand_.OnMember(
                    scene_, hit->object, ray.origin + ray.direction * hit->distance, message);
                for (SceneObject& object : made) {
                    if (object.steel) {
                        object.steel->material = steelMaterial_;
                    }
                    scene_.Add(std::move(object));
                }
                commandLine_.SetMessage(message);
            }
        } else {
            TrackCommandCursor(x, y);
            if (std::optional<SceneObject> member = steelCommand_.Click()) {
                if (member->steel) {
                    member->steel->material = steelMaterial_;
                }
                scene_.Add(std::move(*member));
            }
        }
        Redraw();
        return;
    }
    if (equipmentCommand_.Active()) {
        TrackCommandCursor(x, y);
        PlaceEquipment();
        return;
    }
    if (pipeCommand_.Active()) {
        // While drawing, a click places the next point of the line.
        TrackCommandCursor(x, y);
        pipeCommand_.AddPoint();
        Redraw();
        return;
    }
    // On an object already selected: dragging moves the selection.
    {
        const Ray ray = controller_.PixelRay(x, y);
        const std::optional<PickHit> hit = PickScene(scene_, meshes_, ray);
        if (hit && std::find(selection_.begin(), selection_.end(), hit->object) != selection_.end()) {
            grabDown_ = true;
            grabbing_ = false;
            boxFrom_ = {x, y};
            moveFrom_ = ray.origin + ray.direction * hit->distance;
            moveApplied_ = Vec3{};
            SetCapture(hwnd_);
            return;
        }
    }
    // Nothing is being drawn: the click selects. What it selects is known
    // when the button comes up: one object, or all those of a rectangle.
    boxDown_ = true;
    boxing_ = false;
    boxFrom_ = {x, y};
    SetCapture(hwnd_);
}

void MainWindow::OnLeftUp(int x, int y) {
    if (account_.Pressed()) {
        OnAccountAction(account_.OnMouseUp(x, y));
        return;
    }
    if (loginDialog_.IsOpen()) {
        OnLoginResult(loginDialog_.OnMouseUp(x, y));
        return;
    }
    if (profileDialog_.IsOpen()) {
        OnProfileResult(profileDialog_.OnMouseUp(x, y));
        return;
    }
    if (projectDialog_.IsOpen()) {
        if (GetCapture() == hwnd_) {
            ReleaseCapture();
        }
        OnProjectResult(projectDialog_.OnMouseUp(x, y));
        return;
    }
    if (projectManager_.IsOpen()) {
        if (GetCapture() == hwnd_) {
            ReleaseCapture();
        }
        OnManagerResult(projectManager_.OnMouseUp(x, y));
        return;
    }
    if (settings_.IsOpen()) {
        OnSettingsResult(settings_.OnMouseUp(x, y));
        return;
    }
    // Read before the capture goes, which forgets them.
    const bool wasDown = boxDown_, wasBoxing = boxing_;
    const bool wasGrabDown = grabDown_, wasGrabbing = grabbing_;
    const POINT from = boxFrom_;
    if (!controller_.Dragging() && GetCapture() == hwnd_) {
        ReleaseCapture();
    }
    boxDown_ = boxing_ = false;
    grabDown_ = grabbing_ = false;
    if (wasGrabbing) {
        EndMove(true);
        return;
    }
    if (wasGrabDown) {
        moveFrom_.reset();
        Select(PickObject(scene_, meshes_, controller_.PixelRay(from.x, from.y)));
        Redraw();
        return;
    }
    if (wasBoxing) {
        SelectBox(from, {x, y});
        return;
    }
    if (wasDown) {
        Select(PickObject(scene_, meshes_, controller_.PixelRay(from.x, from.y)));
        Redraw();
        return;
    }
    const RibbonAction action = ribbon_.OnMouseUp(x, y);
    Redraw();
    if (action.command == L"PIPESIZE") {
        const PipeSize& size = PipeSizes()[static_cast<std::size_t>(action.choice)];
        pipeCommand_.SetSpec(ToSpec(size));
        pipeSize_ = size.name;
        commandLine_.SetMessage(std::wstring(L"Diam\u00E8tre du tuyau : ") + size.name);
    } else if (action.command == L"PIPECOLOR") {
        static const COLORREF colors[] = {RGB(0xA3, 0x94, 0xD6), RGB(0xE6, 0x3F, 0xD0),
                                          RGB(0xD9, 0x3A, 0x3A), RGB(0xE8, 0x8B, 0x2E),
                                          RGB(0xE3, 0xC5, 0x2F), RGB(0x4F, 0xB0, 0x6A),
                                          RGB(0x3F, 0x7F, 0xE0), RGB(0x9A, 0x9C, 0xA6)};
        pipeColor_ = colors[std::clamp<int>(action.choice, 0, 7)];
        // The lines selected take it too.
        for (const std::size_t index : selection_) {
            if (index < scene_.Objects().size() && scene_.Objects()[index].pipe) {
                SceneObject line = scene_.Objects()[index];
                line.color = pipeColor_;
                scene_.Replace(index, std::move(line));
            }
        }
    } else if (action.command == L"EQUIPKIND") {
        static const EquipmentKind kinds[] = {EquipmentKind::Tank, EquipmentKind::Pump,
                                              EquipmentKind::Vessel};
        equipmentCommand_.SetKind(kinds[std::clamp<int>(action.choice, 0, 2)]);
    } else if (action.command == L"STEELPROFILE") {
        steelCommand_.SetProfile(action.choice);
        commandLine_.SetMessage(std::wstring(L"Profil\u00E9 : ") + steelCommand_.Profile().name);
    } else if (action.command == L"STEELMATERIAL") {
        steelMaterial_ = kSteelMaterials[std::clamp<int>(action.choice, 0,
                                                         static_cast<int>(std::size(kSteelMaterials)) - 1)].name;
        commandLine_.SetMessage(L"Mat\u00E9riau des pi\u00E8ces pos\u00E9es : " + steelMaterial_);
    } else if (!action.command.empty()) {
        commandLine_.Clear();  // a button replaces whatever was being typed
        RunCommand(action.command);
    }
}

// Keys that are not text. Returns true when the key was used.
bool MainWindow::OnKeyDown(WPARAM key) {
    if (key == VK_ESCAPE && account_.CloseMenu()) {
        Redraw();
        return true;
    }
    if (loginDialog_.IsOpen()) {
        OnLoginResult(loginDialog_.OnKey(key));  // Enter, Esc
        return true;
    }
    if (profileDialog_.IsOpen()) {
        if (key == VK_ESCAPE || key == VK_RETURN) {
            OnProfileResult(ProfileDialog::Result::Close);
        }
        return true;
    }
    if (projectDialog_.IsOpen()) {
        OnProjectResult(projectDialog_.OnKey(key));  // Tab, Enter, Esc
        return true;
    }
    if (projectManager_.IsOpen()) {
        if (key == VK_RETURN) {
            // The character of this Enter is not for the model shown next:
            // there, Enter repeats the last command.
            MSG character;
            PeekMessageW(&character, hwnd_, WM_CHAR, WM_CHAR, PM_REMOVE);
        }
        OnManagerResult(projectManager_.OnKey(key));  // arrows, Enter, Esc, keys of the search
        return true;
    }
    if (settings_.IsOpen()) {
        // The Options window takes the keyboard: Esc cancels, Enter accepts.
        if (key == VK_ESCAPE) {
            OnSettingsResult(SettingsDialog::Result::Cancelled);
        } else if (key == VK_RETURN) {
            OnSettingsResult(SettingsDialog::Result::Accepted);
        }
        return true;
    }
    switch (key) {
        case VK_ESCAPE:
            // Cancels, from the most recent thing to the oldest.
            if (ribbon_.CloseList()) {
                // only the list
            } else if (!commandLine_.Empty()) {
                commandLine_.Clear();
            } else if (measuring_ || movingScan_ || movingParts_ || linking_ || valving_) {
                linking_ = valving_ = false;
                linkFirst_.reset();
                if (movingParts_ && moveFrom_) {
                    EndMove(false);  // back where it was
                }
                measuring_ = movingScan_ = movingParts_ = false;
                measureFrom_.reset();
                moveFrom_.reset();
                commandLine_.SetMessage(L"*Annuler*");
            } else if (CommandActive()) {
                pickingIsoLine_ = false;
                pipeCommand_.Cancel();
                equipmentCommand_.Cancel();
                steelCommand_.Cancel();
                commandLine_.SetMessage(L"*Annuler*");
            } else {
                Select(std::nullopt);
            }
            Redraw();
            return true;
        case VK_DELETE:
            if (!CommandActive()) {
                EraseSelection();
            }
            return true;
        case VK_F8:
            pipeCommand_.SetOrtho(!pipeCommand_.Ortho());
            steelCommand_.SetOrtho(pipeCommand_.Ortho());
            config_.settings.ortho = pipeCommand_.Ortho();
            commandLine_.SetMessage(pipeCommand_.Ortho() ? L"<Ortho actif>" : L"<Ortho inactif>");
            TrackCommandCursor(lastCursor_.x, lastCursor_.y);
            Redraw();
            return true;
        case VK_SHIFT:
            TrackCommandCursor(lastCursor_.x, lastCursor_.y);  // switch to vertical
            return true;

        // --- The view from the keyboard: arrows turn it, with Shift they
        //     slide it; Page Up and Page Down zoom; Home shows everything ---
        case VK_LEFT:
        case VK_RIGHT:
        case VK_UP:
        case VK_DOWN: {
            const double x = key == VK_LEFT ? -1.0 : key == VK_RIGHT ? 1.0 : 0.0;
            const double y = key == VK_UP ? 1.0 : key == VK_DOWN ? -1.0 : 0.0;
            if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) {
                SlideView(x * 0.12, y * 0.12);
            } else {
                TurnView(x * 15.0, y * 10.0);
            }
            return true;
        }
        case VK_PRIOR:
            ZoomView(0.8);
            return true;
        case VK_NEXT:
            ZoomView(1.25);
            return true;
        case VK_HOME:
            ZoomExtents();
            return true;
        case VK_F1:
            ShowNavigationHelp();
            return true;
        // The keypad, when no figure is being typed: the usual views, and
        // the zoom on its plus and minus.
        case VK_ADD:
        case VK_SUBTRACT:
        case VK_NUMPAD1:
        case VK_NUMPAD3:
        case VK_NUMPAD5:
        case VK_NUMPAD7:
            if (CommandActive() || !commandLine_.Empty()) {
                return false;
            }
            switch (key) {
                case VK_ADD:      ZoomView(0.8); break;
                case VK_SUBTRACT: ZoomView(1.25); break;
                case VK_NUMPAD1:  LookFrom(-90.0, 0.0); break;   // front
                case VK_NUMPAD3:  LookFrom(0.0, 0.0); break;     // right
                case VK_NUMPAD7:  LookFrom(-90.0, 90.0); break;  // top
                default:          LookFrom(-135.0, kIsometricPitch); break;
            }
            return true;
        case 'N':
        case 'O':
        case 'S': {
            // Ctrl+N, Ctrl+O, Ctrl+S. (Ctrl+Alt is AltGr: a character, not a shortcut.)
            const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            if (!control || alt) {
                return false;
            }
            RunCommand(key == 'N' ? L"PROJECTNEW" : key == 'O' ? L"PROJECTOPEN" : L"QSAVE");
            return true;
        }
    }
    return false;
}

// Text keys: everything typed goes to the command line.
void MainWindow::OnChar(wchar_t character) {
    if (loginDialog_.IsOpen() || profileDialog_.IsOpen()) {
        return;
    }
    if (projectDialog_.IsOpen()) {
        OnProjectResult(projectDialog_.OnChar(character));
        return;
    }
    if (projectManager_.IsOpen()) {
        OnManagerResult(projectManager_.OnChar(character));  // typing searches
        return;
    }
    if (settings_.IsOpen()) {
        return;
    }
    switch (character) {
        case L'\r':
        case L' ':
            OnEnter();
            return;
        case L'\b':
            commandLine_.Backspace();
            break;
        default:
            if (character < 32 || character == 127) {
                return;  // Escape, Ctrl + letter...
            }
            // Only the figures of a point are typed (1500, 100,200, @0,0,800),
            // and only while a command waits for a point. Letters never
            // write anything: they are shortcuts.
            if ((character >= L'0' && character <= L'9') || character == L'@' ||
                character == L',' || character == L'.' || character == L'-') {
                if (!pipeCommand_.Active() && !equipmentCommand_.Active() &&
                    !steelCommand_.Active()) {
                    return;
                }
            } else {
                OnShortcut(static_cast<wchar_t>(towupper(character)));
                return;
            }
            commandLine_.Append(character);
            break;
    }
    Redraw();
}

void MainWindow::OnShortcut(wchar_t letter) {
    if (pickingIsoLine_ || measuring_ || movingScan_ || movingParts_ || linking_ || valving_) {
        return;
    }
    if (pipeCommand_.Active()) {
        if (letter == L'U') {
            commandLine_.Clear();
            RunCommand(L"U");  // takes back the last point
        }
        return;
    }
    if (steelCommand_.Active()) {
        // The options of the prompt: Elevation, Height, Rotate.
        if (letter == L'E') {
            steelCommand_.AskElevation();
        } else if (letter == L'H') {
            steelCommand_.AskHeight();
        } else if (letter == L'R') {
            steelCommand_.TurnSection();
        }
        commandLine_.Clear();
        Redraw();
        return;
    }
    if (equipmentCommand_.Active()) {
        if (letter == L'T' || letter == L'P') {
            commandLine_.Clear();
            RunCommand(std::wstring(1, letter));  // Tank or Pump
        }
        return;
    }
    switch (letter) {
        case L'P': RunCommand(L"PLANTPIPEADD"); break;
        case L'E': RunCommand(L"ERASE"); break;
        case L'M': RunCommand(L"MOVE"); break;
        case L'Z': RunCommand(L"ZOOM"); break;
        case L'L': RunCommand(L"LIST"); break;
        case L'B': RunCommand(L"STEELBEAM"); break;
        case L'C': RunCommand(L"STEELCOLUMN"); break;
        // The view, hands on the keyboard: forward and back, left and right.
        case L'W': ZoomView(0.8); break;
        case L'S': ZoomView(1.25); break;
        case L'A': SlideView(-0.12, 0.0); break;
        case L'D': SlideView(0.12, 0.0); break;
        case L'F': ZoomSelection(); break;
        default: break;
    }
}

void MainWindow::OnEnter() {
    if (!commandLine_.Empty()) {
        RunCommand(commandLine_.Take());
    } else if (steelCommand_.Active()) {
        steelCommand_.Cancel();  // Enter ends the placing of steel
        commandLine_.SetMessage(L"");
    } else if (equipmentCommand_.Active() || pickingIsoLine_) {
        // Enter without a point gives up, as in AutoCAD.
        pickingIsoLine_ = false;
        equipmentCommand_.Cancel();
        commandLine_.SetMessage(L"*Annuler*");
    } else if (pipeCommand_.Active()) {
        FinishPipe();
    } else if (!lastCommand_.empty()) {
        RunCommand(lastCommand_);  // Enter on an empty line repeats the last command
    }
    Redraw();
}

void MainWindow::RunCommand(const std::wstring& name) {
    // Project commands work at any time, even in the middle of another command.
    if (name == L"QSAVE" || name == L"SAVE") {
        SaveProject();
        Redraw();
        return;
    }
    if (name == L"PROJECTNEW" || name == L"NEW") {
        NewProject();
        Redraw();
        return;
    }
    if (name == L"PROJECTOPEN" || name == L"OPEN") {
        OpenProjectFromDisk();
        Redraw();
        return;
    }
    if (name == L"PROJECTMANAGER" || name == L"PROJECTS") {
        ShowProjectManager();
        return;
    }
    if (name == L"SIGNOUT" || name == L"LOGOUT") {
        SignOut();
        return;
    }
    if (name == L"PROFILE") {
        ShowProfile();
        return;
    }

    // Inside the pipe command, what is typed is an option of that command.
    if (pipeCommand_.Active()) {
        commandLine_.SetMessage(L"");
        if (name == L"U" || name == L"UNDO") {
            pipeCommand_.RemoveLastPoint();
        } else if (!EnterPoint(name)) {
            commandLine_.SetMessage(L"Point ou option attendu : \"" + name +
                                    L"\" ignor\u00E9.");
        }
        TrackCommandCursor(lastCursor_.x, lastCursor_.y);
        Redraw();
        return;
    }

    // Inside a steel command, what is typed is a point or the value of an
    // option; another steel command (a button of the ribbon) replaces it.
    if (steelCommand_.Active() && name.rfind(L"STEEL", 0) != 0) {
        commandLine_.SetMessage(L"");
        if (steelCommand_.GetAsking() != SteelCommand::Asking::Point) {
            wchar_t* end = nullptr;
            const double value = std::wcstod(name.c_str(), &end);
            if (end == name.c_str() || *end != L'\0' || !steelCommand_.EnterValue(value)) {
                commandLine_.SetMessage(L"Nombre attendu : \"" + name + L"\" ignor\u00E9.");
            }
        } else if (!EnterPoint(name)) {
            commandLine_.SetMessage(L"Point ou option attendu : \"" + name +
                                    L"\" ignor\u00E9.");
        }
        TrackCommandCursor(lastCursor_.x, lastCursor_.y);
        Redraw();
        return;
    }

    if (equipmentCommand_.Active()) {
        if (name == L"T" || name == L"TANK") {
            equipmentCommand_.SetKind(EquipmentKind::Tank);
        } else if (name == L"P" || name == L"PUMP") {
            equipmentCommand_.SetKind(EquipmentKind::Pump);
        } else if (EnterPoint(name)) {
            return;
        } else {
            commandLine_.SetMessage(L"Point ou option attendu.");
        }
        TrackCommandCursor(lastCursor_.x, lastCursor_.y);
        Redraw();
        return;
    }

    commandLine_.SetMessage(L"");
    pickingIsoLine_ = false;
    if (name == L"OPTIONS" || name == L"OP") {
        settings_.Open(config_.settings);
    } else if (name == L"LIST" || name == L"LI") {
        ListSelection();
    } else if (name == L"PLANTQUICKISO" || name == L"ISO") {
        ShowIso();
    } else if (name == L"PLANTPIPEADD") {
        StartPipe();
    } else if (name == L"PLANTEQUIPMENTCREATE" || name == L"EQUIP") {
        StartEquipment();
    } else if (name == L"STEELBEAM") {
        StartSteel(SteelCommand::Mode::Beam);
    } else if (name == L"STEELCOLUMN") {
        StartSteel(SteelCommand::Mode::Column);
    } else if (name == L"STEELPLATE") {
        StartSteel(SteelCommand::Mode::Plate);
    } else if (name == L"STEELSTIFFENER") {
        StartSteel(SteelCommand::Mode::Stiffener);
    } else if (name == L"DIST" || name == L"DI") {
        measuring_ = true;
        measureFrom_.reset();
        Redraw();
    } else if (name == L"PLANTVALVE" || name == L"VANNE") {
        steelCommand_.Cancel();
        pipeCommand_.Cancel();
        equipmentCommand_.Cancel();
        linking_ = false;
        valving_ = true;
        Redraw();
    } else if (name == L"STEELLINK" || name == L"RELIER") {
        valving_ = false;
        steelCommand_.Cancel();
        pipeCommand_.Cancel();
        equipmentCommand_.Cancel();
        linking_ = true;
        linkFirst_.reset();
        Redraw();
    } else if (name == L"MOVE" || name == L"M" || name == L"DEPLACER") {
        if (selection_.empty()) {
            commandLine_.SetMessage(L"S\u00E9lectionnez d'abord les objets \u00E0 d\u00E9placer.");
        } else {
            movingParts_ = true;
            movingScan_ = false;
            moveFrom_.reset();
        }
        Redraw();
    } else if (name == L"SCANMOVE") {
        if (scan_.Empty()) {
            commandLine_.SetMessage(L"Il n'y a pas de scan \u00E0 d\u00E9placer : importez-en un d'abord.");
        } else {
            movingScan_ = true;
            movingParts_ = false;
            moveFrom_.reset();
        }
        Redraw();
    } else if (name == L"SCANATTACH") {
        AttachScan();
    } else if (name == L"STEELSHEET") {
        steelCommand_.Cancel();
        ShowAssemblySheet();
    } else if (name == L"ERASE" || name == L"E") {
        EraseSelection();
    } else if (name == L"ZOOM" || name == L"Z" || name == L"ZOOMEXTENTS") {
        ZoomExtents();
    } else if (name == L"VIEWTOP") {
        LookFrom(-90.0, 90.0);
    } else if (name == L"VIEWFRONT") {
        LookFrom(-90.0, 0.0);
    } else if (name == L"VIEWRIGHT") {
        LookFrom(0.0, 0.0);
    } else if (name == L"VIEWSWISO") {
        LookFrom(-135.0, kIsometricPitch);
    } else if (name == L"VIEWSEISO") {
        LookFrom(-45.0, kIsometricPitch);
    } else {
        commandLine_.SetMessage(L"Commande inconnue \"" + name + L"\".");
        Redraw();
        return;
    }
    lastCommand_ = name;
    Redraw();
}

void MainWindow::StartPipe() {
    Select(std::nullopt);
    pipeCommand_.Start();
    TrackCommandCursor(lastCursor_.x, lastCursor_.y);
}

void MainWindow::StartSteel(SteelCommand::Mode mode) {
    Select(std::nullopt);
    steelCommand_.Start(mode);
    TrackCommandCursor(lastCursor_.x, lastCursor_.y);
}

void MainWindow::StartEquipment() {
    Select(std::nullopt);
    equipmentCommand_.Start();
    TrackCommandCursor(lastCursor_.x, lastCursor_.y);
}

void MainWindow::PlaceEquipment() {
    if (std::optional<SceneObject> equipment = equipmentCommand_.Place()) {
        scene_.Add(std::move(*equipment));
    }
    Redraw();
}

// A point typed on the command line: a distance, coordinates, or an offset
// from the previous point (see PointInput). Returns false when the text is
// not a point or the point cannot be used.
bool MainWindow::EnterPoint(const std::wstring& text) {
    const PointInput input = ParsePointInput(text);
    if (input.kind == PointInput::Kind::None) {
        return false;
    }

    if (steelCommand_.Active()) {
        std::optional<SceneObject> made;
        if (!steelCommand_.EnterPoint(input, made)) {
            return false;
        }
        if (made) {
            if (made->steel) {
                made->steel->material = steelMaterial_;
            }
            scene_.Add(std::move(*made));
        }
        Redraw();
        return true;
    }

    if (equipmentCommand_.Active()) {
        if (input.kind != PointInput::Kind::Absolute) {
            return false;
        }
        equipmentCommand_.SetPosition({input.x, input.y, 0.0});
        PlaceEquipment();
        return true;
    }

    const std::optional<Vec3> last = pipeCommand_.LastPoint();
    bool added = false;
    switch (input.kind) {
        case PointInput::Kind::Distance:
            added = pipeCommand_.AddPointAtDistance(input.distance);
            break;
        case PointInput::Kind::Absolute: {
            // Without a Z, the point stays at the level of the line.
            const double level = last ? last->z : pipeCommand_.Elevation();
            added = pipeCommand_.AddPointAt({input.x, input.y, input.hasZ ? input.z : level});
            break;
        }
        case PointInput::Kind::Relative:
            added = last && pipeCommand_.AddPointAt(*last + Vec3{input.x, input.y, input.z});
            break;
        default:
            break;
    }
    Redraw();
    return added;
}

void MainWindow::AttachScan() {
    const std::wstring path = AskScanFile();
    if (!path.empty()) {
        ImportScan(path);
    }
}

std::wstring MainWindow::AskScanFile() {
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = hwnd_;
    dialog.lpstrFilter = L"Scan ReCap (*.rcs)\0*.rcs\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrTitle = L"Importer un scan";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&dialog) ? std::wstring(path) : std::wstring();
}

void MainWindow::ImportScan(const std::wstring& path) {
    if (!LoadScan(path, Vec3{})) {
        return;
    }
    SaveScanLink();
    wchar_t size[96];
    std::swprintf(size, 96, L"%.1f x %.1f x %.1f m", (scan_.high.x - scan_.low.x) / 1000.0,
                  (scan_.high.y - scan_.low.y) / 1000.0, (scan_.high.z - scan_.low.z) / 1000.0);
    commandLine_.SetMessage(L"Scan import\u00E9 : " + std::to_wstring(scan_.points.size()) +
                            L" points affich\u00E9s sur " +
                            std::to_wstring(scan_.pointsInFile) + L", " + size + L".");
    ZoomExtents();
}

bool MainWindow::LoadScan(const std::wstring& path, Vec3 offset) {
    // Every point of a scan is kept, up to this many (what the memory of
    // the graphics card takes without trouble).
    const std::size_t kMostPoints = 20000000;
    PointCloud scan;
    std::wstring error;
    const HCURSOR before = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    // Read by another thread, while this one shows how far it is.
    std::atomic<int> percent{0};
    std::atomic<bool> finished{false};
    bool read = false;
    std::thread reader([&] {
        read = ReadRcsFile(path, kMostPoints, scan, error, &percent);
        finished = true;
    });
    const std::size_t slash = path.find_last_of(L"\\/");
    loading_ = true;
    loadingText_ = L"Chargement du scan " +
                   (slash == std::wstring::npos ? path : path.substr(slash + 1)) + L"\u2026";
    while (!finished) {
        loadingDone_ = static_cast<float>(percent.load()) / 100.0f;
        Redraw();
        UpdateWindow(hwnd_);
        // The window stays alive for Windows; what is clicked or typed
        // meanwhile is dropped.
        MSG message;
        while (PeekMessageW(&message, hwnd_, WM_MOUSEFIRST, WM_MOUSELAST, PM_REMOVE) ||
               PeekMessageW(&message, hwnd_, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE)) {
        }
        Sleep(30);
    }
    reader.join();
    if (read) {
        // Sending the points to the graphics card comes with the next image.
        loadingDone_ = 1.0f;
        loadingText_ = L"Affichage du scan\u2026";
        Redraw();
        UpdateWindow(hwnd_);
    }
    loading_ = false;
    SetCursor(before);
    if (!read) {
        commandLine_.SetMessage(error);
        Redraw();
        return false;
    }
    renderer_.SetPointCloud(nullptr);  // the points shown are about to go
    scan_ = std::move(scan);
    scan_.offset = offset;
    renderer_.SetPointCloud(&scan_.points);
    renderer_.SetPointCloudOffset(offset);
    return true;
}

std::wstring MainWindow::ScanLinkFile() const {
    return project_ ? project_->folder + L"\\Scans.idescan" : std::wstring();
}

void MainWindow::SaveScanLink() const {
    const std::wstring file = ScanLinkFile();
    if (file.empty()) {
        return;
    }
    if (scan_.Empty()) {
        DeleteFileW(file.c_str());
        return;
    }
    if (FILE* out = _wfopen(file.c_str(), L"wb")) {
        std::fprintf(out, "scan %s\noffset %.3f %.3f %.3f\n", ToUtf8(scan_.file).c_str(),
                     scan_.offset.x, scan_.offset.y, scan_.offset.z);
        std::fclose(out);
    }
}

void MainWindow::LoadScanLink() {
    const std::wstring file = ScanLinkFile();
    FILE* in = file.empty() ? nullptr : _wfopen(file.c_str(), L"rb");
    if (!in) {
        return;
    }
    std::string path;
    Vec3 offset;
    char line[2048];
    while (std::fgets(line, sizeof(line), in)) {
        std::string text = line;
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
            text.pop_back();
        }
        if (text.rfind("scan ", 0) == 0) {
            path = text.substr(5);
        } else if (text.rfind("offset ", 0) == 0) {
            std::sscanf(text.c_str() + 7, "%lf %lf %lf", &offset.x, &offset.y, &offset.z);
        }
    }
    std::fclose(in);
    if (!path.empty() && !LoadScan(FromUtf8(path), offset)) {
        commandLine_.SetMessage(L"Le scan du projet est introuvable : " + FromUtf8(path));
    }
}

// Opens the assembly sheets of all the steel of the model, in their window.
void MainWindow::ShowAssemblySheet() {
    IsoSheetInfo info;
    info.project = project_ ? project_->name : std::wstring();
    info.drawnBy = user_ ? user_->DisplayName() : std::wstring();
    const HCURSOR before = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    SheetDocument document = BuildAssemblySheets(scene_, info);
    SetCursor(before);
    // The viewer asks for the sheets again when its reader turns a view.
    // Its window never outlives this one, nor the model it shows.
    document.rebuild = [this, info](const std::vector<int>& chosen) {
        AssemblyViews views;
        views.elevation = chosen.size() > 0 ? chosen[0] : 0;
        views.corner = chosen.size() > 1 ? chosen[1] : 0;
        return BuildAssemblySheets(scene_, info, views);
    };
    if (document.pages.empty()) {
        commandLine_.SetMessage(
            L"Aucun acier dans le mod\u00E8le : placez d'abord des poutres et des poteaux.");
    } else {
        const std::size_t pages = document.pages.size();
        if (assemblyWindow_.Show(hwnd_, std::move(document),
                                 project_ ? project_->folder : std::wstring())) {
            commandLine_.SetMessage(L"Fiches d'assemblage ouvertes dans leur fen\u00EAtre : " +
                                    std::to_wstring(pages) + L" pages.");
        } else {
            commandLine_.SetMessage(
                L"La fen\u00EAtre des fiches d'assemblage n'a pas pu \u00EAtre ouverte.");
        }
    }
    Redraw();
}

// LIST: what the selected object is, in figures.
void MainWindow::ListSelection() {
    if (!selected_) {
        commandLine_.SetMessage(L"S\u00E9lectionnez d'abord un objet, puis LIST.");
        Redraw();
        return;
    }
    const SceneObject& object = scene_.Objects()[*selected_];
    if (object.steel) {
        const SteelData& steel = *object.steel;
        wchar_t weight[32];
        swprintf(weight, 32, L"%.2f", SteelWeight(steel));
        commandLine_.SetMessage(steel.profile + L"   " + steel.material + L"   longueur " +
                                std::to_wstring(std::lround(SteelLength(steel))) + L" mm   " +
                                weight + L" kg");
        Redraw();
        return;
    }
    if (!object.pipe) {
        commandLine_.SetMessage(L"\u00C9quipement, " + std::to_wstring(object.nozzles.size()) +
                                L" piquage(s).");
        Redraw();
        return;
    }
    const PipeData& line = *object.pipe;
    double centerline = 0.0;
    for (std::size_t i = 0; i + 1 < line.points.size(); ++i) {
        centerline += Length(line.points[i + 1] - line.points[i]);
    }
    double cut = 0.0;
    int elbows = 0;
    for (const RoutePiece& piece : RoutePieces(line.points, line.spec)) {
        cut += piece.length;
        elbows += piece.elbow ? 1 : 0;
    }
    commandLine_.SetMessage(L"Ligne " + line.tag + L"   " + line.size + L"   axe " +
                            std::to_wstring(std::lround(centerline)) +
                            L" mm   tuyau \u00E0 couper " + std::to_wstring(std::lround(cut)) +
                            L" mm   " + std::to_wstring(elbows) + L" coude(s)");
    Redraw();
}

// Puts the settings to work. Called at start and after the Options window.
void MainWindow::ApplySettings() {
    const Settings& settings = config_.settings;
    SnapStep() = settings.snapStep;
    pipeCommand_.SetOrtho(settings.ortho);
    steelCommand_.SetOrtho(settings.ortho);
    pipeCommand_.SetElevation(settings.elevation);
    renderer_.SetAntialiasing(settings.antialiasing);
    // The theme: the interface, and the 3D view (its dark colors are those
    // of config.ini, kept aside the first time).
    static const COLORREF darkView[3] = {config_.background, config_.gridMinor,
                                         config_.gridMajor};
    theme::SetLight(settings.lightTheme);
    config_.background = settings.lightTheme ? theme::kViewBackground : darkView[0];
    config_.gridMinor = settings.lightTheme ? theme::kViewGridMinor : darkView[1];
    config_.gridMajor = settings.lightTheme ? theme::kViewGridMajor : darkView[2];
    renderer_.InvalidateView();
    Redraw();
}

void MainWindow::OnSettingsResult(SettingsDialog::Result result) {
    switch (result) {
        case SettingsDialog::Result::None:
            return;
        case SettingsDialog::Result::Accepted:
            config_.settings = settings_.Values();
            settings_.Close();
            ApplySettings();
            commandLine_.SetMessage(SaveSettings(config_)
                                        ? L"Options enregistr\u00E9es."
                                        : L"Options appliqu\u00E9es, config.ini non \u00E9crit.");
            break;
        case SettingsDialog::Result::Cancelled:
            settings_.Close();
            break;
        default:
            break;
    }
    Redraw();
}

void MainWindow::BeginSession() {
    loginDialog_.SetServer(config_.server);
    loginDialog_.Open();
    // The token of the last run opens the session again, if the server still
    // knows it: no need to sign in every morning.
    const std::string token = LoadIdemToken();
    if (!token.empty()) {
        loginDialog_.SetChecking();
        RunAuth([server = config_.server, token] { return IdemCheck(server, token); });
    }
}

void MainWindow::StartSignIn() {
    CancelSignIn();  // a click while already waiting starts over
    // The address comes from config.ini and is handed to Windows to open:
    // only a web address goes there.
    if (config_.server.rfind(L"http://", 0) != 0 && config_.server.rfind(L"https://", 0) != 0) {
        loginDialog_.SetError(L"L'adresse du serveur Idem dans config.ini doit commencer par "
                              L"http:// ou https://.");
        Redraw();
        return;
    }
    const auto flow = std::make_shared<BrowserSignIn>();
    if (!flow->Listen()) {
        loginDialog_.SetError(L"IdeCAD n'a pas pu se mettre \u00E0 l'\u00E9coute du navigateur.");
        Redraw();
        return;
    }
    const std::wstring page = flow->PageUrl(config_.server);
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd_, L"open", page.c_str(), nullptr, nullptr,
                                                SW_SHOWNORMAL)) <= 32) {
        loginDialog_.SetError(L"Le navigateur n'a pas pu \u00EAtre ouvert.");
        Redraw();
        return;
    }
    signInCancelled_ = std::make_shared<std::atomic<bool>>(false);
    loginDialog_.SetWaiting();
    RunAuth([flow, cancelled = signInCancelled_, server = config_.server] {
        return flow->Wait(server, *cancelled);
    });
    Redraw();
}

void MainWindow::CancelSignIn() {
    if (signInCancelled_) {
        signInCancelled_->store(true);  // the waiting thread stops within a moment
        signInCancelled_.reset();
        ++authRequest_;                 // and its answer, if any, is ignored
    }
}

void MainWindow::RunAuth(std::function<AuthResult()> request) {
    // The server may take seconds to answer, and the browser minutes to come
    // back: the window must not freeze meanwhile.
    const unsigned number = ++authRequest_;
    std::thread([hwnd = hwnd_, number, request = std::move(request)] {
        auto* result = new AuthResult(request());
        if (!PostMessageW(hwnd, kAuthDone, number, reinterpret_cast<LPARAM>(result))) {
            delete result;  // the window is gone
        }
    }).detach();
}

void MainWindow::OnAuthDone(unsigned request, const AuthResult& result) {
    if (request != authRequest_ || !loginDialog_.IsOpen()) {
        return;  // given up since
    }
    signInCancelled_.reset();
    if (result.status != AuthResult::Status::Ok) {
        // A token the server refuses is of no use any more. One it could not
        // be asked about is kept for the next run.
        if (result.status == AuthResult::Status::Expired ||
            result.status == AuthResult::Status::NotAllowed) {
            ForgetIdemToken();
        }
        loginDialog_.SetError(result.message);
        Redraw();
        return;
    }
    token_ = result.token;
    user_ = result.user;
    SaveIdemToken(token_);
    account_.SetUser(user_->DisplayName(), user_->role);
    projectManager_.SetAccount(user_->DisplayName(), user_->role);
    loginDialog_.Close();
    // The token lasts twelve hours and is not extended: when it runs out,
    // signing in is asked again. The model stays as it is behind the window.
    const long long seconds = std::clamp(result.expiresIn, 1LL, 24LL * 3600);
    SetTimer(hwnd_, kSessionTimer, static_cast<UINT>(seconds * 1000), nullptr);
    sessionEnds_ = static_cast<long long>(std::time(nullptr)) + seconds;
    commandLine_.SetMessage(L"Connect\u00E9 en tant que " + user_->DisplayName() +
                            (user_->role.empty() ? L"." : L" (" + user_->role + L")."));
    // The person was in the browser: IdeCAD comes back to the front, or at
    // least asks for it in the taskbar when Windows does not allow more.
    if (!SetForegroundWindow(hwnd_)) {
        FlashWindow(hwnd_, TRUE);
    }
    Redraw();
}

void MainWindow::OnLoginResult(LoginDialog::Result result) {
    switch (result) {
        case LoginDialog::Result::None:
            return;
        case LoginDialog::Result::Exit:
            CancelSignIn();
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            break;
        case LoginDialog::Result::SignIn:
            StartSignIn();
            break;
        case LoginDialog::Result::Cancel:
            CancelSignIn();
            loginDialog_.Open();
            break;
        default:
            break;
    }
    Redraw();
}

void MainWindow::OnAccountAction(AccountButton::Action action) {
    if (action == AccountButton::Action::SignIn) {
        StartSignIn();
    } else if (action == AccountButton::Action::SignOut) {
        SignOut();
    } else if (action == AccountButton::Action::Profile) {
        ShowProfile();
    }
    Redraw();
}

void MainWindow::ShowProfile() {
    if (!user_) {
        return;
    }
    // "today, 19:42", or the date when the session ends another day.
    std::wstring until;
    const std::time_t end = static_cast<std::time_t>(sessionEnds_);
    const std::time_t now = std::time(nullptr);
    std::tm endTime = {};
    std::tm today = {};
    if (localtime_s(&endTime, &end) == 0 && localtime_s(&today, &now) == 0) {
        wchar_t text[64];
        const bool sameDay = endTime.tm_yday == today.tm_yday && endTime.tm_year == today.tm_year;
        if (sameDay) {
            swprintf(text, 64, L"aujourd'hui, %02d:%02d", endTime.tm_hour, endTime.tm_min);
        } else {
            swprintf(text, 64, L"%04d-%02d-%02d, %02d:%02d", endTime.tm_year + 1900,
                     endTime.tm_mon + 1, endTime.tm_mday, endTime.tm_hour, endTime.tm_min);
        }
        until = text;
    }
    profileDialog_.Open({user_->DisplayName(), user_->login, user_->role, user_->email,
                         config_.server, until});
    Redraw();
}

void MainWindow::OnProfileResult(ProfileDialog::Result result) {
    switch (result) {
        case ProfileDialog::Result::None:
            return;
        case ProfileDialog::Result::Close:
            profileDialog_.Close();
            break;
        case ProfileDialog::Result::SignOut:
            profileDialog_.Close();
            SignOut();
            break;
        default:
            break;
    }
    Redraw();
}

void MainWindow::SignOut() {
    if (!user_) {
        return;
    }
    if (!token_.empty()) {
        // The server forgets the token; nobody waits for its answer.
        std::thread([server = config_.server, token = token_] {
            IdemSignOut(server, token);
        }).detach();
    }
    EndSession(L"Vous \u00EAtes d\u00E9connect\u00E9.");
}

void MainWindow::EndSession(const std::wstring& notice) {
    KillTimer(hwnd_, kSessionTimer);
    ForgetIdemToken();
    token_.clear();
    user_.reset();
    account_.SetUser(L"", L"");
    projectManager_.SetAccount(L"", L"");
    isoWindow_.Close();  // nothing of the model stays in reach without an account
    assemblyWindow_.Close();
    profileDialog_.Close();
    // Whatever the mouse was doing stops here.
    ribbon_.CloseList();
    if (GetCapture() == hwnd_) {
        ReleaseCapture();
    }
    loginDialog_.Open(notice);
    Redraw();
}

std::wstring MainWindow::Title() const {
    std::wstring title = config_.title;
    if (project_) {
        title += L" - " + project_->name;
    }
    return Modified() ? title + L" *" : title;
}

void MainWindow::ResetModelState() {
    meshes_ = SceneMeshes();  // they were those of the objects of the old scene
    selected_.reset();
    selection_.clear();
    pipeCommand_.Cancel();
    equipmentCommand_.Cancel();
    steelCommand_.Cancel();
    pickingIsoLine_ = false;
    renderer_.SetPointCloud(nullptr);  // the scan was attached to the old model
    scan_ = PointCloud();
    isoWindow_.Close();  // its line was of the model that is replaced
    assemblyWindow_.Close();
    // Line numbering goes on after the highest tag of the model (L-007 -> 8).
    nextLineNumber_ = 1;
    for (const SceneObject& object : scene_.Objects()) {
        if (object.pipe && object.pipe->tag.size() > 2) {
            const int number = static_cast<int>(std::wcstol(object.pipe->tag.c_str() + 2, nullptr, 10));
            nextLineNumber_ = std::max(nextLineNumber_, number + 1);
        }
    }
    savedRevision_ = scene_.Revision();
    renderer_.InvalidateScene();
}

void MainWindow::RememberProject() {
    if (project_) {
        RememberRecentProject(project_->File());  // on top of the Project Manager's list
    }
}

bool MainWindow::ConfirmDiscard() {
    if (!Modified()) {
        return true;
    }
    const int answer =
        MessageBoxW(hwnd_, L"Enregistrer les modifications du mod\u00E8le ?",
                    config_.title.c_str(), MB_YESNOCANCEL | MB_ICONQUESTION);
    if (answer == IDYES) {
        // Without a project, this opens Project Setup: what was asked waits.
        return SaveProject();
    }
    return answer == IDNO;
}

void MainWindow::ShowProjectManager() {
    std::vector<ProjectEntry> entries;
    for (const RecentProject& recent : LoadRecentProjects()) {
        ProjectEntry entry;
        entry.file = recent.file;
        Project project;
        if (OpenProject(recent.file, project)) {
            entry.name = project.name;
            entry.description = project.description;
            entry.folder = project.folder;
        } else {
            // Moved, renamed or deleted since: shown, but it cannot be opened.
            const std::size_t slash = recent.file.find_last_of(L"\\/");
            const std::size_t start = slash == std::wstring::npos ? 0 : slash + 1;
            const std::size_t dot = recent.file.rfind(L'.');
            entry.name = recent.file.substr(start, dot > start ? dot - start : std::wstring::npos);
            entry.folder = slash == std::wstring::npos ? recent.file : recent.file.substr(0, slash);
            entry.missing = true;
        }
        entry.opened = recent.opened;
        entry.favorite = recent.favorite;
        if (!entry.missing) {
            // When the model was last saved; a project nothing was drawn in
            // yet has only its project file.
            WIN32_FILE_ATTRIBUTE_DATA data = {};
            const std::wstring model = entry.folder + L"\\Model.idecad";
            if (GetFileAttributesExW(model.c_str(), GetFileExInfoStandard, &data) ||
                GetFileAttributesExW(entry.file.c_str(), GetFileExInfoStandard, &data)) {
                ULARGE_INTEGER ticks;
                ticks.LowPart = data.ftLastWriteTime.dwLowDateTime;
                ticks.HighPart = data.ftLastWriteTime.dwHighDateTime;
                // Windows counts hundreds of nanoseconds since 1601.
                entry.modified =
                    static_cast<long long>(ticks.QuadPart / 10000000ULL) - 11644473600LL;
            }
        }
        entries.push_back(std::move(entry));
    }
    // With a project already open, the manager can be left to go back to it.
    const bool canClose = project_.has_value();
    if (user_) {
        projectManager_.SetAccount(user_->DisplayName(), user_->role);
    }
    if (projectManager_.IsOpen()) {
        projectManager_.SetEntries(std::move(entries));
    } else {
        pickingIsoLine_ = false;
        pipeCommand_.Cancel();
        equipmentCommand_.Cancel();
        ribbon_.CloseList();
        projectManager_.Open(std::move(entries), canClose);
    }
    Redraw();
}

void MainWindow::OpenFromManager(const std::wstring& file) {
    if (!ConfirmDiscard()) {
        return;
    }
    if (!LoadProjectFile(file)) {
        projectManager_.SetError(L"Ce projet n'a pas pu \u00EAtre ouvert.");
        return;
    }
    projectManager_.Close();
    RememberProject();
    ZoomExtents();
    commandLine_.SetMessage(L"Projet " + project_->name + L" ouvert.");
}

void MainWindow::OnManagerResult(ProjectManager::Result result) {
    switch (result) {
        case ProjectManager::Result::None:
            return;
        case ProjectManager::Result::OpenSelected:
            if (const ProjectEntry* entry = projectManager_.Selected()) {
                OpenFromManager(std::wstring(entry->file));
            }
            break;
        case ProjectManager::Result::Browse: {
            const std::wstring file = AskProjectFile(hwnd_);
            if (!file.empty()) {
                OpenFromManager(file);
            }
            break;
        }
        case ProjectManager::Result::New:
            NewProject();  // Project Setup opens over the manager
            break;
        case ProjectManager::Result::Scan: {
            // A project made around a scan: the file first, then Project Setup.
            const std::wstring scan = AskScanFile();
            if (!scan.empty()) {
                NewProject();
                if (projectDialog_.IsOpen()) {
                    pendingScan_ = scan;
                }
            }
            break;
        }
        case ProjectManager::Result::Remove:
            if (const ProjectEntry* entry = projectManager_.Selected()) {
                ForgetRecentProject(entry->file);
                ShowProjectManager();  // the list again, without it
            }
            break;
        case ProjectManager::Result::Reveal:
            if (const ProjectEntry* entry = projectManager_.Selected()) {
                // Explorer, on the folder of the project (or what is left of its path).
                ShellExecuteW(hwnd_, L"open", entry->folder.c_str(), nullptr, nullptr,
                              SW_SHOWNORMAL);
            }
            break;
        case ProjectManager::Result::FavoriteChanged:
            if (const ProjectEntry* entry = projectManager_.Selected()) {
                SetRecentProjectFavorite(entry->file, entry->favorite);
                ShowProjectManager();  // the views and their counts follow
            }
            break;
        case ProjectManager::Result::Close:
            projectManager_.Close();
            break;
        default:
            break;
    }
    Redraw();
}

void MainWindow::NewProject() {
    if (!ConfirmDiscard()) {
        return;
    }
    keepModel_ = false;
    pendingScan_.clear();
    projectDialog_.Open(DocumentsFolder());
}

void MainWindow::OpenProjectFromDisk() {
    if (!ConfirmDiscard()) {
        return;
    }
    const std::wstring file = AskProjectFile(hwnd_);
    if (file.empty()) {
        return;
    }
    if (!LoadProjectFile(file)) {
        commandLine_.SetMessage(L"Ce projet n'a pas pu \u00EAtre ouvert : " + file);
        return;
    }
    RememberProject();
    ZoomExtents();
    commandLine_.SetMessage(L"Projet " + project_->name + L" ouvert.");
}

bool MainWindow::LoadProjectFile(const std::wstring& file) {
    Project opened;
    if (!OpenProject(file, opened)) {
        return false;
    }
    // A project without a model file is a project nothing was drawn in yet.
    Scene loaded;
    const bool hasModel =
        GetFileAttributesW(opened.ModelFile().c_str()) != INVALID_FILE_ATTRIBUTES;
    if (hasModel && !LoadModel(opened.ModelFile(), loaded)) {
        return false;
    }
    scene_ = std::move(loaded);
    project_ = opened;
    ResetModelState();
    LoadScanLink();
    return true;
}

bool MainWindow::SaveProject() {
    if (!project_) {
        keepModel_ = true;
        projectDialog_.Open(DocumentsFolder());
        commandLine_.SetMessage(L"Cr\u00E9ez un projet pour y enregistrer le mod\u00E8le.");
        return false;
    }
    // Written beside the model first, then put in its place: a failure in
    // the middle leaves the previous model intact.
    const std::wstring file = project_->ModelFile();
    const std::wstring temporary = file + L".tmp";
    if (!SaveModel(temporary, scene_) ||
        !MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temporary.c_str());
        commandLine_.SetMessage(L"Le mod\u00E8le n'a pas pu \u00EAtre \u00E9crit : " + file);
        return false;
    }
    savedRevision_ = scene_.Revision();
    commandLine_.SetMessage(L"Enregistr\u00E9 : " + file);
    return true;
}

void MainWindow::OnProjectResult(ProjectDialog::Result result) {
    switch (result) {
        case ProjectDialog::Result::None:
            return;
        case ProjectDialog::Result::Cancel:
            projectDialog_.Close();
            break;
        case ProjectDialog::Result::Browse: {
            const std::wstring folder =
                AskFolder(hwnd_, L"Choisissez l'emplacement du dossier du projet");
            if (!folder.empty()) {
                projectDialog_.SetFolder(folder);
            }
            break;
        }
        case ProjectDialog::Result::Create: {
            Project created;
            std::wstring error;
            if (!CreateProject(projectDialog_.Value(ProjectDialog::kFolder),
                               projectDialog_.Value(ProjectDialog::kName),
                               projectDialog_.Value(ProjectDialog::kDescription), created, error)) {
                projectDialog_.SetError(error);
                break;
            }
            projectDialog_.Close();
            projectManager_.Close();
            project_ = created;
            if (!keepModel_) {
                scene_ = Scene();  // a new project starts empty
                ResetModelState();
            }
            RememberProject();
            if (SaveProject()) {
                commandLine_.SetMessage(L"Projet " + created.name + L" cr\u00E9\u00E9 dans " +
                                        created.folder);
            }
            if (!keepModel_ && !pendingScan_.empty()) {
                ImportScan(pendingScan_);
            }
            pendingScan_.clear();
            break;
        }
        default:
            break;
    }
    Redraw();
}

// Opens the isometric drawing of the selected pipe line, in its own window.
void MainWindow::ShowIso() {
    pickingIsoLine_ = false;
    const auto& objects = scene_.Objects();
    if (!selected_ || !objects[*selected_].pipe) {
        // No line selected: take the only line of the model, or ask for one.
        std::optional<std::size_t> onlyLine;
        int lines = 0;
        for (std::size_t index = 0; index < objects.size(); ++index) {
            if (objects[index].pipe) {
                onlyLine = index;
                ++lines;
            }
        }
        if (lines == 0) {
            commandLine_.SetMessage(L"Aucune ligne de tuyauterie dans le mod\u00E8le.");
            Redraw();
            return;
        }
        if (lines > 1) {
            selected_.reset();
            selection_.clear();
            pickingIsoLine_ = true;
            Redraw();
            return;
        }
        selected_ = onlyLine;
        selection_ = {*onlyLine};
    }
    const PipeData& line = *objects[*selected_].pipe;
    IsoSheetInfo info;
    info.project = project_ ? project_->name : std::wstring();
    info.drawnBy = user_ ? user_->DisplayName() : std::wstring();
    SheetDocument document;
    document.title = L"Isom\u00E9trique  " + line.tag;
    document.details = L"A3 paysage";
    if (!line.size.empty()) {
        document.details = line.size + L"  \u00B7  " + document.details;
    }
    if (!info.project.empty()) {
        document.details = info.project + L"  \u00B7  " + document.details;
    }
    document.fileName = L"Iso " + line.tag;
    document.properties = {
        {L"Projet", info.project.empty() ? L"-" : info.project},
        {L"Ligne", line.tag},
        {L"Diam\u00E8tre", line.size.empty() ? L"-" : line.size},
        {L"Dessin\u00E9 par", info.drawnBy.empty() ? L"-" : info.drawnBy},
    };
    SheetPage page;
    page.width = kIsoSheetWidth;
    page.height = kIsoSheetHeight;
    page.draw = [line, info](UiCanvas& canvas) {
        DrawIsoSheet(canvas, line, info, 0.0f, 0.0f, kIsoSheetWidth, kIsoSheetHeight);
    };
    document.pages.push_back(std::move(page));
    if (isoWindow_.Show(hwnd_, std::move(document),
                        project_ ? project_->folder : std::wstring())) {
        commandLine_.SetMessage(L"Isom\u00E9trique de la ligne " + line.tag +
                                L" ouverte dans sa fen\u00EAtre.");
    } else {
        commandLine_.SetMessage(
            L"La fen\u00EAtre de l'isom\u00E9trique n'a pas pu \u00EAtre ouverte.");
    }
    Redraw();
}

// The selection follows the cursor: on the level of the point it is held by,
// or straight up and down with Shift.
void MainWindow::MoveSelectionTo(int x, int y) {
    if (!moveFrom_) {
        return;
    }
    const Ray ray = controller_.PixelRay(x, y);
    Vec3 by = moveApplied_;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) {
        if (const std::optional<double> rise = ClosestOnLine(*moveFrom_, {0.0, 0.0, 1.0}, ray)) {
            by = {0.0, 0.0, std::round(*rise)};
        }
    } else if (const std::optional<Vec3> hit = OnLevel(ray, moveFrom_->z)) {
        by = {std::round(hit->x - moveFrom_->x), std::round(hit->y - moveFrom_->y), 0.0};
        // Towards the horizon, a few pixels are hundreds of meters: the
        // selection never goes further than twice as far as it was held.
        const double reach = 2.0 * Length(*moveFrom_ - camera_.Eye());
        if (Length(by) > reach) {
            by = by * (reach / Length(by));
            by = {std::round(by.x), std::round(by.y), 0.0};
        }
    } else {
        return;  // the cursor is above the horizon: nowhere on that level
    }
    const Vec3 step = by - moveApplied_;
    if (Length(step) == 0.0) {
        return;
    }
    for (const std::size_t index : selection_) {
        scene_.Move(index, step);
    }
    moveApplied_ = by;
    wchar_t text[160];
    std::swprintf(text, 160, L"D\u00E9placement : dX = %.0f  dY = %.0f  dZ = %.0f mm  (Maj : vertical)",
                  by.x, by.y, by.z);
    commandLine_.SetMessage(text);
    Redraw();
}

// Ends a move: kept where it is, or put back.
void MainWindow::EndMove(bool keep) {
    if (!keep) {
        for (const std::size_t index : selection_) {
            scene_.Move(index, moveApplied_ * -1.0);
        }
        commandLine_.SetMessage(L"*Annuler*");
    } else {
        wchar_t text[160];
        std::swprintf(text, 160, L"%d objet(s) d\u00E9plac\u00E9(s) de dX = %.0f  dY = %.0f  dZ = %.0f mm.",
                      static_cast<int>(selection_.size()), moveApplied_.x, moveApplied_.y,
                      moveApplied_.z);
        commandLine_.SetMessage(text);
    }
    movingParts_ = false;
    moveFrom_.reset();
    moveApplied_ = Vec3{};
    Redraw();
}

void MainWindow::EraseSelection() {
    if (!selected_) {
        commandLine_.SetMessage(L"S\u00E9lectionnez d'abord un objet, puis ERASE.");
        Redraw();
        return;
    }
    // From the last one: removing an object moves those after it.
    const std::size_t count = selection_.size();
    for (auto index = selection_.rbegin(); index != selection_.rend(); ++index) {
        if (*index < scene_.Objects().size()) {
            scene_.Remove(*index);
        }
    }
    selected_.reset();
    selection_.clear();
    const std::wstring plural = count > 1 ? L"s" : L"";
    commandLine_.SetMessage(std::to_wstring(count) + L" trouv\u00E9" + plural + L", " +
                            std::to_wstring(count) + L" effac\u00E9" + plural);
    Redraw();
}

void MainWindow::ZoomExtents() {
    Vec3 center;
    double radius = 0.0;
    bool any = SceneBounds(scene_, meshes_, center, radius);
    if (!scan_.Empty()) {
        // The scan counts too: the sphere around both.
        const Vec3 scanCenter = (scan_.low + scan_.high) * 0.5 + scan_.offset;
        const double scanRadius = Length(scan_.high - scan_.low) / 2.0;
        if (!any) {
            center = scanCenter;
            radius = scanRadius;
        } else {
            const double apart = Length(scanCenter - center);
            if (apart + scanRadius > radius) {
                const double both = std::max(scanRadius, (apart + radius + scanRadius) / 2.0);
                if (apart > 1e-9 && both > scanRadius) {
                    center = scanCenter + (center - scanCenter) * ((both - scanRadius) / apart);
                } else {
                    center = scanCenter;
                }
                radius = both;
            }
        }
        any = true;
    }
    if (any) {
        const Viewport& view = controller_.GetViewport();
        camera_.Fit(center, radius, static_cast<double>(view.width) / view.height);
    }
    Redraw();
}

void MainWindow::TurnView(double yawDegrees, double pitchDegrees) {
    // Around the point the camera looks at: the middle of the view.
    camera_.Orbit(-yawDegrees * kRadiansPerDegree, pitchDegrees * kRadiansPerDegree);
    TrackCommandCursor(lastCursor_.x, lastCursor_.y);
    Redraw();
}

void MainWindow::SlideView(double right, double up) {
    const Viewport& view = controller_.GetViewport();
    // The model follows the arrow: the camera goes the other way.
    camera_.Pan(-right * view.width, up * view.height, view.height);
    TrackCommandCursor(lastCursor_.x, lastCursor_.y);
    Redraw();
}

void MainWindow::ZoomView(double factor) {
    camera_.ZoomAbout(camera_.target, factor);
    TrackCommandCursor(lastCursor_.x, lastCursor_.y);
    Redraw();
}

void MainWindow::ZoomSelection() {
    if (!selected_ || *selected_ >= scene_.Objects().size()) {
        ZoomExtents();
        return;
    }
    Mesh mesh;
    AppendObject(scene_.Objects()[*selected_], mesh);
    if (mesh.vertices.empty()) {
        return;
    }
    Vec3 low = {mesh.vertices[0].x, mesh.vertices[0].y, mesh.vertices[0].z};
    Vec3 high = low;
    for (const MeshVertex& v : mesh.vertices) {
        low = {std::min(low.x, static_cast<double>(v.x)), std::min(low.y, static_cast<double>(v.y)),
               std::min(low.z, static_cast<double>(v.z))};
        high = {std::max(high.x, static_cast<double>(v.x)),
                std::max(high.y, static_cast<double>(v.y)),
                std::max(high.z, static_cast<double>(v.z))};
    }
    const Viewport& view = controller_.GetViewport();
    // A little air around the object.
    camera_.Fit((low + high) * 0.5, std::max(Length(high - low) * 0.5, 1.0) * 1.3,
                static_cast<double>(view.width) / view.height);
    Redraw();
}

void MainWindow::ShowNavigationHelp() {
    commandLine_.SetMessage(
        L"Vue : glisser droit ou fl\u00E8ches : tourner  \u00B7  "
        L"glisser milieu ou Maj+fl\u00E8ches : d\u00E9placer  \u00B7  "
        L"molette, W/S, PgPr\u00E9c/PgSuiv : zoom  \u00B7  A/D : glisser  \u00B7  "
        L"F : cadrer la s\u00E9lection  \u00B7  Origine ou Z : tout voir  \u00B7  "
        L"pav\u00E9 num. 1/3/7/5 : face, droite, dessus, isom\u00E9trique");
    Redraw();
}

void MainWindow::LookFrom(double yawDegrees, double pitchDegrees) {
    camera_.SetDirection(yawDegrees * kRadiansPerDegree, pitchDegrees * kRadiansPerDegree);
    ZoomExtents();
}

// What the running command is waiting for, shown on the command line.
std::wstring MainWindow::Prompt() const {
    if (valving_) {
        return L"VANNE Cliquez sur un tuyau, \u00E0 l'endroit de la vanne (Echap pour quitter) :";
    }
    if (linking_) {
        return linkFirst_ ? L"RELIER Cliquez la deuxi\u00E8me pi\u00E8ce (Echap pour quitter) :"
                          : L"RELIER Cliquez la premi\u00E8re pi\u00E8ce, \u00E0 la hauteur de la poutre :";
    }
    if (movingParts_) {
        return moveFrom_ ? L"DEPLACER Bougez la souris puis cliquez pour poser (Maj : vertical, Echap : annuler) :"
                         : L"DEPLACER Cliquez le point de base, sur une pi\u00E8ce :";
    }
    if (movingScan_) {
        return moveFrom_ ? L"SCANMOVE Cliquez o\u00F9 ce point doit aller (pi\u00E8ce, scan ou sol) :"
                         : L"SCANMOVE Cliquez le point du scan \u00E0 d\u00E9placer :";
    }
    if (measuring_) {
        return measureFrom_ ? L"DIST Cliquez le deuxi\u00E8me point (Echap pour quitter) :"
                            : L"DIST Cliquez le premier point, sur le scan ou sur une pi\u00E8ce :";
    }
    if (pickingIsoLine_) {
        return L"PLANTQUICKISO S\u00E9lectionnez une ligne de tuyauterie :";
    }
    if (steelCommand_.Active()) {
        return steelCommand_.Prompt();
    }
    if (equipmentCommand_.Active()) {
        return std::wstring(L"PLANTEQUIPMENTCREATE Indiquez le point d'insertion ou "
                            L"[R\u00E9servoir (T)/Pompe (P)] <") +
               EquipmentName(equipmentCommand_.Kind()) + L"> :";
    }
    if (!pipeCommand_.Active()) {
        return L"";
    }
    if (pipeCommand_.PointCount() == 0) {
        return L"PLANTPIPEADD Indiquez le premier point :";
    }
    // The length of the run being drawn and where it ends, as it moves.
    std::wstring measure;
    const std::optional<Vec3> last = pipeCommand_.LastPoint();
    const std::optional<Vec3> cursor = pipeCommand_.Cursor();
    if (last && cursor) {
        const auto number = [](double value) { return std::to_wstring(std::lround(value)); };
        measure = L" <" + number(Length(*cursor - *last)) + L" mm  vers " + number(cursor->x) +
                  L"," + number(cursor->y) + L"," + number(cursor->z) + L">";
    }
    return L"PLANTPIPEADD Indiquez le point suivant ou [annuler (U)]" + measure + L" :";
}

// Keeps the point being placed under the mouse. Shift moves it vertically.
std::optional<Vec3> MainWindow::PointUnder(int x, int y) {
    const Ray ray = controller_.PixelRay(x, y);
    const double tolerance =
        0.35 * kNozzleSnapPixels * camera_.UnitsPerPixel(controller_.GetViewport().height) /
        std::max(camera_.distance, 1.0);
    std::optional<Vec3> point = scan_.Pick(ray, tolerance);
    if (const std::optional<PickHit> hit = PickScene(scene_, meshes_, ray)) {
        const Vec3 onSolid = ray.origin + ray.direction * hit->distance;
        // The solid when it is in front of the scan.
        if (!point || Length(onSolid - ray.origin) < Length(*point - ray.origin)) {
            point = onSolid;
        }
    }
    return point;
}

void MainWindow::TrackCommandCursor(int x, int y) {
    lastCursor_ = {x, y};
    if (!CommandActive() || !InView(x, y) || ribbon_.Covers(x, y)) {
        return;
    }
    // Redrawn only if the point really moved: it advances by steps, so most
    // movements of the mouse change nothing.
    const unsigned long long before = CommandRevision();
    const Ray ray = controller_.PixelRay(x, y);
    const double tolerance =
        kNozzleSnapPixels * camera_.UnitsPerPixel(controller_.GetViewport().height);
    if (steelCommand_.Active()) {
        const bool vertical = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        // A point of the scan under the cursor wins: steel is drawn on what
        // was measured. Ctrl ignores the scan (the step and ortho are back).
        const bool free = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        std::optional<Vec3> scanned =
            free || vertical || steelCommand_.PicksMember()
                ? std::nullopt
                : scan_.Pick(ray, 0.35 * tolerance / std::max(camera_.distance, 1.0));
        // A part in front of the scan hides it: the point goes on the part
        // (its ends, its line), not on what was scanned behind it.
        // A member under the cursor is taken wherever it is pointed at, not
        // only near its line: half the widest section, seen from there.
        double reach = tolerance;
        if (const std::optional<PickHit> hit = PickScene(scene_, meshes_, ray)) {
            const double distance = hit->distance * Length(ray.direction);
            if (!scanned || distance < Length(*scanned - ray.origin)) {
                scanned.reset();
                if (scene_.Objects()[hit->object].steel) {
                    reach = std::max(reach, 350.0 / std::max(distance, 1.0));
                }
            }
        }
        if (scanned) {
            steelCommand_.SnapCursor(*scanned);
        } else {
            steelCommand_.MoveCursor(ray, scene_, reach, vertical);
        }
        if (CommandRevision() != before) {
            Redraw();
        }
        return;
    }
    if (equipmentCommand_.Active()) {
        equipmentCommand_.MoveCursor(ray);
        if (CommandRevision() != before) {
            Redraw();
        }
        return;
    }

    // A nozzle near the cursor wins over the free position.
    const std::optional<Nozzle> nozzle =
        config_.settings.nozzleSnap ? NearestNozzle(scene_, ray, tolerance) : std::nullopt;
    // Then a point of another line: a branch on it, or going on from its end.
    std::optional<Vec3> onPipe =
        nozzle || (GetKeyState(VK_CONTROL) & 0x8000) != 0
            ? std::nullopt
            : NearestPipePoint(scene_, ray, tolerance, SnapStep());
    // And the line being drawn itself, but for its last run: it can come
    // back on its start (a loop) or on one of its runs (a branch on itself).
    if (!nozzle && (GetKeyState(VK_CONTROL) & 0x8000) == 0 && pipeCommand_.PointCount() >= 3) {
        double miss = tolerance;
        std::optional<Vec3> own;
        NearestOnRoute(pipeCommand_.Points(), pipeCommand_.PointCount() - 2, ray, SnapStep(), own,
                       miss);
        if (own) {
            onPipe = own;
        }
    }
    if (nozzle) {
        pipeCommand_.SnapTo(*nozzle);
    } else if (onPipe) {
        pipeCommand_.SnapPoint(*onPipe);
    } else {
        const bool vertical = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        pipeCommand_.MoveCursor(ray, vertical);
    }
    if (CommandRevision() != before) {
        Redraw();
    }
}

void MainWindow::FinishPipe() {
    const PipeSpec spec = pipeCommand_.Spec();
    wchar_t tag[16];
    swprintf(tag, 16, L"L-%03d", nextLineNumber_);
    std::vector<Vec3> route = pipeCommand_.Finish();
    if (route.size() >= 4 && Length(route.front() - route.back()) < 1.0) {
        // A loop: it starts and ends in the middle of its first run instead,
        // so that the corner where it closes gets its elbow like the others.
        const Vec3 middle = (route[0] + route[1]) * 0.5;
        route.erase(route.begin());
        route.insert(route.begin(), middle);
        route.push_back(middle);
    }
    SceneObject line = MakePipeLine(route, spec, pipeSize_, tag, pipeColor_, scene_);
    if (line.pipe) {
        ConnectToPipes(line, scene_);
        scene_.Add(std::move(line));
        ++nextLineNumber_;
        commandLine_.SetMessage(std::wstring(L"Ligne ") + tag + L" cr\u00E9\u00E9e.");
    }
    Redraw();
}

void MainWindow::Select(std::optional<std::size_t> object) {
    if (selected_ != object || selection_.size() > 1) {
        selected_ = object;
        selection_.clear();
        if (object) {
            selection_.push_back(*object);
        }
        Redraw();
    }
}

void MainWindow::SelectBox(POINT from, POINT to) {
    const Viewport& view = controller_.GetViewport();
    const Mat4 matrix = camera_.ViewProjection(static_cast<double>(view.width) / view.height);
    const double left = std::min(from.x, to.x), right = std::max(from.x, to.x);
    const double top = std::min(from.y, to.y), bottom = std::max(from.y, to.y);
    const bool window = to.x >= from.x;

    selection_.clear();
    const std::size_t count = scene_.Objects().size();
    for (std::size_t index = 0; index < count; ++index) {
        const Mesh& mesh = meshes_.Of(scene_, index);
        bool anyIn = false, allIn = !mesh.vertices.empty();
        for (const MeshVertex& v : mesh.vertices) {
            const double p[4] = {v.x, v.y, v.z, 1.0};
            double clip[4];
            for (int j = 0; j < 4; ++j) {
                clip[j] = p[0] * matrix.m[0][j] + p[1] * matrix.m[1][j] + p[2] * matrix.m[2][j] +
                          p[3] * matrix.m[3][j];
            }
            bool in = false;
            if (clip[3] > 1e-9) {  // in front of the viewer
                const double sx = view.x + (clip[0] / clip[3] * 0.5 + 0.5) * view.width;
                const double sy = view.y + (0.5 - clip[1] / clip[3] * 0.5) * view.height;
                in = sx >= left && sx <= right && sy >= top && sy <= bottom;
            }
            anyIn = anyIn || in;
            allIn = allIn && in;
            if (window ? !allIn : anyIn) {
                break;  // settled
            }
        }
        if (window ? allIn : anyIn) {
            selection_.push_back(index);
        }
    }
    selected_.reset();
    if (!selection_.empty()) {
        selected_ = selection_.front();
    }
    commandLine_.SetMessage(std::to_wstring(selection_.size()) +
                            (selection_.size() > 1 ? L" objets s\u00E9lectionn\u00E9s."
                                                   : L" objet s\u00E9lectionn\u00E9."));
    Redraw();
}

void MainWindow::OnMiddleButtonDown(WPARAM wParam, LPARAM lParam) {
    const bool orbit = (wParam & MK_SHIFT) != 0;
    controller_.BeginDrag(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), orbit);
    SetCapture(hwnd_);
}

void MainWindow::OnMouseWheel(WPARAM wParam, LPARAM lParam) {
    POINT cursor = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};  // screen coordinates
    ScreenToClient(hwnd_, &cursor);
    const double notches = GET_WHEEL_DELTA_WPARAM(wParam) / static_cast<double>(WHEEL_DELTA);
    if (projectManager_.IsOpen() && !loginDialog_.IsOpen() && !projectDialog_.IsOpen() &&
        !profileDialog_.IsOpen()) {
        OnManagerResult(projectManager_.OnWheel(notches));  // scrolls the list
        return;
    }
    if (!InView(cursor.x, cursor.y) || ModalOpen()) {
        return;
    }
    controller_.Zoom(cursor.x, cursor.y, notches);
    Redraw();
}

void MainWindow::Redraw() {
    InvalidateRect(hwnd_, nullptr, FALSE);
}
