#pragma once

#include <string>

#include "render/ui_canvas.h"

// The account, in the top-right corner of the title bar, left of the window
// buttons. Signed out, it is a "Sign in" button. Signed in, it shows who is
// there, and a click opens a small menu: "Profile" and "Sign out".
// Positions are pixels in the window.
class AccountButton {
public:
    void SetWindowWidth(int width) { windowWidth_ = width; }
    // An empty name means that nobody is signed in.
    void SetUser(const std::wstring& name, const std::wstring& role);

    // True over the button itself: this part of the title bar takes clicks
    // instead of moving the window.
    bool OnButton(int x, int y) const;
    // True where the account handles the mouse: the button, or its open menu.
    bool Covers(int x, int y) const;
    bool MenuOpen() const { return menuOpen_; }
    // Returns true when the menu was open.
    bool CloseMenu();

    // The "On..." functions return true when the look changed.
    bool OnMouseMove(int x, int y);
    bool OnMouseLeave();
    void OnMouseDown(int x, int y);
    enum class Action { None, SignIn, Profile, SignOut };
    Action OnMouseUp(int x, int y);
    // True between a press on the account and its release.
    bool Pressed() const { return pressed_ != Target::None || swallowRelease_; }

    void Draw(UiCanvas& canvas) const;

private:
    enum class Target { None, Button, Profile, SignOut };
    struct Rect {
        float left = 0, top = 0, right = 0, bottom = 0;
        bool Contains(int x, int y) const {
            return x >= left && x < right && y >= top && y < bottom;
        }
    };

    bool SignedIn() const { return !name_.empty(); }
    Rect ButtonRect() const;
    Rect MenuRect() const;
    // An item of the menu: Target::Profile or Target::SignOut.
    Rect ItemRect(Target item) const;
    Target HitTest(int x, int y) const;

    int windowWidth_ = 0;
    std::wstring name_;
    std::wstring role_;
    bool menuOpen_ = false;
    Target hovered_ = Target::None;
    Target pressed_ = Target::None;
    // A press that only closed the menu: its release does nothing either.
    bool swallowRelease_ = false;
    // Width of the label, measured when drawing: the hit-test needs it.
    mutable float labelWidth_ = 48.0f;
};
