#pragma once

#include <string>

#include "render/ui_canvas.h"

// The status bar at the bottom of the window: it shows what the running
// command asks for and the messages of the application. Commands are not
// typed there; only the figures of a point are (a length, coordinates), and
// only while a command is waiting for a point.
class CommandLine {
public:
    static constexpr int kHeight = 30;

    // Adds a typed character. Letters are turned to capitals.
    void Append(wchar_t character);
    void Backspace();
    void Clear();
    bool Empty() const { return input_.empty(); }
    // Returns what was typed and empties the line.
    std::wstring Take();

    // A message from the application, shown until the next keystroke.
    void SetMessage(const std::wstring& message) { message_ = message; }

    // "prompt" is what the running command asks for, if any.
    void Draw(UiCanvas& canvas, float left, float top, float right,
              const std::wstring& prompt) const;

private:
    std::wstring input_;
    std::wstring message_;
};
