#include "ui/project_dialog.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "ui/theme.h"

namespace {

const float kWidth = 600.0f;
const float kTitleHeight = 40.0f;
const float kBandHeight = 44.0f;     // the colored band under the title
const float kFieldSpacing = 66.0f;   // from one field to the next
const float kLabelHeight = 22.0f;
const float kBoxHeight = 28.0f;
const float kErrorHeight = 26.0f;
const float kFooterHeight = 60.0f;
const float kPadding = 28.0f;
const float kBrowseWidth = 40.0f;
const std::size_t kMaxLength = 200;

const wchar_t* const kLabels[] = {
    L"Enter a name for this project:",
    L"Enter an optional description:",
    L"Specify the directory where the project folder is created:",
};

const COLORREF kErrorColor = RGB(0xE8, 0x6A, 0x6A);

}  // namespace

ProjectDialog::Rect ProjectDialog::Panel() const {
    const float fields = static_cast<float>(kFieldCount) * kFieldSpacing;
    const float height =
        kTitleHeight + kBandHeight + 20.0f + fields + kErrorHeight + kFooterHeight;
    const float left = std::floor(std::max((windowWidth_ - kWidth) / 2.0f, 0.0f));
    const float top = std::floor(std::max((windowHeight_ - height) / 2.0f, 0.0f));
    return {left, top, left + kWidth, top + height};
}

// The box in which a field is typed, under its label.
ProjectDialog::Rect ProjectDialog::FieldBox(int field) const {
    const Rect panel = Panel();
    const float top = panel.top + kTitleHeight + kBandHeight + 20.0f + field * kFieldSpacing +
                      kLabelHeight;
    // The directory leaves room for its "..." button.
    const float right =
        panel.right - kPadding - (field == kFolder ? kBrowseWidth + 8.0f : 0.0f);
    return {panel.left + kPadding, top, right, top + kBoxHeight};
}

ProjectDialog::Rect ProjectDialog::ButtonRect(Target target) const {
    const Rect panel = Panel();
    if (target == Target::Browse) {
        const Rect box = FieldBox(kFolder);
        return {box.right + 8.0f, box.top, box.right + 8.0f + kBrowseWidth, box.bottom};
    }
    const float bottom = panel.bottom - 16.0f;
    const float right = target == Target::Cancel ? panel.right - kPadding
                                                 : panel.right - kPadding - 108.0f;
    return {right - 98.0f, bottom - 30.0f, right, bottom};
}

ProjectDialog::Target ProjectDialog::HitTest(int x, int y) const {
    const Target fields[] = {Target::NameField, Target::DescriptionField, Target::FolderField};
    for (int field = 0; field < kFieldCount; ++field) {
        if (FieldBox(field).Contains(x, y)) {
            return fields[field];
        }
    }
    for (const Target target : {Target::Browse, Target::Create, Target::Cancel}) {
        if (ButtonRect(target).Contains(x, y)) {
            return target;
        }
    }
    return Target::None;
}

ProjectDialog::Result ProjectDialog::OnMouseMove(int x, int y) {
    const Target target = HitTest(x, y);
    if (target == hovered_) {
        return Result::None;
    }
    hovered_ = target;
    return Result::Redraw;
}

ProjectDialog::Result ProjectDialog::OnMouseDown(int x, int y) {
    pressed_ = HitTest(x, y);
    // Clicking a field gives it the keyboard.
    switch (pressed_) {
        case Target::NameField:        focus_ = kName; break;
        case Target::DescriptionField: focus_ = kDescription; break;
        case Target::FolderField:      focus_ = kFolder; break;
        default: break;
    }
    return Result::Redraw;
}

ProjectDialog::Result ProjectDialog::OnMouseUp(int x, int y) {
    const Target target = HitTest(x, y);
    const bool clicked = target != Target::None && target == pressed_;
    pressed_ = Target::None;
    if (!clicked) {
        return Result::Redraw;
    }
    switch (target) {
        case Target::Browse: return Result::Browse;
        case Target::Create: return Result::Create;
        case Target::Cancel: return Result::Cancel;
        default:             return Result::Redraw;
    }
}

ProjectDialog::Result ProjectDialog::OnChar(wchar_t character) {
    std::wstring& field = fields_[focus_];
    if (character == L'\b') {
        if (!field.empty()) {
            field.pop_back();
        }
    } else if (character >= 32 && character != 127 && field.size() < kMaxLength) {
        field.push_back(character);
    } else {
        return Result::None;
    }
    error_.clear();
    return Result::Redraw;
}

ProjectDialog::Result ProjectDialog::OnKey(WPARAM key) {
    switch (key) {
        case VK_TAB: {
            const bool back = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            focus_ = (focus_ + (back ? kFieldCount - 1 : 1)) % kFieldCount;
            return Result::Redraw;
        }
        case VK_RETURN: return Result::Create;
        case VK_ESCAPE: return Result::Cancel;
        default:        return Result::None;
    }
}

void ProjectDialog::Draw(UiCanvas& canvas) const {
    if (!open_) {
        return;
    }
    canvas.Dim(0, 0, static_cast<float>(windowWidth_), static_cast<float>(windowHeight_), 0.55f);

    const Rect panel = Panel();
    canvas.FillRoundedRect(panel.left, panel.top, panel.right, panel.bottom, 8.0f, theme::kPanel);

    // Title, then the band that says what this page is for.
    TextStyle title;
    title.size = 13.0f;
    canvas.Text(L"Project Setup", panel.left + kPadding, panel.top, panel.right,
                panel.top + kTitleHeight, theme::kText, title);
    const float bandTop = panel.top + kTitleHeight;
    canvas.FillRect(panel.left, bandTop, panel.right, bandTop + kBandHeight, theme::kAccentStrong);
    TextStyle band;
    band.size = 16.0f;
    band.bold = true;
    canvas.Text(L"Specify general settings", panel.left + kPadding, bandTop, panel.right,
                bandTop + kBandHeight, theme::kText, band);
    canvas.StrokeRoundedRect(panel.left, panel.top, panel.right, panel.bottom, 8.0f,
                             theme::kSeparator);

    TextStyle label;
    label.size = 12.0f;
    TextStyle value;
    value.size = 13.0f;

    for (int field = 0; field < kFieldCount; ++field) {
        const Rect box = FieldBox(field);
        canvas.Text(kLabels[field], box.left, box.top - kLabelHeight, panel.right - kPadding,
                    box.top, theme::kTextDim, label);

        const bool focused = focus_ == field;
        canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 3.0f, theme::kChrome);
        canvas.StrokeRoundedRect(box.left, box.top, box.right, box.bottom, 3.0f,
                                 focused ? theme::kAccent : theme::kSeparator);

        // A text too long for its box shows its end: where the typing happens.
        std::wstring shown = fields_[field];
        const float room = box.right - box.left - 18.0f;
        while (shown.size() > 1 && canvas.TextWidth(shown, value) > room) {
            shown.erase(0, 1);
        }
        canvas.Text(shown, box.left + 8.0f, box.top, box.right - 6.0f, box.bottom, theme::kText,
                    value);
        if (focused) {
            const float caret = box.left + 9.5f + canvas.TextWidth(shown, value);
            canvas.Line(caret, box.top + 6.0f, caret, box.bottom - 6.0f, theme::kText);
        }
    }

    TextStyle centered;
    centered.horizontal = TextStyle::Align::Center;

    // The "..." button that opens Windows' folder dialog.
    {
        const Rect box = ButtonRect(Target::Browse);
        const bool hot = hovered_ == Target::Browse || pressed_ == Target::Browse;
        canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 3.0f,
                               hot ? theme::kPressed : theme::kHover);
        canvas.Text(L"...", box.left, box.top, box.right, box.bottom, theme::kText, centered);
    }

    if (!error_.empty()) {
        const float top = FieldBox(kFolder).bottom + 8.0f;
        canvas.Text(error_, panel.left + kPadding, top, panel.right - kPadding, top + kErrorHeight,
                    kErrorColor, label);
    }

    const float footerTop = panel.bottom - kFooterHeight;
    canvas.Line(panel.left, footerTop + 0.5f, panel.right, footerTop + 0.5f, theme::kSeparator);
    for (const Target target : {Target::Create, Target::Cancel}) {
        const Rect box = ButtonRect(target);
        const bool primary = target == Target::Create;
        const bool hot = hovered_ == target || pressed_ == target;
        COLORREF fill = primary ? theme::kAccentStrong : theme::kHover;
        if (hot) {
            fill = primary ? theme::kAccent : theme::kPressed;
        }
        canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 4.0f, fill);
        canvas.Text(primary ? L"Create" : L"Cancel", box.left, box.top, box.right, box.bottom,
                    theme::kText, centered);
    }
}
