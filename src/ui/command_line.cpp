#include "ui/command_line.h"

#include <cmath>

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
    // No bar: only a small label over the bottom of the view, and only while
    // a command waits for something or a figure is being typed.
    if (prompt.empty() && input_.empty()) {
        return;
    }
    const std::wstring text = prompt.empty() ? std::wstring() : prompt + L" ";
    const float promptWidth = canvas.TextWidth(text);
    const float inputWidth = canvas.TextWidth(input_);
    const float width = promptWidth + inputWidth + 2.0f * kTextLeft + 4.0f;
    const float x = std::floor((left + right - width) / 2.0f);
    const float labelTop = top - 14.0f, bottom = labelTop + kHeight;
    canvas.FillRoundedRect(x, labelTop, x + width, bottom, 8.0f, theme::kPanelTitle);
    canvas.StrokeRoundedRect(x + 0.5f, labelTop + 0.5f, x + width - 0.5f, bottom - 0.5f, 8.0f,
                             theme::kSeparator);
    canvas.Text(text, x + kTextLeft, labelTop, x + width, bottom, theme::kTextDim);
    const float inputLeft = x + kTextLeft + promptWidth;
    canvas.Text(input_, inputLeft, labelTop, x + width, bottom, theme::kText);
    if (!input_.empty()) {
        // Exactly one column of pixels: between two, it comes out wide and grey.
        const float caret = std::floor(inputLeft + inputWidth + 1.0f);
        canvas.FillRect(caret, labelTop + 8, caret + 1.0f, bottom - 8, theme::kText);
    }
}
