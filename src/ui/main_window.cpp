#include "ui/main_window.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <utility>

#include "geometry/bounds.h"
#include "geometry/picking.h"
#include "geometry/snapping.h"
#include "io/model_file.h"
#include "model/demo_scene.h"
#include "commands/point_input.h"
#include "model/bill_of_material.h"
#include "model/pipe_catalog.h"
#include "model/pipe_route.h"
#include "ui/iso_sheet.h"

namespace {

const wchar_t kWindowClass[] = L"IdeCADMainWindow";
const int kIconResourceId = 1;  // see res/app.rc

// The top edge of the window stays a resize border over the buttons, but
// only on this many pixels so the buttons remain easy to click.
const int kResizeEdgeOverButtons = 2;

// Color of the pipe lines drawn by the user.
const COLORREF kPipeColor = RGB(0xA3, 0x94, 0xD6);

// The cursor snaps to a nozzle when it is closer than this, in pixels.
const double kNozzleSnapPixels = 14.0;

// Undocumented messages that make Windows draw its themed title bar.
const UINT kNcUahDrawCaption = 0x00AE;
const UINT kNcUahDrawFrame = 0x00AF;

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
    // The project of the last session comes back; without one, the demo stays.
    if (!config_.lastProject.empty() && LoadProjectFile(config_.lastProject)) {
        fitPending_ = true;
    }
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
            PostQuitMessage(0);
            return 0;

        // --- Frame ---
        case WM_ACTIVATE:
            frame_.SetFocused(LOWORD(wParam) != WA_INACTIVE);
            if (LOWORD(wParam) == WA_INACTIVE && ribbon_.CloseList()) {
                Redraw();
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
            // As in AutoCAD, the right button means Enter.
            if (!ModalOpen() && InView(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam))) {
                OnEnter();
            }
            return 0;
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
            if (ribbon_.OnMouseLeave()) {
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
    return renderer_.Initialize(hwnd_);
}

void MainWindow::OnSize(WPARAM kind, int width, int height) {
    frame_.Refresh();  // maximized <-> restored
    if (kind == SIZE_MINIMIZED || width <= 0 || height <= 0) {
        return;
    }
    renderer_.Resize(static_cast<UINT>(width), static_cast<UINT>(height));
    // The 3D view sits between the ribbon and the command line.
    const int viewHeight = std::max(1, height - Ribbon::kHeight - CommandLine::kHeight);
    controller_.SetViewport({0, Ribbon::kHeight, width, viewHeight});
    buttons_.SetWindowWidth(width);
    settings_.SetWindowSize(width, height);
    projectDialog_.SetWindowSize(width, height);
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

    const std::optional<SceneObject> preview = equipmentCommand_.Active()
        ? equipmentCommand_.Preview(config_.selection)
        : pipeCommand_.Preview(config_.selection);
    renderer_.Render(
        {camera_, scene_, meshes_, selected_, preview ? &*preview : nullptr,
         pipeCommand_.Revision() + equipmentCommand_.Revision(), controller_.GetViewport()},
        config_, [&](UiCanvas& canvas) {
            if (isoSheet_) {
                const Viewport& view = controller_.GetViewport();
                DrawIsoSheet(canvas, *isoSheet_, static_cast<float>(view.x),
                             static_cast<float>(view.y), static_cast<float>(view.x + view.width),
                             static_cast<float>(view.y + view.height));
            }
            ribbon_.Draw(canvas, client.right, Title());
            buttons_.Draw(canvas, frame_.Focused(), frame_.Maximized());
            commandLine_.Draw(canvas, 0.0f, height - CommandLine::kHeight, width, Prompt());
            settings_.Draw(canvas);
            projectDialog_.Draw(canvas);
        });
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
    return frame_.OnNcHitTest(lParam);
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
    if (projectDialog_.IsOpen()) {
        OnProjectResult(projectDialog_.OnMouseMove(x, y));
        return;
    }
    if (settings_.IsOpen()) {
        OnSettingsResult(settings_.OnMouseMove(x, y));
        return;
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
    if (projectDialog_.IsOpen()) {
        OnProjectResult(projectDialog_.OnMouseDown(x, y));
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
    if (!InView(x, y) || isoSheet_) {
        return;  // the drawing covers the view: nothing to click behind it
    }
    if (CommandActive()) {
        commandLine_.Clear();  // the click answers the command: typed text is dropped
    }
    if (pickingIsoLine_) {
        const std::optional<std::size_t> picked =
            PickObject(scene_, meshes_, controller_.PixelRay(x, y));
        if (picked && scene_.Objects()[*picked].pipe) {
            Select(picked);
            ShowIso();
        } else {
            commandLine_.SetMessage(L"That is not a pipe line. Select a pipe line:");
            Redraw();
        }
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
    Select(PickObject(scene_, meshes_, controller_.PixelRay(x, y)));
}

void MainWindow::OnLeftUp(int x, int y) {
    if (projectDialog_.IsOpen()) {
        OnProjectResult(projectDialog_.OnMouseUp(x, y));
        return;
    }
    if (settings_.IsOpen()) {
        OnSettingsResult(settings_.OnMouseUp(x, y));
        return;
    }
    if (!controller_.Dragging() && GetCapture() == hwnd_) {
        ReleaseCapture();
    }
    const RibbonAction action = ribbon_.OnMouseUp(x, y);
    Redraw();
    if (action.command == L"PIPESIZE") {
        const PipeSize& size = PipeSizes()[static_cast<std::size_t>(action.choice)];
        pipeCommand_.SetSpec(ToSpec(size));
        pipeSize_ = size.name;
        commandLine_.SetMessage(std::wstring(L"Pipe size: ") + size.name);
    } else if (!action.command.empty()) {
        commandLine_.Clear();  // a button replaces whatever was being typed
        RunCommand(action.command);
    }
}

// Keys that are not text. Returns true when the key was used.
bool MainWindow::OnKeyDown(WPARAM key) {
    if (projectDialog_.IsOpen()) {
        OnProjectResult(projectDialog_.OnKey(key));  // Tab, Enter, Esc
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
            } else if (isoSheet_) {
                isoSheet_.reset();
            } else if (!commandLine_.Empty()) {
                commandLine_.Clear();
            } else if (CommandActive()) {
                pickingIsoLine_ = false;
                pipeCommand_.Cancel();
                equipmentCommand_.Cancel();
                commandLine_.SetMessage(L"*Cancel*");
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
            config_.settings.ortho = pipeCommand_.Ortho();
            commandLine_.SetMessage(pipeCommand_.Ortho() ? L"<Ortho on>" : L"<Ortho off>");
            TrackCommandCursor(lastCursor_.x, lastCursor_.y);
            Redraw();
            return true;
        case VK_SHIFT:
            TrackCommandCursor(lastCursor_.x, lastCursor_.y);  // switch to vertical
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
    if (projectDialog_.IsOpen()) {
        OnProjectResult(projectDialog_.OnChar(character));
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
                if (!pipeCommand_.Active() && !equipmentCommand_.Active()) {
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
    if (isoSheet_ || pickingIsoLine_) {
        return;
    }
    if (pipeCommand_.Active()) {
        if (letter == L'U') {
            commandLine_.Clear();
            RunCommand(L"U");  // takes back the last point
        }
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
        case L'Z': RunCommand(L"ZOOM"); break;
        case L'L': RunCommand(L"LIST"); break;
        default: break;
    }
}

void MainWindow::OnEnter() {
    if (!commandLine_.Empty()) {
        RunCommand(commandLine_.Take());
    } else if (equipmentCommand_.Active() || pickingIsoLine_) {
        // Enter without a point gives up, as in AutoCAD.
        pickingIsoLine_ = false;
        equipmentCommand_.Cancel();
        commandLine_.SetMessage(L"*Cancel*");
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

    // Inside the pipe command, what is typed is an option of that command.
    if (pipeCommand_.Active()) {
        commandLine_.SetMessage(L"");
        if (name == L"U" || name == L"UNDO") {
            pipeCommand_.RemoveLastPoint();
        } else if (!EnterPoint(name)) {
            commandLine_.SetMessage(L"Point or option keyword required: \"" + name +
                                    L"\" ignored.");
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
            commandLine_.SetMessage(L"Point or option keyword required.");
        }
        TrackCommandCursor(lastCursor_.x, lastCursor_.y);
        Redraw();
        return;
    }

    commandLine_.SetMessage(L"");
    pickingIsoLine_ = false;
    isoSheet_.reset();  // any command goes back to the model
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
        commandLine_.SetMessage(L"Unknown command \"" + name + L"\".");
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

// LIST: what the selected object is, in figures.
void MainWindow::ListSelection() {
    if (!selected_) {
        commandLine_.SetMessage(L"Select an object first, then LIST.");
        Redraw();
        return;
    }
    const SceneObject& object = scene_.Objects()[*selected_];
    if (!object.pipe) {
        commandLine_.SetMessage(L"Equipment, " + std::to_wstring(object.nozzles.size()) +
                                L" nozzle(s).");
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
    commandLine_.SetMessage(L"Line " + line.tag + L"   " + line.size + L"   centerline " +
                            std::to_wstring(std::lround(centerline)) + L" mm   pipe to cut " +
                            std::to_wstring(std::lround(cut)) + L" mm   " +
                            std::to_wstring(elbows) + L" elbow(s)");
    Redraw();
}

// Puts the settings to work. Called at start and after the Options window.
void MainWindow::ApplySettings() {
    const Settings& settings = config_.settings;
    SnapStep() = settings.snapStep;
    pipeCommand_.SetOrtho(settings.ortho);
    pipeCommand_.SetElevation(settings.elevation);
    renderer_.SetAntialiasing(settings.antialiasing);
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
                                        ? L"Options saved."
                                        : L"Options applied, but config.ini could not be written.");
            break;
        case SettingsDialog::Result::Cancelled:
            settings_.Close();
            break;
        default:
            break;
    }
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
    pipeCommand_.Cancel();
    equipmentCommand_.Cancel();
    pickingIsoLine_ = false;
    isoSheet_.reset();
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
        config_.lastProject = project_->File();
        SaveLastProject(config_);
    }
}

bool MainWindow::ConfirmDiscard() {
    if (!Modified()) {
        return true;
    }
    const int answer = MessageBoxW(hwnd_, L"Save changes to the model?", config_.title.c_str(),
                                   MB_YESNOCANCEL | MB_ICONQUESTION);
    if (answer == IDYES) {
        // Without a project, this opens Project Setup: what was asked waits.
        return SaveProject();
    }
    return answer == IDNO;
}

void MainWindow::NewProject() {
    if (!ConfirmDiscard()) {
        return;
    }
    keepModel_ = false;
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
        commandLine_.SetMessage(L"This project could not be opened: " + file);
        return;
    }
    RememberProject();
    ZoomExtents();
    commandLine_.SetMessage(L"Project " + project_->name + L" opened.");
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
    return true;
}

bool MainWindow::SaveProject() {
    if (!project_) {
        keepModel_ = true;
        projectDialog_.Open(DocumentsFolder());
        commandLine_.SetMessage(L"Create a project to save the model in.");
        return false;
    }
    // Written beside the model first, then put in its place: a failure in
    // the middle leaves the previous model intact.
    const std::wstring file = project_->ModelFile();
    const std::wstring temporary = file + L".tmp";
    if (!SaveModel(temporary, scene_) ||
        !MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temporary.c_str());
        commandLine_.SetMessage(L"The model could not be written: " + file);
        return false;
    }
    savedRevision_ = scene_.Revision();
    commandLine_.SetMessage(L"Saved: " + file);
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
                AskFolder(hwnd_, L"Select the directory where the project folder is created");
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
            project_ = created;
            if (!keepModel_) {
                scene_ = Scene();  // a new project starts empty
                ResetModelState();
            }
            RememberProject();
            if (SaveProject()) {
                commandLine_.SetMessage(L"Project " + created.name + L" created in " +
                                        created.folder);
            }
            break;
        }
        default:
            break;
    }
    Redraw();
}

// Shows the isometric drawing of the selected pipe line over the view.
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
            commandLine_.SetMessage(L"There is no pipe line in the model yet.");
            Redraw();
            return;
        }
        if (lines > 1) {
            selected_.reset();
            pickingIsoLine_ = true;
            Redraw();
            return;
        }
        selected_ = onlyLine;
    }
    isoSheet_ = objects[*selected_].pipe;
    commandLine_.SetMessage(L"");
    Redraw();
}

void MainWindow::EraseSelection() {
    if (!selected_) {
        commandLine_.SetMessage(L"Select an object first, then ERASE.");
        Redraw();
        return;
    }
    scene_.Remove(*selected_);
    selected_.reset();
    commandLine_.SetMessage(L"1 found, 1 erased");
    Redraw();
}

void MainWindow::ZoomExtents() {
    Vec3 center;
    double radius = 0.0;
    if (SceneBounds(scene_, meshes_, center, radius)) {
        const Viewport& view = controller_.GetViewport();
        camera_.Fit(center, radius, static_cast<double>(view.width) / view.height);
    }
    Redraw();
}

void MainWindow::LookFrom(double yawDegrees, double pitchDegrees) {
    camera_.SetDirection(yawDegrees * kRadiansPerDegree, pitchDegrees * kRadiansPerDegree);
    ZoomExtents();
}

// What the running command is waiting for, shown on the command line.
std::wstring MainWindow::Prompt() const {
    if (isoSheet_) {
        return L"Isometric of line " + isoSheet_->tag + L" - press Esc to go back to the model";
    }
    if (pickingIsoLine_) {
        return L"PLANTQUICKISO Select a pipe line:";
    }
    if (equipmentCommand_.Active()) {
        return std::wstring(L"PLANTEQUIPMENTCREATE Specify insertion point or [Tank/Pump] <") +
               EquipmentName(equipmentCommand_.Kind()) + L">:";
    }
    if (!pipeCommand_.Active()) {
        return L"";
    }
    if (pipeCommand_.PointCount() == 0) {
        return L"PLANTPIPEADD Specify start point:";
    }
    // The length of the run being drawn and where it ends, as it moves.
    std::wstring measure;
    const std::optional<Vec3> last = pipeCommand_.LastPoint();
    const std::optional<Vec3> cursor = pipeCommand_.Cursor();
    if (last && cursor) {
        const auto number = [](double value) { return std::to_wstring(std::lround(value)); };
        measure = L" <" + number(Length(*cursor - *last)) + L" mm  to " + number(cursor->x) +
                  L"," + number(cursor->y) + L"," + number(cursor->z) + L">";
    }
    return L"PLANTPIPEADD Specify next point or [Undo]" + measure + L":";
}

// Keeps the point being placed under the mouse. Shift moves it vertically.
void MainWindow::TrackCommandCursor(int x, int y) {
    lastCursor_ = {x, y};
    if (!CommandActive() || !InView(x, y) || ribbon_.Covers(x, y)) {
        return;
    }
    // Redrawn only if the point really moved: it advances by steps, so most
    // movements of the mouse change nothing.
    const unsigned long long before = pipeCommand_.Revision() + equipmentCommand_.Revision();
    const Ray ray = controller_.PixelRay(x, y);
    if (equipmentCommand_.Active()) {
        equipmentCommand_.MoveCursor(ray);
        if (equipmentCommand_.Revision() != before - pipeCommand_.Revision()) {
            Redraw();
        }
        return;
    }

    // A nozzle near the cursor wins over the free position.
    const double tolerance =
        kNozzleSnapPixels * camera_.UnitsPerPixel(controller_.GetViewport().height);
    const std::optional<Nozzle> nozzle =
        config_.settings.nozzleSnap ? NearestNozzle(scene_, ray, tolerance) : std::nullopt;
    if (nozzle) {
        pipeCommand_.SnapTo(*nozzle);
    } else {
        const bool vertical = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        pipeCommand_.MoveCursor(ray, vertical);
    }
    if (pipeCommand_.Revision() + equipmentCommand_.Revision() != before) {
        Redraw();
    }
}

void MainWindow::FinishPipe() {
    const PipeSpec spec = pipeCommand_.Spec();
    wchar_t tag[16];
    swprintf(tag, 16, L"L-%03d", nextLineNumber_);
    SceneObject line = MakePipeLine(pipeCommand_.Finish(), spec, pipeSize_, tag, kPipeColor, scene_);
    if (line.pipe) {
        scene_.Add(std::move(line));
        ++nextLineNumber_;
        commandLine_.SetMessage(std::wstring(L"Line ") + tag + L" created.");
    }
    Redraw();
}

void MainWindow::Select(std::optional<std::size_t> object) {
    if (selected_ != object) {
        selected_ = object;
        Redraw();
    }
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
    if (!InView(cursor.x, cursor.y) || ModalOpen() || isoSheet_) {
        return;
    }
    controller_.Zoom(cursor.x, cursor.y, notches);
    Redraw();
}

void MainWindow::Redraw() {
    InvalidateRect(hwnd_, nullptr, FALSE);
}
