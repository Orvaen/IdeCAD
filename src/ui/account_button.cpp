#include "ui/account_button.h"

#include <algorithm>
#include <initializer_list>

#include "ui/caption_buttons.h"
#include "ui/ribbon.h"
#include "ui/theme.h"

namespace {

const float kHeight = 24.0f;
const float kGap = 8.0f;          // between the button and the window buttons
const float kPadding = 10.0f;     // inside the button, on each side
const float kIconWidth = 20.0f;   // the person, before the name
const float kChevronWidth = 16.0f;
const float kMaxLabel = 220.0f;

const float kMenuWidth = 220.0f;
const float kMenuHeaderHeight = 50.0f;
const float kMenuItemHeight = 30.0f;
const float kMenuPadding = 4.0f;

// Glyphs of "Segoe Fluent Icons": Contact, ChevronDown, SignOut.
const wchar_t kGlyphPerson[] = L"\uE77B";
const wchar_t kGlyphChevron[] = L"\uE70D";
const wchar_t kGlyphSignOut[] = L"\uF3B1";

const wchar_t kSignIn[] = L"Se connecter";

TextStyle LabelStyle() {
    TextStyle style;
    style.size = 12.0f;
    return style;
}

}  // namespace

void AccountButton::SetUser(const std::wstring& name, const std::wstring& role) {
    name_ = name;
    role_ = role;
    menuOpen_ = false;
    pressed_ = Target::None;
}

AccountButton::Rect AccountButton::ButtonRect() const {
    const float right =
        static_cast<float>(windowWidth_ - 3 * CaptionButtons::kButtonWidth) - kGap;
    const float width = kPadding + kIconWidth + labelWidth_ +
                        (SignedIn() ? kChevronWidth : 0.0f) + kPadding;
    const float top = (Ribbon::kTitleHeight - kHeight) / 2.0f;
    return {right - width, top, right, top + kHeight};
}

// Under the button, its right edge on the button's.
AccountButton::Rect AccountButton::MenuRect() const {
    const Rect button = ButtonRect();
    const float top = static_cast<float>(Ribbon::kTitleHeight);
    return {button.right - kMenuWidth, top, button.right,
            top + kMenuHeaderHeight + 2 * kMenuItemHeight + 2 * kMenuPadding + 1.0f};
}

// The items are stacked at the bottom of the menu: Profile, then Sign out.
AccountButton::Rect AccountButton::ItemRect(Target item) const {
    const Rect menu = MenuRect();
    const float bottom =
        menu.bottom - kMenuPadding - (item == Target::Profile ? kMenuItemHeight : 0.0f);
    return {menu.left + kMenuPadding, bottom - kMenuItemHeight, menu.right - kMenuPadding, bottom};
}

AccountButton::Target AccountButton::HitTest(int x, int y) const {
    if (ButtonRect().Contains(x, y)) {
        return Target::Button;
    }
    for (const Target item : {Target::Profile, Target::SignOut}) {
        if (menuOpen_ && ItemRect(item).Contains(x, y)) {
            return item;
        }
    }
    return Target::None;
}

bool AccountButton::OnButton(int x, int y) const {
    return ButtonRect().Contains(x, y);
}

bool AccountButton::Covers(int x, int y) const {
    return ButtonRect().Contains(x, y) || (menuOpen_ && MenuRect().Contains(x, y));
}

bool AccountButton::CloseMenu() {
    const bool wasOpen = menuOpen_;
    menuOpen_ = false;
    return wasOpen;
}

bool AccountButton::OnMouseMove(int x, int y) {
    const Target target = HitTest(x, y);
    if (target == hovered_) {
        return false;
    }
    hovered_ = target;
    return true;
}

bool AccountButton::OnMouseLeave() {
    const bool changed = hovered_ != Target::None;
    hovered_ = Target::None;
    return changed;
}

void AccountButton::OnMouseDown(int x, int y) {
    pressed_ = HitTest(x, y);
    swallowRelease_ = false;
    if (menuOpen_ && !Covers(x, y)) {
        // A click elsewhere only closes the menu.
        menuOpen_ = false;
        swallowRelease_ = true;
    }
}

AccountButton::Action AccountButton::OnMouseUp(int x, int y) {
    const Target target = HitTest(x, y);
    const bool clicked = target != Target::None && target == pressed_;
    pressed_ = Target::None;
    swallowRelease_ = false;
    if (!clicked) {
        return Action::None;
    }
    if (target == Target::Profile || target == Target::SignOut) {
        menuOpen_ = false;
        return target == Target::Profile ? Action::Profile : Action::SignOut;
    }
    if (!SignedIn()) {
        return Action::SignIn;
    }
    menuOpen_ = !menuOpen_;
    return Action::None;
}

void AccountButton::Draw(UiCanvas& canvas) const {
    const TextStyle label = LabelStyle();
    const std::wstring text = SignedIn() ? name_ : kSignIn;
    labelWidth_ = std::min(canvas.TextWidth(text, label) + 2.0f, kMaxLabel);

    const Rect box = ButtonRect();
    const bool hot = hovered_ == Target::Button || pressed_ == Target::Button || menuOpen_;
    if (SignedIn()) {
        if (hot) {
            canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 4.0f,
                                   pressed_ == Target::Button ? theme::kPressed : theme::kHover);
        }
    } else {
        // Signed out, the button asks to be clicked: it is filled.
        canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 4.0f,
                               hot ? theme::kAccentHover : theme::kAccentStrong);
    }

    TextStyle glyph;
    glyph.icons = true;
    glyph.size = 13.0f;
    canvas.Text(kGlyphPerson, box.left + kPadding - 1.0f, box.top, box.left + kPadding + kIconWidth,
                box.bottom, SignedIn() ? theme::kText : theme::kOnAccent, glyph);
    const float textLeft = box.left + kPadding + kIconWidth;
    canvas.Text(text, textLeft, box.top, textLeft + labelWidth_, box.bottom,
                SignedIn() ? theme::kText : theme::kOnAccent, label);
    if (SignedIn()) {
        TextStyle chevron = glyph;
        chevron.size = 8.0f;
        chevron.horizontal = TextStyle::Align::End;
        canvas.Text(kGlyphChevron, box.right - kPadding - kChevronWidth, box.top,
                    box.right - kPadding, box.bottom, theme::kTextDim, chevron);
    }

    if (!menuOpen_) {
        return;
    }
    const Rect menu = MenuRect();
    canvas.FillRoundedRect(menu.left, menu.top, menu.right, menu.bottom, 6.0f, theme::kPanel);
    canvas.StrokeRoundedRect(menu.left, menu.top, menu.right, menu.bottom, 6.0f,
                             theme::kSeparator);

    // Who is signed in, then what can be done about it.
    TextStyle name;
    name.size = 13.0f;
    name.bold = true;
    canvas.Text(name_, menu.left + 14.0f, menu.top + 8.0f, menu.right - 10.0f, menu.top + 28.0f,
                theme::kText, name);
    TextStyle role;
    role.size = 11.0f;
    canvas.Text(role_.empty() ? L"Compte Idem" : role_, menu.left + 14.0f, menu.top + 26.0f,
                menu.right - 10.0f, menu.top + 44.0f, theme::kTextDim, role);
    const float line = menu.top + kMenuHeaderHeight + 0.5f;
    canvas.Line(menu.left, line, menu.right, line, theme::kSeparator);

    for (const Target target : {Target::Profile, Target::SignOut}) {
        const Rect item = ItemRect(target);
        if (hovered_ == target || pressed_ == target) {
            canvas.FillRoundedRect(item.left, item.top, item.right, item.bottom, 4.0f,
                                   pressed_ == target ? theme::kPressed : theme::kHover);
        }
        const bool profile = target == Target::Profile;
        canvas.Text(profile ? kGlyphPerson : kGlyphSignOut, item.left + 10.0f, item.top,
                    item.left + 30.0f, item.bottom, theme::kText, glyph);
        canvas.Text(profile ? L"Profil" : L"Se d\u00E9connecter", item.left + 34.0f, item.top,
                    item.right, item.bottom, theme::kText, label);
    }
}
