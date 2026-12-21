#include "ui/caption_buttons.h"

#include <initializer_list>

#include "ui/theme.h"

namespace {

// Glyphs are drawn in a square of this many pixels, centered in the button.
const int kGlyphSize = 10;

const COLORREF kGlyphFocused = RGB(0xFF, 0xFF, 0xFF);
const COLORREF kGlyphUnfocused = RGB(0x8B, 0x8B, 0x8B);
const COLORREF kCloseHover = RGB(0xC4, 0x2B, 0x1C);
const COLORREF kClosePressed = RGB(0xA6, 0x27, 0x1B);

}  // namespace

// From the right edge: close, maximize, minimize.
int CaptionButtons::LeftOf(CaptionButton button) const {
    switch (button) {
        case CaptionButton::Close:    return windowWidth_ - kButtonWidth;
        case CaptionButton::Maximize: return windowWidth_ - 2 * kButtonWidth;
        default:                      return windowWidth_ - 3 * kButtonWidth;
    }
}

CaptionButton CaptionButtons::HitTest(int x, int y) const {
    if (y < 0 || y >= kButtonHeight || x >= windowWidth_) {
        return CaptionButton::None;
    }
    for (const CaptionButton button :
         {CaptionButton::Close, CaptionButton::Maximize, CaptionButton::Minimize}) {
        if (x >= LeftOf(button)) {
            return button;
        }
    }
    return CaptionButton::None;
}

bool CaptionButtons::SetHovered(CaptionButton button) {
    const bool changed = hovered_ != button;
    hovered_ = button;
    return changed;
}

bool CaptionButtons::SetPressed(CaptionButton button) {
    const bool changed = pressed_ != button;
    pressed_ = button;
    return changed;
}

void CaptionButtons::Draw(UiCanvas& canvas, bool focused, bool maximized) const {
    for (const CaptionButton button :
         {CaptionButton::Minimize, CaptionButton::Maximize, CaptionButton::Close}) {
        const float left = static_cast<float>(LeftOf(button));
        const bool pressed = pressed_ == button;
        const bool highlighted = hovered_ == button || pressed;
        if (highlighted) {
            COLORREF fill = pressed ? theme::kPressed : theme::kHover;
            if (button == CaptionButton::Close) {
                fill = pressed ? kClosePressed : kCloseHover;
            }
            canvas.FillRect(left, 0.0f, left + kButtonWidth, kButtonHeight, fill);
        }

        const COLORREF color = (focused || highlighted) ? kGlyphFocused : kGlyphUnfocused;
        const float x = left + (kButtonWidth - kGlyphSize) / 2;
        const float y = (kButtonHeight - kGlyphSize) / 2;

        switch (button) {
            case CaptionButton::Minimize:
                canvas.Line(x, y + 5.5f, x + kGlyphSize, y + 5.5f, color);
                break;
            case CaptionButton::Maximize:
                if (maximized) {
                    // "Restore": a square in front, the corner of another behind.
                    canvas.StrokeRect(x, y + 2, x + 8, y + 10, color);
                    canvas.Line(x + 2, y + 0.5f, x + 10, y + 0.5f, color);
                    canvas.Line(x + 9.5f, y, x + 9.5f, y + 8, color);
                    canvas.Line(x + 2.5f, y, x + 2.5f, y + 2, color);
                    canvas.Line(x + 8, y + 7.5f, x + 10, y + 7.5f, color);
                } else {
                    canvas.StrokeRect(x, y, x + kGlyphSize, y + kGlyphSize, color);
                }
                break;
            case CaptionButton::Close:
                canvas.Line(x, y, x + kGlyphSize, y + kGlyphSize, color);
                canvas.Line(x + kGlyphSize, y, x, y + kGlyphSize, color);
                break;
            default:
                break;
        }
    }
}

LRESULT CaptionButtons::ToHitCode(CaptionButton button) {
    switch (button) {
        case CaptionButton::Minimize: return HTMINBUTTON;
        case CaptionButton::Maximize: return HTMAXBUTTON;
        case CaptionButton::Close:    return HTCLOSE;
        default:                      return HTNOWHERE;
    }
}

CaptionButton CaptionButtons::FromHitCode(WPARAM hitCode) {
    switch (hitCode) {
        case HTMINBUTTON: return CaptionButton::Minimize;
        case HTMAXBUTTON: return CaptionButton::Maximize;
        case HTCLOSE:     return CaptionButton::Close;
        default:          return CaptionButton::None;
    }
}
