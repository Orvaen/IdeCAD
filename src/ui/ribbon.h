#pragma once

#include <string>
#include <vector>

#include "render/ui_canvas.h"
#include "ui/icons.h"

// The band at the top of the window, laid out like AutoCAD's ribbon: a title
// bar, a row of tabs, and for the active tab a row of panels, each holding
// large buttons with an icon and a label, and possibly a drop-down list.

// What a click on the ribbon asks for.
struct RibbonAction {
    std::wstring command;  // empty: nothing to run
    int choice = -1;       // for a drop-down list: position of the chosen item
};

class Ribbon {
public:
    static constexpr int kTitleHeight = 32;   // title bar (also moves the window)
    static constexpr int kTabHeight = 26;
    static constexpr int kPanelHeight = 92;   // buttons, then the panel's name
    static constexpr int kHeight = kTitleHeight + kTabHeight + kPanelHeight;

    Ribbon();

    // Mouse input, in pixels of the window. The "On..." functions return true
    // when the look of the ribbon changed and it must be redrawn.
    bool OnMouseMove(int x, int y);
    bool OnMouseLeave();
    bool OnMouseDown(int x, int y);
    RibbonAction OnMouseUp(int x, int y);

    // True when the ribbon handles the mouse at this place: over the ribbon
    // itself, or over a list it has opened on top of the view.
    bool Covers(int x, int y) const;
    bool HasOpenList() const { return openPanel_ >= 0; }
    // Returns true when a list was open.
    bool CloseList();

    void Draw(UiCanvas& canvas, int windowWidth, const std::wstring& title) const;

private:
    struct Button {
        std::wstring label;
        Icon icon;
        std::wstring command;  // what clicking it types on the command line
    };
    // A box showing the current choice; clicking it opens the list of items.
    struct Dropdown {
        std::wstring command;
        std::vector<std::wstring> items;
        int selected = 0;
        // A long list is laid out in columns of this many items; 0: one column.
        int rows = 0;
    };
    struct Panel {
        std::wstring title;
        std::vector<Button> buttons;
        std::vector<Dropdown> dropdowns;  // none or one, after the buttons
    };
    struct Rect {
        int left = 0, top = 0, right = 0, bottom = 0;
        bool Contains(int x, int y) const {
            return x >= left && x < right && y >= top && y < bottom;
        }
    };
    struct Tab {
        std::wstring title;
        std::vector<Panel> panels;
    };
    // Something the mouse can point at: a tab, or in the active tab a button,
    // the box of a drop-down list or an item of the list that is open.
    struct Target {
        enum class Kind { None, Tab, Button, Dropdown, Item } kind = Kind::None;
        int panel = 0;  // for all but a tab
        int index = 0;  // tab, button in its panel, or item in the list
        bool operator==(const Target& other) const {
            return kind == other.kind && panel == other.panel && index == other.index;
        }
        bool operator!=(const Target& other) const { return !(*this == other); }
    };

    Target HitTest(int x, int y) const;
    static int PanelWidth(const Panel& panel);
    // Where the box of a panel's drop-down is, and its list once open.
    Rect DropdownBox(int panel) const;
    Rect ListBox(int panel) const;
    // Rows and columns the open list of a panel is laid out in.
    int ListRows(int panel) const;
    int ListColumns(int panel) const;
    void DrawDropdown(UiCanvas& canvas, int panel) const;
    void DrawOpenList(UiCanvas& canvas) const;
    static int TabWidth(const Tab& tab);

    std::vector<Tab> tabs_;
    int activeTab_ = 0;
    int openPanel_ = -1;  // panel whose list is open, in the active tab
    Target hovered_;
    Target pressed_;
};
