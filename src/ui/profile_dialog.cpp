#include "ui/profile_dialog.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <initializer_list>
#include <utility>

#include "ui/theme.h"

namespace {

const float kWidth = 440.0f;
const float kHeaderHeight = 104.0f;  // the initials, the name and the role
const float kRowHeight = 30.0f;
const float kFooterHeight = 60.0f;
const float kPadding = 28.0f;
const float kAvatarSize = 52.0f;
const float kLabelWidth = 124.0f;

// The first letters of the first two words of a name: "Jean Dupont" -> "JD".
std::wstring Initials(const std::wstring& name) {
    std::wstring initials;
    bool atWordStart = true;
    for (const wchar_t c : name) {
        if (c == L' ' || c == L'.' || c == L'-') {
            atWordStart = true;
        } else if (atWordStart) {
            initials.push_back(static_cast<wchar_t>(std::towupper(c)));
            atWordStart = false;
            if (initials.size() == 2) {
                break;
            }
        }
    }
    return initials;
}

}  // namespace

void ProfileDialog::Open(const Profile& profile) {
    profile_ = profile;
    open_ = true;
    hovered_ = pressed_ = Target::None;
}

ProfileDialog::Rect ProfileDialog::Panel() const {
    const float height = kHeaderHeight + 16.0f + 4 * kRowHeight + 16.0f + kFooterHeight;
    const float left = std::floor(std::max((windowWidth_ - kWidth) / 2.0f, 0.0f));
    const float top = std::floor(std::max((windowHeight_ - height) / 2.0f, 0.0f));
    return {left, top, left + kWidth, top + height};
}

ProfileDialog::Rect ProfileDialog::ButtonRect(Target target) const {
    const Rect panel = Panel();
    const float bottom = panel.bottom - 16.0f;
    if (target == Target::SignOut) {
        // Apart from Close, on the left: it is not the usual way out of this window.
        return {panel.left + kPadding, bottom - 30.0f, panel.left + kPadding + 124.0f, bottom};
    }
    return {panel.right - kPadding - 98.0f, bottom - 30.0f, panel.right - kPadding, bottom};
}

ProfileDialog::Target ProfileDialog::HitTest(int x, int y) const {
    for (const Target target : {Target::SignOut, Target::Close}) {
        if (ButtonRect(target).Contains(x, y)) {
            return target;
        }
    }
    return Target::None;
}

ProfileDialog::Result ProfileDialog::OnMouseMove(int x, int y) {
    const Target target = HitTest(x, y);
    if (target == hovered_) {
        return Result::None;
    }
    hovered_ = target;
    return Result::Redraw;
}

ProfileDialog::Result ProfileDialog::OnMouseDown(int x, int y) {
    pressed_ = HitTest(x, y);
    return Result::Redraw;
}

ProfileDialog::Result ProfileDialog::OnMouseUp(int x, int y) {
    const Target target = HitTest(x, y);
    const bool clicked = target != Target::None && target == pressed_;
    pressed_ = Target::None;
    if (clicked) {
        return target == Target::SignOut ? Result::SignOut : Result::Close;
    }
    return Result::Redraw;
}

void ProfileDialog::Draw(UiCanvas& canvas) const {
    if (!open_) {
        return;
    }
    canvas.Dim(0, 0, static_cast<float>(windowWidth_), static_cast<float>(windowHeight_), 0.55f);

    const Rect panel = Panel();
    canvas.FillRoundedRect(panel.left, panel.top, panel.right, panel.bottom, 8.0f, theme::kPanel);
    canvas.StrokeRoundedRect(panel.left, panel.top, panel.right, panel.bottom, 8.0f,
                             theme::kSeparator);

    // The initials in a disc, then the name and the role.
    const float avatarLeft = panel.left + kPadding;
    const float avatarTop = panel.top + 26.0f;
    canvas.FillRoundedRect(avatarLeft, avatarTop, avatarLeft + kAvatarSize,
                           avatarTop + kAvatarSize, kAvatarSize / 2.0f, theme::kAccentStrong);
    TextStyle initials;
    initials.size = 19.0f;
    initials.bold = true;
    initials.horizontal = TextStyle::Align::Center;
    canvas.Text(Initials(profile_.name), avatarLeft, avatarTop, avatarLeft + kAvatarSize,
                avatarTop + kAvatarSize, theme::kOnAccent, initials);

    const float textLeft = avatarLeft + kAvatarSize + 16.0f;
    const float right = panel.right - kPadding;
    TextStyle name;
    name.size = 18.0f;
    name.bold = true;
    canvas.Text(profile_.name, textLeft, avatarTop + 2.0f, right, avatarTop + 28.0f, theme::kText,
                name);
    TextStyle small;
    small.size = 12.0f;
    canvas.Text(profile_.role.empty() ? L"Compte Idem" : profile_.role, textLeft,
                avatarTop + 28.0f, right, avatarTop + 48.0f, theme::kAccent, small);
    canvas.Line(panel.left, panel.top + kHeaderHeight + 0.5f, panel.right,
                panel.top + kHeaderHeight + 0.5f, theme::kSeparator);

    // What is known of the account, one line each.
    const std::pair<const wchar_t*, const std::wstring*> rows[] = {
        {L"Identifiant", &profile_.login},
        {L"E-mail", &profile_.email},
        {L"Serveur", &profile_.server},
        {L"Connect\u00E9 jusqu'\u00E0", &profile_.session},
    };
    TextStyle value;
    value.size = 13.0f;
    float top = panel.top + kHeaderHeight + 16.0f;
    for (const auto& row : rows) {
        canvas.Text(row.first, panel.left + kPadding, top, panel.left + kPadding + kLabelWidth,
                    top + kRowHeight, theme::kTextDim, small);
        const bool empty = row.second->empty();
        canvas.Text(empty ? L"Non renseign\u00E9" : *row.second,
                    panel.left + kPadding + kLabelWidth, top, right, top + kRowHeight,
                    empty ? theme::kTextDim : theme::kText, value);
        top += kRowHeight;
    }

    const float footerTop = panel.bottom - kFooterHeight;
    canvas.Line(panel.left, footerTop + 0.5f, panel.right, footerTop + 0.5f, theme::kSeparator);
    TextStyle centered;
    centered.horizontal = TextStyle::Align::Center;
    for (const Target target : {Target::SignOut, Target::Close}) {
        const Rect box = ButtonRect(target);
        const bool primary = target == Target::Close;
        const bool hot = hovered_ == target || pressed_ == target;
        COLORREF fill = primary ? theme::kAccentStrong : theme::kHover;
        if (hot) {
            fill = primary ? theme::kAccentHover : theme::kPressed;
        }
        canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 4.0f, fill);
        canvas.Text(primary ? L"Fermer" : L"Se d\u00E9connecter", box.left, box.top, box.right,
                    box.bottom, primary ? theme::kOnAccent : theme::kText, centered);
    }
}
