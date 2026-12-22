#pragma once

#include <windows.h>

#include <cstddef>
#include <string>
#include <vector>

#include "render/ui_canvas.h"

// One line of text being typed, as Windows' own fields behave: a caret that
// goes anywhere (arrows, Home, End, a click), a selection (Shift, dragging,
// double-click on a word, Ctrl+A), the clipboard (Ctrl+C, Ctrl+X, Ctrl+V)
// and going back (Ctrl+Z, then Ctrl+Y to redo).
// It only holds the text and draws it: the window around it draws the box.
class TextField {
public:
    explicit TextField(std::size_t maxLength = 200) : maxLength_(maxLength) {}

    const std::wstring& Text() const { return text_; }
    // Replaces everything: the caret goes to the end, nothing left to undo.
    void SetText(const std::wstring& text);

    // A character from WM_CHAR: text, Backspace, or one of the Ctrl+letter
    // combinations, which Windows sends as characters too.
    // Returns true when the field changed and must be redrawn.
    bool OnChar(wchar_t character);
    // A key from WM_KEYDOWN: arrows, Home, End, Delete. Returns true when used.
    bool OnKey(WPARAM key);

    // The mouse, in pixels of the window. A second press at the same place
    // shortly after the first selects the word there.
    void OnMouseDown(int x);
    void OnMouseDrag(int x);  // moving with the button held down
    void SelectAll();

    // Draws the text inside the box, with the selection and the caret when
    // the field has the focus. "caretLit" is the phase of the blinking.
    void Draw(UiCanvas& canvas, float left, float top, float right, float bottom, bool focused,
              bool caretLit) const;

private:
    struct Snapshot {
        std::wstring text;
        std::size_t caret = 0;
        std::size_t anchor = 0;
    };
    enum class Edit { None, Typing, Other };

    bool HasSelection() const { return caret_ != anchor_; }
    std::size_t SelectionStart() const { return caret_ < anchor_ ? caret_ : anchor_; }
    std::size_t SelectionEnd() const { return caret_ < anchor_ ? anchor_ : caret_; }
    // Moves the caret; the selection follows only when "extend" is true.
    void MoveTo(std::size_t position, bool extend);
    std::size_t Previous(std::size_t position) const;
    std::size_t Next(std::size_t position) const;
    std::size_t WordStart(std::size_t position) const;
    std::size_t WordEnd(std::size_t position) const;
    std::size_t IndexAt(int x) const;

    // Called before every change of the text, so that Ctrl+Z can go back.
    void Remember(Edit edit);
    void Insert(const std::wstring& text, Edit edit);
    bool EraseSelection(Edit edit);
    void Copy() const;
    void Paste();
    bool Undo();
    bool Redo();

    std::size_t maxLength_;
    std::wstring text_;
    std::size_t caret_ = 0;   // between characters: 0 is before the first
    std::size_t anchor_ = 0;  // the other end of the selection; equals caret_ when none
    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    Edit lastEdit_ = Edit::None;  // letters typed in a row are undone together
    DWORD lastPressTime_ = 0;     // to tell a double-click
    std::size_t lastPressIndex_ = 0;

    // What the last Draw measured: the mouse is placed with it.
    mutable std::wstring measured_;
    mutable std::vector<float> edges_;  // x of each caret position, from the start of the text
    mutable float scroll_ = 0.0f;       // how far a long text is shifted to the left
    mutable float origin_ = 0.0f;       // x of the start of the text in the window
};
