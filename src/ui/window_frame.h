#pragma once

#include <windows.h>

#include "core/config.h"

// A window without title bar or visible borders that still behaves like a
// normal one: system animations, snapping, resizing by the edges, shadow.
class WindowFrame {
public:
    // The caption and sizing-frame styles are kept even though neither is
    // drawn: Windows only animates and snaps windows that have them.
    static constexpr DWORD kStyle =
        WS_POPUP | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;

    explicit WindowFrame(const AppConfig& config) : config_(config) {}

    // Call once from WM_CREATE.
    void Attach(HWND hwnd);
    // Call when the window gains or loses the focus (WM_ACTIVATE).
    void SetFocused(bool focused);
    // Call when the window is maximized or restored (WM_SIZE).
    void Refresh();

    bool Focused() const { return focused_; }
    bool Maximized() const;

    LRESULT OnNcCalcSize(WPARAM wParam, LPARAM lParam) const;
    LRESULT OnNcHitTest(LPARAM lParam) const;

private:

    const AppConfig& config_;
    HWND hwnd_ = nullptr;
    bool focused_ = false;
};
