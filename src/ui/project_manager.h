#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "render/ui_canvas.h"
#include "ui/text_field.h"

// One project of the Project Manager.
struct ProjectEntry {
    std::wstring file;         // full path of the .ideproj
    std::wstring name;
    std::wstring description;  // may be empty
    std::wstring folder;
    long long opened = 0;      // last opened, in seconds since 1970 (0: unknown)
    long long modified = 0;    // model last written, in seconds since 1970 (0: unknown)
    bool favorite = false;
    bool missing = false;      // the file is no longer where it was
};

// The Project Manager: the screen IdeCAD starts on, in the place of the
// model, as the hub of a game engine. On the left, the views of the list
// (all, favorites, recent) and who is signed in; on the right, the projects
// of this user, with a search, columns that sort, a star to keep a project
// at hand and a menu of what can be done with each one.
// Nothing of the model shows until a project is chosen; called again later
// (command PROJECTMANAGER), it can be left to go back to the open project.
class ProjectManager {
public:
    void Open(std::vector<ProjectEntry> entries, bool canClose);
    // After a change of the list: the same screen, same view and search.
    void SetEntries(std::vector<ProjectEntry> entries);
    void Close() { open_ = false; }
    bool IsOpen() const { return open_; }
    // Who is signed in, shown at the bottom of the side bar.
    void SetAccount(const std::wstring& name, const std::wstring& role) {
        accountName_ = name;
        accountRole_ = role;
    }
    // The project the last result is about, or null.
    const ProjectEntry* Selected() const;
    // A message shown under the list when a project could not be opened.
    void SetError(const std::wstring& error) { error_ = error; }

    void SetWindowSize(int width, int height) {
        windowWidth_ = width;
        windowHeight_ = height;
    }

    // OpenSelected, Remove, Reveal (show in Explorer) and FavoriteChanged are
    // about Selected(); FavoriteChanged tells that its star was switched.
    enum class Result {
        None, Redraw, OpenSelected, New, Browse, Scan, Remove, Reveal, FavoriteChanged, Close
    };
    Result OnMouseMove(int x, int y);
    Result OnMouseDown(int x, int y);
    Result OnMouseUp(int x, int y);
    Result OnWheel(double notches);
    Result OnChar(wchar_t character);  // typing searches
    Result OnKey(WPARAM key);          // arrows, Enter, Esc, and the keys of the search
    // The caret of the search blinks: to call at each half-period.
    Result OnBlink() {
        caretLit_ = !caretLit_;
        return Result::Redraw;
    }
    // True over the search: the mouse shows the text cursor there.
    bool OverText(int x, int y) const;

    void Draw(UiCanvas& canvas) const;

private:
    enum class View { All, Favorites, Recent, Count };
    enum class Column { Name, Modified, Opened };
    struct Target {
        enum class Kind {
            None, View, New, Browse, Scan, Back, Search, Header, Row, Star, More, MenuItem
        } kind = Kind::None;
        int index = 0;  // view, column, row in the visible list, or item of the menu
        bool operator==(const Target& other) const {
            return kind == other.kind && index == other.index;
        }
    };
    struct Rect {
        float left = 0, top = 0, right = 0, bottom = 0;
        bool Contains(int x, int y) const {
            return x >= left && x < right && y >= top && y < bottom;
        }
        float Width() const { return right - left; }
    };

    Rect Main() const;  // everything right of the side bar, inside its margins
    Rect ViewRect(int view) const;
    Rect ButtonRect(Target::Kind kind) const;
    Rect SearchBox() const;
    Rect ListRect() const;
    Rect RowRect(int row) const;        // in the visible list, scrolled
    Rect MoreRect(int row) const;
    Rect MenuRect() const;
    Rect MenuItemRect(int item) const;
    // Left edge of a column, and whether there is room to show it.
    float ColumnLeft(Column column) const;
    bool ShowsModified() const;
    Target HitTest(int x, int y) const;

    // Works out which projects the view and the search let through, in the
    // order of the sorted column. Keeps the selection when it is still there.
    void Refresh();
    int CountIn(View view) const;
    bool InView(const ProjectEntry& entry, View view) const;
    float MaxScroll() const;
    void SelectVisible(int row);  // and scrolls to show it
    int SelectedRow() const;      // row of selected_ in the visible list, or -1
    void DrawRow(UiCanvas& canvas, int row) const;
    void DrawMenu(UiCanvas& canvas) const;
    void DrawEmpty(UiCanvas& canvas) const;

    bool open_ = false;
    bool canClose_ = false;
    std::vector<ProjectEntry> entries_;
    std::vector<int> visible_;  // positions in entries_, filtered and sorted
    int selected_ = -1;         // position in entries_
    View view_ = View::All;
    Column sortColumn_ = Column::Opened;
    bool sortDescending_ = true;
    TextField search_{80};
    bool searching_ = false;  // selecting with the mouse in the search
    bool caretLit_ = true;
    int menuRow_ = -1;        // row whose menu is open, in the visible list
    float scroll_ = 0.0f;     // how far the list is moved up, in pixels
    std::wstring error_;
    std::wstring accountName_;
    std::wstring accountRole_;
    int windowWidth_ = 0;
    int windowHeight_ = 0;
    Target hovered_;
    Target pressed_;
    DWORD lastPressTime_ = 0;  // to tell a double-click on a row
    int lastPressRow_ = -1;
};
