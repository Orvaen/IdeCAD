#include "ui/caption_buttons.h"

#include <initializer_list>

#include "ui/theme.h"

namespace {

// Size of the glyphs, centered in the button: the one of Windows 11.
const float kGlyphSize = 10.0f;

// Their places in "Segoe Fluent Icons" (ChromeMinimize, ChromeMaximize,
// ChromeRestore, ChromeClose).
const wchar_t kGlyphMinimize[] = L"\uE921";
const wchar_t kGlyphMaximize[] = L"\uE922";
const wchar_t kGlyphRestore[] = L"\uE923";
const wchar_t kGlyphClose[] = L"\uE8BB";

const COLORREF& kGlyphFocused = theme::kText;
const COLORREF& kGlyphUnfocused = theme::kTextDim;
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

        // The glyphs Windows 11 itself draws in its title bars (rounded
        // corners), taken from its pictogram font.
        const COLORREF color = (focused || highlighted) ? kGlyphFocused : kGlyphUnfocused;
        const wchar_t* glyph = kGlyphClose;
        if (button == CaptionButton::Minimize) {
            glyph = kGlyphMinimize;
        } else if (button == CaptionButton::Maximize) {
            glyph = maximized ? kGlyphRestore : kGlyphMaximize;
        }
        TextStyle style;
        style.icons = true;
        style.size = kGlyphSize;
        style.horizontal = TextStyle::Align::Center;
        canvas.Text(glyph, left, 0.0f, left + kButtonWidth, kButtonHeight, color, style);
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
