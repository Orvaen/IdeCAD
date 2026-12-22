#pragma once

#include <windows.h>

#include <string>

#include "render/ui_canvas.h"

// What the Profile window shows about the signed-in account.
struct Profile {
    std::wstring name;     // "Jean Dupont"
    std::wstring login;
    std::wstring role;
    std::wstring email;    // may be empty
    std::wstring server;   // the Idem Prefa server that knows the account
    std::wstring session;  // until when the session lasts, e.g. "today, 19:42"
};

// The "Profile" window, drawn inside the main window and on top of
// everything: who is signed in, on which server, and until when. The account
// itself is managed on the Idem Prefa site: nothing is edited here.
class ProfileDialog {
public:
    void Open(const Profile& profile);
    void Close() { open_ = false; }
    bool IsOpen() const { return open_; }

    void SetWindowSize(int width, int height) {
        windowWidth_ = width;
        windowHeight_ = height;
    }

    enum class Result { None, Redraw, SignOut, Close };
    Result OnMouseMove(int x, int y);
    Result OnMouseDown(int x, int y);
    Result OnMouseUp(int x, int y);

    void Draw(UiCanvas& canvas) const;

private:
    enum class Target { None, SignOut, Close };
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
    Profile profile_;
    int windowWidth_ = 0;
    int windowHeight_ = 0;
    Target hovered_ = Target::None;
    Target pressed_ = Target::None;
};
