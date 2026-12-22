#include "ui/settings_dialog.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>

#include "ui/theme.h"

namespace {

const float kWidth = 460.0f;
const float kTitleHeight = 46.0f;
const float kRowHeight = 34.0f;
const float kFooterHeight = 58.0f;
const float kPadding = 20.0f;

// One line of the window.
struct Row {
    enum class Kind { Header, Toggle, Stepper } kind;
    const wchar_t* label;
    bool Settings::* flag;     // for a toggle
    double Settings::* value;  // for a stepper
};

const Row kRows[] = {
    {Row::Kind::Header, L"Affichage", nullptr, nullptr},
    {Row::Kind::Toggle, L"Anticr\u00E9nelage (bords plus lisses, plus de travail GPU)",
     &Settings::antialiasing, nullptr},
    {Row::Kind::Toggle, L"Grille au sol", &Settings::showGrid, nullptr},
    {Row::Kind::Toggle, L"Th\u00E8me clair", &Settings::lightTheme, nullptr},
    {Row::Kind::Header, L"Dessin", nullptr, nullptr},
    {Row::Kind::Toggle, L"Mode ortho (F8)", &Settings::ortho, nullptr},
    {Row::Kind::Toggle, L"Accrochage aux piquages", &Settings::nozzleSnap, nullptr},
    {Row::Kind::Stepper, L"Pas d'accrochage (mm)", nullptr, &Settings::snapStep},
    {Row::Kind::Stepper, L"Niveau par d\u00E9faut des tuyaux (mm)", nullptr, &Settings::elevation},
};
const int kRowCount = static_cast<int>(sizeof(kRows) / sizeof(kRows[0]));

// The snap step moves through these values; the elevation by fixed steps.
const double kSnapSteps[] = {1.0, 5.0, 10.0, 25.0, 50.0, 100.0, 250.0, 500.0};
const double kElevationStep = 100.0;

double NextSnapStep(double current, int direction) {
    const int count = static_cast<int>(sizeof(kSnapSteps) / sizeof(kSnapSteps[0]));
    int nearest = 0;
    for (int i = 0; i < count; ++i) {
        if (std::abs(kSnapSteps[i] - current) < std::abs(kSnapSteps[nearest] - current)) {
            nearest = i;
        }
    }
    return kSnapSteps[std::clamp(nearest + direction, 0, count - 1)];
}

std::wstring Number(double value) {
    return std::to_wstring(std::lround(value));
}

}  // namespace

SettingsDialog::Rect SettingsDialog::Panel() const {
    const float height = kTitleHeight + kRowCount * kRowHeight + kFooterHeight;
    const float left = std::floor(std::max((windowWidth_ - kWidth) / 2.0f, 0.0f));
    const float top = std::floor(std::max((windowHeight_ - height) / 2.0f, 0.0f));
    return {left, top, left + kWidth, top + height};
}

SettingsDialog::Rect SettingsDialog::RowRect(int row) const {
    const Rect panel = Panel();
    const float top = panel.top + kTitleHeight + row * kRowHeight;
    return {panel.left + kPadding, top, panel.right - kPadding, top + kRowHeight};
}

// Controls sit at the right end of their row.
SettingsDialog::Rect SettingsDialog::ControlRect(int row, Target::Kind kind) const {
    const Rect line = RowRect(row);
    const float middle = (line.top + line.bottom) / 2;
    switch (kind) {
        case Target::Kind::Toggle: return {line.right - 40, middle - 10, line.right, middle + 10};
        case Target::Kind::Minus:  return {line.right - 110, middle - 11, line.right - 88, middle + 11};
        case Target::Kind::Plus:   return {line.right - 22, middle - 11, line.right, middle + 11};
        default:                   return {};
    }
}

SettingsDialog::Rect SettingsDialog::ButtonRect(Target::Kind kind) const {
    const Rect panel = Panel();
    const float bottom = panel.bottom - 16;
    const float right = kind == Target::Kind::Cancel ? panel.right - kPadding
                                                     : panel.right - kPadding - 98;
    return {right - 88, bottom - 28, right, bottom};
}

SettingsDialog::Target SettingsDialog::HitTest(int x, int y) const {
    for (int row = 0; row < kRowCount; ++row) {
        if (kRows[row].kind == Row::Kind::Toggle) {
            // The whole line switches, not only the small switch.
            if (RowRect(row).Contains(x, y)) {
                return {Target::Kind::Toggle, row};
            }
        } else if (kRows[row].kind == Row::Kind::Stepper) {
            for (const Target::Kind kind : {Target::Kind::Minus, Target::Kind::Plus}) {
                if (ControlRect(row, kind).Contains(x, y)) {
                    return {kind, row};
                }
            }
        }
    }
    for (const Target::Kind kind : {Target::Kind::Ok, Target::Kind::Cancel}) {
        if (ButtonRect(kind).Contains(x, y)) {
            return {kind, 0};
        }
    }
    return {};
}

void SettingsDialog::Activate(const Target& target) {
    const Row& row = kRows[target.row];
    if (target.kind == Target::Kind::Toggle) {
        values_.*row.flag = !(values_.*row.flag);
        return;
    }
    const int direction = target.kind == Target::Kind::Plus ? 1 : -1;
    if (row.value == &Settings::snapStep) {
        values_.snapStep = NextSnapStep(values_.snapStep, direction);
    } else {
        values_.*row.value += direction * kElevationStep;
    }
}

SettingsDialog::Result SettingsDialog::OnMouseMove(int x, int y) {
    const Target target = HitTest(x, y);
    if (target == hovered_) {
        return Result::None;
    }
    hovered_ = target;
    return Result::Redraw;
}

SettingsDialog::Result SettingsDialog::OnMouseDown(int x, int y) {
    pressed_ = HitTest(x, y);
    return Result::Redraw;
}

SettingsDialog::Result SettingsDialog::OnMouseUp(int x, int y) {
    const Target target = HitTest(x, y);
    const bool clicked = target.kind != Target::Kind::None && target == pressed_;
    pressed_ = Target();
    if (!clicked) {
        return Result::Redraw;
    }
    switch (target.kind) {
        case Target::Kind::Ok:     return Result::Accepted;
        case Target::Kind::Cancel: return Result::Cancelled;
        default:
            Activate(target);
            return Result::Redraw;
    }
}

void SettingsDialog::Draw(UiCanvas& canvas) const {
    if (!open_) {
        return;
    }
    // Everything behind is darkened: only this window answers for now.
    canvas.Dim(0, 0, static_cast<float>(windowWidth_), static_cast<float>(windowHeight_), 0.55f);

    const Rect panel = Panel();
    canvas.FillRoundedRect(panel.left, panel.top, panel.right, panel.bottom, 8.0f, theme::kPanel);
    canvas.StrokeRoundedRect(panel.left, panel.top, panel.right, panel.bottom, 8.0f,
                             theme::kSeparator);

    TextStyle title;
    title.size = 15.0f;
    title.bold = true;
    canvas.Text(L"Options", panel.left + kPadding, panel.top, panel.right, panel.top + kTitleHeight,
                theme::kText, title);
    canvas.Line(panel.left, panel.top + kTitleHeight - 0.5f, panel.right,
                panel.top + kTitleHeight - 0.5f, theme::kSeparator);

    TextStyle header;
    header.size = 11.0f;
    header.bold = true;
    header.vertical = TextStyle::Align::End;
    TextStyle centered;
    centered.horizontal = TextStyle::Align::Center;

    for (int row = 0; row < kRowCount; ++row) {
        const Row& line = kRows[row];
        const Rect rect = RowRect(row);
        if (line.kind == Row::Kind::Header) {
            canvas.Text(line.label, rect.left, rect.top, rect.right, rect.bottom - 6,
                        theme::kAccent, header);
            continue;
        }
        canvas.Text(line.label, rect.left, rect.top, rect.right - 120, rect.bottom, theme::kText);

        if (line.kind == Row::Kind::Toggle) {
            // A switch: its knob is on the right, on the accent color, when on.
            const bool on = values_.*line.flag;
            const Rect control = ControlRect(row, Target::Kind::Toggle);
            const bool hot = hovered_ == Target{Target::Kind::Toggle, row};
            canvas.FillRoundedRect(control.left, control.top, control.right, control.bottom, 10.0f,
                                   on ? theme::kAccentStrong
                                      : (hot ? theme::kPressed : theme::kHover));
            const float knob = on ? control.right - 10 : control.left + 10;
            const float middle = (control.top + control.bottom) / 2;
            canvas.FillRoundedRect(knob - 7, middle - 7, knob + 7, middle + 7, 7.0f, theme::kOnAccent);
        } else {
            const Rect minus = ControlRect(row, Target::Kind::Minus);
            const Rect plus = ControlRect(row, Target::Kind::Plus);
            for (const Target::Kind kind : {Target::Kind::Minus, Target::Kind::Plus}) {
                const Rect box = kind == Target::Kind::Minus ? minus : plus;
                const Target self{kind, row};
                canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 3.0f,
                                       pressed_ == self ? theme::kPressed
                                                        : hovered_ == self ? theme::kHover
                                                                           : theme::kChrome);
                const float cx = (box.left + box.right) / 2;
                const float cy = (box.top + box.bottom) / 2;
                canvas.Line(cx - 4, cy, cx + 4, cy, theme::kText, 1.5f);
                if (kind == Target::Kind::Plus) {
                    canvas.Line(cx, cy - 4, cx, cy + 4, theme::kText, 1.5f);
                }
            }
            canvas.Text(Number(values_.*line.value), minus.right, rect.top, plus.left, rect.bottom,
                        theme::kText, centered);
        }
    }

    const Rect footerLine = RowRect(kRowCount);
    canvas.Line(panel.left, footerLine.top + 6.5f, panel.right, footerLine.top + 6.5f,
                theme::kSeparator);
    for (const Target::Kind kind : {Target::Kind::Ok, Target::Kind::Cancel}) {
        const Rect box = ButtonRect(kind);
        const Target self{kind, 0};
        const bool primary = kind == Target::Kind::Ok;
        COLORREF fill = primary ? theme::kAccentStrong : theme::kHover;
        if (pressed_ == self || hovered_ == self) {
            fill = primary ? theme::kAccentHover : theme::kPressed;
        }
        canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 4.0f, fill);
        canvas.Text(primary ? L"OK" : L"Annuler", box.left, box.top, box.right, box.bottom,
                    primary ? theme::kOnAccent : theme::kText, centered);
    }
}
