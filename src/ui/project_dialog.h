#pragma once

#include <windows.h>

#include <string>

#include "render/ui_canvas.h"

// The "Project Setup" window, drawn inside the main window and on top of
// everything: the name of the new project, an optional description and the
// directory where its folder is created.
class ProjectDialog {
public:
    enum Field { kName, kDescription, kFolder, kFieldCount };

    void Open(const std::wstring& defaultFolder) {
        fields_[kName].clear();
        fields_[kDescription].clear();
        fields_[kFolder] = defaultFolder;
        focus_ = kName;
        error_.clear();
        open_ = true;
        hovered_ = pressed_ = Target::None;
    }
    void Close() { open_ = false; }
    bool IsOpen() const { return open_; }

    const std::wstring& Value(Field field) const { return fields_[field]; }
    void SetFolder(const std::wstring& folder) { fields_[kFolder] = folder; }
    // A message shown in the window when the project could not be created.
    void SetError(const std::wstring& error) { error_ = error; }

    void SetWindowSize(int width, int height) {
        windowWidth_ = width;
        windowHeight_ = height;
    }

    // Browse: the user asks to pick the directory with Windows' own dialog.
    enum class Result { None, Redraw, Create, Cancel, Browse };
    Result OnMouseMove(int x, int y);
    Result OnMouseDown(int x, int y);
    Result OnMouseUp(int x, int y);
    Result OnChar(wchar_t character);  // typing in the field that has the focus
    Result OnKey(WPARAM key);          // Tab, Enter, Escape

    void Draw(UiCanvas& canvas) const;

private:
    enum class Target { None, NameField, DescriptionField, FolderField, Browse, Create, Cancel };
    struct Rect {
        float left = 0, top = 0, right = 0, bottom = 0;
        bool Contains(int x, int y) const {
            return x >= left && x < right && y >= top && y < bottom;
        }
    };

    Rect Panel() const;
    Rect FieldBox(int field) const;
    Rect ButtonRect(Target target) const;
    Target HitTest(int x, int y) const;

    bool open_ = false;
    std::wstring fields_[kFieldCount];
    int focus_ = kName;
    std::wstring error_;
    int windowWidth_ = 0;
    int windowHeight_ = 0;
    Target hovered_ = Target::None;
    Target pressed_ = Target::None;
};
