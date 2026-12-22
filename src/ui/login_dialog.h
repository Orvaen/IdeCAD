#pragma once

#include <windows.h>

#include <string>

#include "render/ui_canvas.h"

// The "Sign in" window, drawn inside the main window and over everything
// below the title bar: IdeCAD is used with an Idem account, so nothing of the
// model shows until the server has accepted one. It asks for no password:
// its button opens the sign-in page of the Idem Prefa site in the browser.
// It cannot be dismissed, only answered or left by quitting the application.
class LoginDialog {
public:
    // "notice" says why the window is there again ("You are signed out.").
    void Open(const std::wstring& notice = L"");
    void Close();
    bool IsOpen() const { return open_; }

    // The address of the server, shown at the bottom of the window.
    void SetServer(const std::wstring& server) { server_ = server; }
    // Asking the server about the session kept from the last run: nothing to
    // click meanwhile, except Exit.
    void SetChecking();
    // The browser is open on the sign-in page: the button becomes "Cancel".
    void SetWaiting();
    bool Waiting() const { return state_ == State::Waiting; }
    // Back to the "Sign In" button, with what went wrong (or nothing).
    void SetError(const std::wstring& error);

    void SetWindowSize(int width, int height) {
        windowWidth_ = width;
        windowHeight_ = height;
    }

    enum class Result { None, Redraw, SignIn, Cancel, Exit };
    Result OnMouseMove(int x, int y);
    Result OnMouseDown(int x, int y);
    Result OnMouseUp(int x, int y);
    Result OnKey(WPARAM key);  // Enter signs in, Esc cancels the wait

    void Draw(UiCanvas& canvas) const;

private:
    enum class State { Idle, Checking, Waiting };
    enum class Target { None, Primary, Exit };
    struct Rect {
        float left = 0, top = 0, right = 0, bottom = 0;
        bool Contains(int x, int y) const {
            return x >= left && x < right && y >= top && y < bottom;
        }
    };

    Rect Panel() const;
    Rect ButtonRect(Target target) const;
    Target HitTest(int x, int y) const;

    bool open_ = false;
    State state_ = State::Idle;
    std::wstring message_;  // a notice or an error, under the explanation
    bool messageIsError_ = false;
    std::wstring server_;
    int windowWidth_ = 0;
    int windowHeight_ = 0;
    Target hovered_ = Target::None;
    Target pressed_ = Target::None;
};
