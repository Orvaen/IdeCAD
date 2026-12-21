#pragma once

#include <windows.h>

#include "render/ui_canvas.h"

enum class CaptionButton { None, Minimize, Maximize, Close };

// The three window buttons in the top-right corner (minimize, maximize or
// restore, close), with the look and size of Windows 11.
// Positions are pixels in the window.
class CaptionButtons {
public:
    static constexpr int kButtonWidth = 46;
    static constexpr int kButtonHeight = 32;

    void SetWindowWidth(int width) { windowWidth_ = width; }
    int WindowWidth() const { return windowWidth_; }

    CaptionButton HitTest(int x, int y) const;

    // Both return true when the state changed and the window must be redrawn.
    bool SetHovered(CaptionButton button);
    bool SetPressed(CaptionButton button);
    CaptionButton Pressed() const { return pressed_; }

    void Draw(UiCanvas& canvas, bool focused, bool maximized) const;

    // Windows identifies the parts of a window frame with "hit-test codes".
    // Answering HTMAXBUTTON is what makes Windows 11 show its snap layouts
    // when the cursor rests on the maximize button.
    static LRESULT ToHitCode(CaptionButton button);
    static CaptionButton FromHitCode(WPARAM hitCode);

private:
    int LeftOf(CaptionButton button) const;

    int windowWidth_ = 0;
    CaptionButton hovered_ = CaptionButton::None;
    CaptionButton pressed_ = CaptionButton::None;
};
