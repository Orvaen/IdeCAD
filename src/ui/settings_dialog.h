#pragma once

#include "core/config.h"
#include "render/ui_canvas.h"

// The "Options" window, drawn inside the main window and on top of
// everything: switches and values for the settings, then OK and Cancel.
// It works on a copy of the settings; nothing changes until OK.
class SettingsDialog {
public:
    void Open(const Settings& current) {
        values_ = current;
        open_ = true;
        hovered_ = pressed_ = Target();
    }
    void Close() { open_ = false; }
    bool IsOpen() const { return open_; }
    const Settings& Values() const { return values_; }

    void SetWindowSize(int width, int height) {
        windowWidth_ = width;
        windowHeight_ = height;
    }

    enum class Result { None, Redraw, Accepted, Cancelled };
    Result OnMouseMove(int x, int y);
    Result OnMouseDown(int x, int y);
    Result OnMouseUp(int x, int y);

    void Draw(UiCanvas& canvas) const;

private:
    // Something that can be clicked: the switch or the -/+ of a row, a button.
    struct Target {
        enum class Kind { None, Toggle, Minus, Plus, Ok, Cancel } kind = Kind::None;
        int row = 0;
        bool operator==(const Target& other) const {
            return kind == other.kind && row == other.row;
        }
    };
    struct Rect {
        float left = 0, top = 0, right = 0, bottom = 0;
        bool Contains(int x, int y) const {
            return x >= left && x < right && y >= top && y < bottom;
        }
    };

    Rect Panel() const;
    Rect RowRect(int row) const;
    Rect ControlRect(int row, Target::Kind kind) const;
    Rect ButtonRect(Target::Kind kind) const;
    Target HitTest(int x, int y) const;
    void Activate(const Target& target);

    bool open_ = false;
    Settings values_;
    int windowWidth_ = 0;
    int windowHeight_ = 0;
    Target hovered_;
    Target pressed_;
};
