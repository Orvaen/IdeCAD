#include "ui/window_frame.h"

#include <windowsx.h>
#include <dwmapi.h>

namespace {

// Height of the invisible strip at the top of the window that behaves like a
// title bar: drag to move, double-click to maximize, right-click for the menu.
const int kDragStripHeight = 32;

// DWM attributes missing from older SDK headers.
const DWORD kDwmUseImmersiveDarkMode = 20;
const DWORD kDwmBorderColor = 34;          // Windows 11
const COLORREF kDwmNoBorder = 0xFFFFFFFE;  // DWMWA_COLOR_NONE

int ResizeBorderThickness() {
    return GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
}

}  // namespace

void WindowFrame::Attach(HWND hwnd) {
    hwnd_ = hwnd;
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, kDwmUseImmersiveDarkMode, &dark, sizeof(dark));
    Refresh();
    // Forces a WM_NCCALCSIZE so the standard frame is removed right away.
    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void WindowFrame::SetFocused(bool focused) {
    focused_ = focused;
    Refresh();
}

// Windows draws the frame of the window: shadow, rounded corners and, on
// Windows 11, a thin border. A color from config.ini replaces the border
// color; kSystemBorderColor hands the choice back to Windows.
// A maximized window fills the screen and gets no frame at all.
void WindowFrame::Refresh() {
    const bool maximized = Maximized();

    // Windows only draws the frame while it extends into the client area.
    // Maximized, that one-pixel strip would show whatever is behind the window.
    const int inset = maximized ? 0 : 1;
    const MARGINS frame = {inset, inset, inset, inset};
    DwmExtendFrameIntoClientArea(hwnd_, &frame);

    COLORREF color = focused_ ? config_.borderFocused : config_.borderUnfocused;
    if (maximized) {
        color = kDwmNoBorder;
    }
    DwmSetWindowAttribute(hwnd_, kDwmBorderColor, &color, sizeof(color));
}

// Makes the client area cover the whole window, which removes the title bar
// and the standard borders.
LRESULT WindowFrame::OnNcCalcSize(WPARAM wParam, LPARAM lParam) const {
    if (!wParam) {
        return DefWindowProcW(hwnd_, WM_NCCALCSIZE, wParam, lParam);
    }
    // A maximized window is positioned slightly beyond the screen edges to
    // hide its borders. Without borders, clamp it to the monitor work area.
    if (Maximized()) {
        MONITORINFO monitor = {};
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &monitor)) {
            reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0] = monitor.rcWork;
        }
    }
    return 0;
}

// Without a real frame, the window itself says which areas resize and move it.
LRESULT WindowFrame::OnNcHitTest(LPARAM lParam) const {
    const POINT cursor = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    RECT window;
    if (!GetWindowRect(hwnd_, &window)) {
        return HTNOWHERE;
    }

    if (!Maximized()) {
        const int border = ResizeBorderThickness();
        const bool left   = cursor.x <  window.left   + border;
        const bool right  = cursor.x >= window.right  - border;
        const bool top    = cursor.y <  window.top    + border;
        const bool bottom = cursor.y >= window.bottom - border;

        if (top && left)     return HTTOPLEFT;
        if (top && right)    return HTTOPRIGHT;
        if (bottom && left)  return HTBOTTOMLEFT;
        if (bottom && right) return HTBOTTOMRIGHT;
        if (left)            return HTLEFT;
        if (right)           return HTRIGHT;
        if (top)             return HTTOP;
        if (bottom)          return HTBOTTOM;
    }

    if (cursor.y < window.top + kDragStripHeight) {
        return HTCAPTION;
    }
    return HTCLIENT;
}

bool WindowFrame::Maximized() const {
    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(placement);
    return GetWindowPlacement(hwnd_, &placement) && placement.showCmd == SW_MAXIMIZE;
}
