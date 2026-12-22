#include "ui/login_dialog.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "ui/icons.h"
#include "ui/ribbon.h"
#include "ui/theme.h"

namespace {

const float kWidth = 440.0f;
const float kHeight = 292.0f;
const float kFooterHeight = 62.0f;
const float kPadding = 32.0f;
const float kLogoSize = 40.0f;

const COLORREF kErrorColor = RGB(0xE8, 0x6A, 0x6A);

}  // namespace

void LoginDialog::Open(const std::wstring& notice) {
    state_ = State::Idle;
    message_ = notice;
    messageIsError_ = false;
    open_ = true;
    hovered_ = pressed_ = Target::None;
}

void LoginDialog::Close() {
    state_ = State::Idle;
    open_ = false;
}

void LoginDialog::SetChecking() {
    state_ = State::Checking;
    message_.clear();
}

void LoginDialog::SetWaiting() {
    state_ = State::Waiting;
    message_.clear();
}

void LoginDialog::SetError(const std::wstring& error) {
    state_ = State::Idle;
    message_ = error;
    messageIsError_ = true;
}

LoginDialog::Rect LoginDialog::Panel() const {
    // Centered in what is left of the window under the title bar.
    const float areaTop = static_cast<float>(Ribbon::kTitleHeight);
    const float left = std::floor(std::max((windowWidth_ - kWidth) / 2.0f, 0.0f));
    const float top =
        std::floor(areaTop + std::max((windowHeight_ - areaTop - kHeight) / 2.0f, 0.0f));
    return {left, top, left + kWidth, top + kHeight};
}

LoginDialog::Rect LoginDialog::ButtonRect(Target target) const {
    const Rect panel = Panel();
    const float bottom = panel.bottom - 16.0f;
    const float right =
        target == Target::Exit ? panel.right - kPadding : panel.right - kPadding - 108.0f;
    const float width = target == Target::Exit ? 98.0f : 120.0f;
    return {right - width, bottom - 30.0f, right, bottom};
}

LoginDialog::Target LoginDialog::HitTest(int x, int y) const {
    for (const Target target : {Target::Primary, Target::Exit}) {
        if (ButtonRect(target).Contains(x, y)) {
            return target;
        }
    }
    return Target::None;
}

LoginDialog::Result LoginDialog::OnMouseMove(int x, int y) {
    const Target target = HitTest(x, y);
    if (target == hovered_) {
        return Result::None;
    }
    hovered_ = target;
    return Result::Redraw;
}

LoginDialog::Result LoginDialog::OnMouseDown(int x, int y) {
    pressed_ = HitTest(x, y);
    return Result::Redraw;
}

LoginDialog::Result LoginDialog::OnMouseUp(int x, int y) {
    const Target target = HitTest(x, y);
    const bool clicked = target != Target::None && target == pressed_;
    pressed_ = Target::None;
    if (clicked && target == Target::Exit) {
        return Result::Exit;  // always possible, even while waiting
    }
    if (clicked && target == Target::Primary) {
        switch (state_) {
            case State::Idle:    return Result::SignIn;
            case State::Waiting: return Result::Cancel;
            default:             break;
        }
    }
    return Result::Redraw;
}

LoginDialog::Result LoginDialog::OnKey(WPARAM key) {
    if (key == VK_RETURN && state_ == State::Idle) {
        return Result::SignIn;
    }
    if (key == VK_ESCAPE && state_ == State::Waiting) {
        return Result::Cancel;
    }
    return Result::None;
}

void LoginDialog::Draw(UiCanvas& canvas) const {
    if (!open_) {
        return;
    }
    // Everything under the title bar is hidden: the window buttons stay.
    canvas.FillRect(0, static_cast<float>(Ribbon::kTitleHeight), static_cast<float>(windowWidth_),
                    static_cast<float>(windowHeight_), theme::kChrome);

    const Rect panel = Panel();
    canvas.FillRoundedRect(panel.left, panel.top, panel.right, panel.bottom, 8.0f, theme::kPanel);
    canvas.StrokeRoundedRect(panel.left, panel.top, panel.right, panel.bottom, 8.0f,
                             theme::kSeparator);

    // The badge, then what is asked.
    DrawAppLogo(canvas, panel.left + kPadding, panel.top + 28.0f, kLogoSize);
    const float textLeft = panel.left + kPadding + kLogoSize + 16.0f;
    const float textRight = panel.right - kPadding;
    TextStyle title;
    title.size = 18.0f;
    title.bold = true;
    canvas.Text(L"Connexion \u00E0 IdeCAD", textLeft, panel.top + 26.0f, textRight,
                panel.top + 50.0f, theme::kText, title);
    TextStyle small;
    small.size = 12.0f;
    canvas.Text(L"IdeCAD s'utilise avec un compte Idem.", textLeft, panel.top + 50.0f, textRight,
                panel.top + 70.0f, theme::kTextDim, small);
    canvas.Line(panel.left, panel.top + 95.5f, panel.right, panel.top + 95.5f, theme::kSeparator);

    // What happens next, by state.
    const wchar_t* explanation = L"";
    switch (state_) {
        case State::Idle:
            explanation = L"Se connecter ouvre le site Idem Prefa dans votre navigateur. "
                          L"Connectez-vous-y avec votre compte de dessinateur : vous "
                          L"revenez ici automatiquement.";
            break;
        case State::Checking:
            explanation = L"V\u00E9rification de votre session...";
            break;
        case State::Waiting:
            explanation = L"Votre navigateur est ouvert sur le site Idem Prefa. Connectez-"
                          L"vous-y : IdeCAD reprend d\u00E8s que c'est fait.";
            break;
    }
    TextStyle body;
    body.size = 13.0f;
    body.wrap = true;
    body.vertical = TextStyle::Align::Start;
    canvas.Text(explanation, panel.left + kPadding, panel.top + 114.0f, textRight,
                panel.top + 172.0f, theme::kText, body);

    if (!message_.empty()) {
        TextStyle message = small;
        message.wrap = true;
        message.vertical = TextStyle::Align::Start;
        canvas.Text(message_, panel.left + kPadding, panel.top + 176.0f, textRight,
                    panel.bottom - kFooterHeight - 6.0f,
                    messageIsError_ ? kErrorColor : theme::kTextDim, message);
    }

    const float footerTop = panel.bottom - kFooterHeight;
    canvas.Line(panel.left, footerTop + 0.5f, panel.right, footerTop + 0.5f, theme::kSeparator);

    // Which server answers, for whoever wonders why it does not.
    TextStyle server;
    server.size = 11.0f;
    canvas.Text(server_, panel.left + kPadding, footerTop,
                ButtonRect(Target::Primary).left - 10.0f, panel.bottom, theme::kTextDim, server);

    TextStyle centered;
    centered.horizontal = TextStyle::Align::Center;
    for (const Target target : {Target::Primary, Target::Exit}) {
        const Rect box = ButtonRect(target);
        const bool primary = target == Target::Primary;
        // While waiting, the main button gives up: it is no longer the way forward.
        const bool accent = primary && state_ == State::Idle;
        const bool enabled = !primary || state_ != State::Checking;
        const bool hot = enabled && (hovered_ == target || pressed_ == target);
        COLORREF fill = accent ? theme::kAccentStrong : theme::kHover;
        if (hot) {
            fill = accent ? theme::kAccentHover : theme::kPressed;
        }
        const wchar_t* label = L"Quitter";
        if (primary) {
            label = state_ == State::Waiting ? L"Annuler" : L"Se connecter";
        }
        canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 4.0f, fill);
        canvas.Text(label, box.left, box.top, box.right, box.bottom,
                    accent ? theme::kOnAccent : enabled ? theme::kText : theme::kTextDim, centered);
    }
}
