#include "ui/text_field.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>

#include "ui/theme.h"

namespace {

const float kTextSize = 13.0f;
const float kPadding = 8.0f;  // between the box and the text, on each side
const std::size_t kMaxUndo = 100;

// Windows sends Ctrl + a letter as the position of the letter in the alphabet.
const wchar_t kCtrlA = 1, kCtrlC = 3, kCtrlV = 22, kCtrlX = 24, kCtrlY = 25, kCtrlZ = 26;
const wchar_t kCtrlBackspace = 127;

const COLORREF& kSelection = theme::kFieldSelection;  // amethyst, darker: text stays readable

bool IsWordCharacter(wchar_t c) {
    return std::iswalnum(c) || c == L'_';
}
bool IsLowSurrogate(wchar_t c) {
    return c >= 0xDC00 && c <= 0xDFFF;
}
bool ShiftDown() {
    return (GetKeyState(VK_SHIFT) & 0x8000) != 0;
}
bool ControlDown() {
    return (GetKeyState(VK_CONTROL) & 0x8000) != 0;
}

TextStyle Style() {
    TextStyle style;
    style.size = kTextSize;
    return style;
}

}  // namespace

void TextField::SetText(const std::wstring& text) {
    text_ = text.substr(0, maxLength_);
    caret_ = anchor_ = text_.size();
    undo_.clear();
    redo_.clear();
    lastEdit_ = Edit::None;
}

void TextField::MoveTo(std::size_t position, bool extend) {
    caret_ = std::min(position, text_.size());
    if (!extend) {
        anchor_ = caret_;
    }
    lastEdit_ = Edit::None;  // typing after a move is a new thing to undo
}

// One character back or forth; the two halves of a character outside the
// basic plane (an emoji) are never split.
std::size_t TextField::Previous(std::size_t position) const {
    if (position == 0) {
        return 0;
    }
    --position;
    if (position > 0 && IsLowSurrogate(text_[position])) {
        --position;
    }
    return position;
}

std::size_t TextField::Next(std::size_t position) const {
    if (position >= text_.size()) {
        return text_.size();
    }
    ++position;
    if (position < text_.size() && IsLowSurrogate(text_[position])) {
        ++position;
    }
    return position;
}

std::size_t TextField::WordStart(std::size_t position) const {
    while (position > 0 && !IsWordCharacter(text_[position - 1])) {
        --position;
    }
    while (position > 0 && IsWordCharacter(text_[position - 1])) {
        --position;
    }
    return position;
}

std::size_t TextField::WordEnd(std::size_t position) const {
    while (position < text_.size() && !IsWordCharacter(text_[position])) {
        ++position;
    }
    while (position < text_.size() && IsWordCharacter(text_[position])) {
        ++position;
    }
    return position;
}

void TextField::Remember(Edit edit) {
    // Letters typed one after the other go back together, word by word.
    const bool sameRun = edit == Edit::Typing && lastEdit_ == Edit::Typing && !undo_.empty();
    if (!sameRun) {
        undo_.push_back({text_, caret_, anchor_});
        if (undo_.size() > kMaxUndo) {
            undo_.erase(undo_.begin());
        }
    }
    redo_.clear();
    lastEdit_ = edit;
}

bool TextField::EraseSelection(Edit edit) {
    if (!HasSelection()) {
        return false;
    }
    Remember(edit);
    const std::size_t start = SelectionStart();
    text_.erase(start, SelectionEnd() - start);
    caret_ = anchor_ = start;
    return true;
}

void TextField::Insert(const std::wstring& text, Edit edit) {
    // Only what can be shown on one line, and no more than the field holds.
    std::wstring clean;
    for (const wchar_t c : text) {
        if (c == L'\r' || c == L'\n') {
            break;  // a pasted paragraph gives its first line
        }
        if (c >= 32 && c != 127) {
            clean.push_back(c);
        }
    }
    const std::size_t selected = SelectionEnd() - SelectionStart();
    const std::size_t room = maxLength_ - (text_.size() - selected);
    if (clean.size() > room) {
        clean.resize(room);
    }
    if (clean.empty() && selected == 0) {
        return;
    }
    Remember(edit);
    const std::size_t start = SelectionStart();
    text_.replace(start, selected, clean);
    caret_ = anchor_ = start + clean.size();
}

void TextField::Copy() const {
    if (!HasSelection() || !OpenClipboard(nullptr)) {
        return;
    }
    const std::wstring selected = text_.substr(SelectionStart(), SelectionEnd() - SelectionStart());
    const std::size_t bytes = (selected.size() + 1) * sizeof(wchar_t);
    if (const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        if (void* target = GlobalLock(memory)) {
            std::memcpy(target, selected.c_str(), bytes);
            GlobalUnlock(memory);
            EmptyClipboard();
            if (!SetClipboardData(CF_UNICODETEXT, memory)) {
                GlobalFree(memory);  // the clipboard did not take it
            }
        } else {
            GlobalFree(memory);
        }
    }
    CloseClipboard();
}

void TextField::Paste() {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(nullptr)) {
        return;
    }
    std::wstring pasted;
    if (const HANDLE memory = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* text = static_cast<const wchar_t*>(GlobalLock(memory))) {
            pasted = text;
            GlobalUnlock(memory);
        }
    }
    CloseClipboard();
    Insert(pasted, Edit::Other);
}

bool TextField::Undo() {
    if (undo_.empty()) {
        return false;
    }
    redo_.push_back({text_, caret_, anchor_});
    const Snapshot& back = undo_.back();
    text_ = back.text;
    caret_ = back.caret;
    anchor_ = back.anchor;
    undo_.pop_back();
    lastEdit_ = Edit::None;
    return true;
}

bool TextField::Redo() {
    if (redo_.empty()) {
        return false;
    }
    undo_.push_back({text_, caret_, anchor_});
    const Snapshot& again = redo_.back();
    text_ = again.text;
    caret_ = again.caret;
    anchor_ = again.anchor;
    redo_.pop_back();
    lastEdit_ = Edit::None;
    return true;
}

void TextField::SelectAll() {
    anchor_ = 0;
    caret_ = text_.size();
    lastEdit_ = Edit::None;
}

bool TextField::OnChar(wchar_t character) {
    switch (character) {
        case kCtrlA:
            SelectAll();
            return true;
        case kCtrlC:
            Copy();
            return false;
        case kCtrlX:
            Copy();
            return EraseSelection(Edit::Other);
        case kCtrlV:
            Paste();
            return true;
        case kCtrlZ:
            return Undo();
        case kCtrlY:
            return Redo();
        case L'\b':
            if (EraseSelection(Edit::Other)) {
                return true;
            }
            if (caret_ == 0) {
                return false;
            }
            Remember(Edit::Other);
            anchor_ = Previous(caret_);
            text_.erase(anchor_, caret_ - anchor_);
            caret_ = anchor_;
            return true;
        case kCtrlBackspace:  // the word before the caret
            if (EraseSelection(Edit::Other)) {
                return true;
            }
            if (caret_ == 0) {
                return false;
            }
            Remember(Edit::Other);
            anchor_ = WordStart(caret_);
            text_.erase(anchor_, caret_ - anchor_);
            caret_ = anchor_;
            return true;
        default:
            if (character < 32) {
                return false;  // Tab, Enter, Escape: not for the field
            }
            // A space ends the run of letters that Ctrl+Z takes back at once.
            Insert(std::wstring(1, character), character == L' ' ? Edit::Other : Edit::Typing);
            return true;
    }
}

bool TextField::OnKey(WPARAM key) {
    const bool shift = ShiftDown();
    const bool control = ControlDown();
    switch (key) {
        case VK_LEFT:
            if (HasSelection() && !shift) {
                MoveTo(SelectionStart(), false);  // leaving a selection goes to its edge
            } else {
                MoveTo(control ? WordStart(caret_) : Previous(caret_), shift);
            }
            return true;
        case VK_RIGHT:
            if (HasSelection() && !shift) {
                MoveTo(SelectionEnd(), false);
            } else {
                MoveTo(control ? WordEnd(caret_) : Next(caret_), shift);
            }
            return true;
        case VK_HOME:
            MoveTo(0, shift);
            return true;
        case VK_END:
            MoveTo(text_.size(), shift);
            return true;
        case VK_DELETE:
            if (EraseSelection(Edit::Other)) {
                return true;
            }
            if (caret_ < text_.size()) {
                Remember(Edit::Other);
                const std::size_t end = control ? WordEnd(caret_) : Next(caret_);
                text_.erase(caret_, end - caret_);
            }
            return true;
        default:
            return false;
    }
}

// The caret position nearest to a point of the window.
std::size_t TextField::IndexAt(int x) const {
    if (measured_ != text_ || edges_.empty()) {
        return text_.size();  // not drawn yet with this text
    }
    const float local = static_cast<float>(x) - origin_;
    std::size_t nearest = 0;
    for (std::size_t i = 1; i < edges_.size(); ++i) {
        if (std::fabs(edges_[i] - local) < std::fabs(edges_[nearest] - local)) {
            nearest = i;
        }
    }
    return nearest;
}

void TextField::OnMouseDown(int x) {
    const std::size_t index = IndexAt(x);
    const DWORD now = GetTickCount();
    const bool doubleClick = lastPressTime_ != 0 && now - lastPressTime_ <= GetDoubleClickTime() &&
                             index == lastPressIndex_;
    lastPressTime_ = doubleClick ? 0 : now;  // a third press starts again
    lastPressIndex_ = index;
    if (doubleClick) {
        // The word under the mouse.
        std::size_t start = index;
        while (start > 0 && IsWordCharacter(text_[start - 1])) {
            --start;
        }
        std::size_t end = index;
        while (end < text_.size() && IsWordCharacter(text_[end])) {
            ++end;
        }
        anchor_ = start;
        caret_ = end;
        lastEdit_ = Edit::None;
        return;
    }
    MoveTo(index, ShiftDown());
}

void TextField::OnMouseDrag(int x) {
    const std::size_t index = IndexAt(x);
    if (index != caret_) {
        MoveTo(index, true);
        lastPressTime_ = 0;  // dragging is not the first half of a double-click
    }
}

void TextField::Draw(UiCanvas& canvas, float left, float top, float right, float bottom,
                     bool focused, bool caretLit) const {
    const TextStyle style = Style();
    if (measured_ != text_ || edges_.empty()) {
        edges_ = canvas.TextEdges(text_, style);
        measured_ = text_;
    }
    const float innerLeft = left + kPadding;
    const float innerWidth = std::max(right - left - 2 * kPadding, 1.0f);
    const float total = edges_.back();
    const float caretX = edges_[std::min(caret_, edges_.size() - 1)];

    // A text wider than its box slides so that the caret stays in view.
    if (!focused) {
        scroll_ = 0.0f;  // a field at rest shows its beginning
    } else {
        if (caretX - scroll_ > innerWidth) {
            scroll_ = caretX - innerWidth;
        }
        if (caretX - scroll_ < 0.0f) {
            scroll_ = caretX;
        }
    }
    scroll_ = std::clamp(scroll_, 0.0f, std::max(total - innerWidth, 0.0f));
    origin_ = innerLeft - scroll_;

    canvas.PushClip(innerLeft - 1.0f, top, innerLeft + innerWidth + 2.0f, bottom);
    if (focused && HasSelection()) {
        const float from = origin_ + edges_[std::min(SelectionStart(), edges_.size() - 1)];
        const float to = origin_ + edges_[std::min(SelectionEnd(), edges_.size() - 1)];
        canvas.FillRect(std::floor(from), top + 5.0f, std::ceil(to), bottom - 5.0f, kSelection);
    }
    canvas.Text(text_, origin_, top, origin_ + total + 40.0f, bottom, theme::kText, style);
    if (focused && caretLit && !HasSelection()) {
        // Exactly one column of pixels: a line drawn between two pixels
        // comes out wide and grey.
        const float x = std::floor(origin_ + caretX);
        canvas.FillRect(x, top + 6.0f, x + 1.0f, bottom - 6.0f, theme::kText);
    }
    canvas.PopClip();
}
