#include "ui/command_line.h"

#include <cwctype>

#include "ui/theme.h"

namespace {

const float kTextLeft = 12.0f;

}  // namespace

void CommandLine::Append(wchar_t character) {
    message_.clear();
    input_.push_back(static_cast<wchar_t>(std::towupper(character)));
}

void CommandLine::Backspace() {
    message_.clear();
    if (!input_.empty()) {
        input_.pop_back();
    }
}

void CommandLine::Clear() {
    input_.clear();
    message_.clear();
}

std::wstring CommandLine::Take() {
    std::wstring text;
    text.swap(input_);
    return text;
}

void CommandLine::Draw(UiCanvas& canvas, float left, float top, float right,
                       const std::wstring& prompt) const {
    const float bottom = top + kHeight;
    canvas.FillRect(left, top, right, bottom, theme::kPanelTitle);
    canvas.Line(left, top + 0.5f, right, top + 0.5f, theme::kSeparator);

    float x = left + kTextLeft;
    if (!message_.empty() && input_.empty()) {
        canvas.Text(message_, x, top, right, bottom, theme::kTextDim);
        return;
    }
    if (!prompt.empty()) {
        const std::wstring text = prompt + L" ";
        canvas.Text(text, x, top, right, bottom, theme::kTextDim);
        x += canvas.TextWidth(text);
    } else if (input_.empty()) {
        return;  // nothing to say
    }
    canvas.Text(input_, x, top, right, bottom, theme::kText);
    // Text cursor after what was typed.
    const float caret = x + canvas.TextWidth(input_) + 1.5f;
    canvas.Line(caret, top + 8, caret, bottom - 8, theme::kText);
}
