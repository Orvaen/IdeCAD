#include "ui/project_manager.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <cwchar>
#include <cwctype>
#include <initializer_list>
#include <utility>

#include "ui/icons.h"
#include "ui/ribbon.h"
#include "ui/theme.h"

namespace {

const float kSidebarWidth = 216.0f;
const float kMargin = 32.0f;       // around the main area
const float kHeaderHeight = 74.0f; // title and the buttons that bring a project in
const float kSearchHeight = 34.0f;
const float kColumnsHeight = 30.0f; // the names of the columns
const float kRowHeight = 64.0f;
const float kTileSize = 40.0f;
const float kDateColumn = 148.0f;  // width of "Modified" and of "Last opened"
const float kMoreColumn = 44.0f;   // the "..." at the end of a row
const float kMenuWidth = 224.0f;
const float kMenuItemHeight = 32.0f;
const float kViewHeight = 34.0f;

const long long kRecentSeconds = 7 * 86400;  // what the "Recent" view keeps

const COLORREF& kSidebar = theme::kSidebar;
const COLORREF kErrorColor = RGB(0xE8, 0x6A, 0x6A);
const COLORREF kStarColor = RGB(0xF2, 0xC1, 0x4E);
// The tile of a project takes one of these, always the same for a name.
const COLORREF kTileColors[] = {RGB(0x6E, 0x56, 0x9F), RGB(0x2F, 0x7D, 0x95), RGB(0x3F, 0x8F, 0x6B),
                                RGB(0xB0, 0x6A, 0x3B), RGB(0xA8, 0x4F, 0x6E), RGB(0x4E, 0x68, 0xB5)};

// Glyphs of "Segoe Fluent Icons".
const wchar_t kGlyphSearch[] = L"\uE721";
const wchar_t kGlyphStar[] = L"\uE734";
const wchar_t kGlyphStarFilled[] = L"\uE735";
const wchar_t kGlyphMore[] = L"\uE712";
const wchar_t kGlyphBack[] = L"\uE72B";
const wchar_t kGlyphUp[] = L"\uE70E";
const wchar_t kGlyphDown[] = L"\uE70D";
const wchar_t kGlyphAll[] = L"\uE8FD";
const wchar_t kGlyphRecent[] = L"\uE81C";
const wchar_t kGlyphOpen[] = L"\uE8E5";
const wchar_t kGlyphFolder[] = L"\uE838";
const wchar_t kGlyphRemove[] = L"\uE74D";
const wchar_t kGlyphAdd[] = L"\uE710";

const wchar_t* const kViewNames[] = {L"Tous les projets", L"Favoris", L"R\u00E9cents"};
const wchar_t* const kViewGlyphs[] = {kGlyphAll, kGlyphStar, kGlyphRecent};
const wchar_t* const kMenuNames[] = {L"Ouvrir", L"Afficher dans l'Explorateur",
                                     L"Retirer de la liste"};
const wchar_t* const kMenuGlyphs[] = {kGlyphOpen, kGlyphFolder, kGlyphRemove};
const int kMenuItems = 3;

std::wstring Lower(std::wstring text) {
    for (wchar_t& c : text) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return text;
}

// The first letters of the first two words: "Unite de traitement" -> "UD".
std::wstring Initials(const std::wstring& name) {
    std::wstring initials;
    bool atWordStart = true;
    for (const wchar_t c : name) {
        if (c == L' ' || c == L'.' || c == L'-' || c == L'_') {
            atWordStart = true;
        } else if (atWordStart) {
            initials.push_back(static_cast<wchar_t>(std::towupper(c)));
            atWordStart = false;
            if (initials.size() == 2) {
                break;
            }
        }
    }
    return initials;
}

COLORREF TileColor(const std::wstring& name) {
    unsigned hash = 2166136261u;
    for (const wchar_t c : name) {
        hash = (hash ^ static_cast<unsigned>(c)) * 16777619u;
    }
    return kTileColors[hash % (sizeof(kTileColors) / sizeof(kTileColors[0]))];
}

// "5 minutes ago", "yesterday", then the date: how long ago matters more
// than the exact minute in a list of projects.
std::wstring Ago(long long when) {
    if (when <= 0) {
        return L"-";
    }
    const long long now = static_cast<long long>(std::time(nullptr));
    const long long seconds = std::max(now - when, 0LL);
    if (seconds < 60) {
        return L"\u00C0 l'instant";
    }
    if (seconds < 3600) {
        const long long minutes = seconds / 60;
        return L"Il y a " + std::to_wstring(minutes) +
               (minutes == 1 ? L" minute" : L" minutes");
    }
    if (seconds < 86400) {
        const long long hours = seconds / 3600;
        return L"Il y a " + std::to_wstring(hours) + (hours == 1 ? L" heure" : L" heures");
    }
    if (seconds < 2 * 86400) {
        return L"Hier";
    }
    if (seconds < 30 * 86400) {
        return L"Il y a " + std::to_wstring(seconds / 86400) + L" jours";
    }
    const std::time_t time = static_cast<std::time_t>(when);
    std::tm date = {};
    if (localtime_s(&date, &time) != 0) {
        return L"-";
    }
    static const wchar_t* const months[] = {
        L"janv.", L"f\u00E9vr.", L"mars", L"avr.", L"mai", L"juin",
        L"juil.", L"ao\u00FBt", L"sept.", L"oct.", L"nov.", L"d\u00E9c."};
    return std::to_wstring(date.tm_mday) + L" " + months[date.tm_mon] + L" " +
           std::to_wstring(date.tm_year + 1900);
}

TextStyle Glyph(float size) {
    TextStyle style;
    style.icons = true;
    style.size = size;
    style.horizontal = TextStyle::Align::Center;
    return style;
}

}  // namespace

void ProjectManager::Open(std::vector<ProjectEntry> entries, bool canClose) {
    canClose_ = canClose;
    open_ = true;
    view_ = View::All;
    sortColumn_ = Column::Opened;
    sortDescending_ = true;
    search_.SetText(L"");
    searching_ = false;
    caretLit_ = true;
    menuRow_ = -1;
    scroll_ = 0.0f;
    error_.clear();
    hovered_ = pressed_ = Target();
    lastPressRow_ = -1;
    selected_ = -1;
    entries_ = std::move(entries);
    Refresh();
    // The most recent project is ready to be opened with Enter.
    if (!visible_.empty()) {
        selected_ = visible_.front();
    }
}

void ProjectManager::SetEntries(std::vector<ProjectEntry> entries) {
    const std::wstring kept = Selected() ? Selected()->file : std::wstring();
    entries_ = std::move(entries);
    selected_ = -1;
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
        if (!kept.empty() && entries_[i].file == kept) {
            selected_ = i;
        }
    }
    menuRow_ = -1;
    Refresh();
}

const ProjectEntry* ProjectManager::Selected() const {
    return selected_ >= 0 && selected_ < static_cast<int>(entries_.size()) ? &entries_[selected_]
                                                                           : nullptr;
}

bool ProjectManager::InView(const ProjectEntry& entry, View view) const {
    switch (view) {
        case View::Favorites:
            return entry.favorite;
        case View::Recent:
            return entry.opened > 0 &&
                   static_cast<long long>(std::time(nullptr)) - entry.opened <= kRecentSeconds;
        default:
            return true;
    }
}

int ProjectManager::CountIn(View view) const {
    int count = 0;
    for (const ProjectEntry& entry : entries_) {
        count += InView(entry, view) ? 1 : 0;
    }
    return count;
}

void ProjectManager::Refresh() {
    const std::wstring wanted = Lower(search_.Text());
    visible_.clear();
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
        const ProjectEntry& entry = entries_[i];
        if (!InView(entry, view_)) {
            continue;
        }
        if (!wanted.empty() && Lower(entry.name).find(wanted) == std::wstring::npos &&
            Lower(entry.description).find(wanted) == std::wstring::npos &&
            Lower(entry.folder).find(wanted) == std::wstring::npos) {
            continue;
        }
        visible_.push_back(i);
    }
    std::stable_sort(visible_.begin(), visible_.end(), [&](int a, int b) {
        const ProjectEntry& first = entries_[sortDescending_ ? b : a];
        const ProjectEntry& second = entries_[sortDescending_ ? a : b];
        switch (sortColumn_) {
            case Column::Name:     return _wcsicmp(first.name.c_str(), second.name.c_str()) < 0;
            case Column::Modified: return first.modified < second.modified;
            default:               return first.opened < second.opened;
        }
    });
    // A project the view no longer shows cannot stay selected.
    if (SelectedRow() < 0) {
        selected_ = visible_.empty() ? -1 : visible_.front();
    }
    menuRow_ = -1;
    scroll_ = std::clamp(scroll_, 0.0f, MaxScroll());
}

int ProjectManager::SelectedRow() const {
    for (int row = 0; row < static_cast<int>(visible_.size()); ++row) {
        if (visible_[row] == selected_) {
            return row;
        }
    }
    return -1;
}

// --- Where things are -------------------------------------------------------

ProjectManager::Rect ProjectManager::Main() const {
    const float top = static_cast<float>(Ribbon::kTitleHeight);
    const float left = kSidebarWidth + kMargin;
    return {left, top, std::max(static_cast<float>(windowWidth_) - kMargin, left + 240.0f),
            static_cast<float>(windowHeight_)};
}

ProjectManager::Rect ProjectManager::ViewRect(int view) const {
    const float top = Ribbon::kTitleHeight + 86.0f + view * (kViewHeight + 2.0f);
    return {10.0f, top, kSidebarWidth - 10.0f, top + kViewHeight};
}

ProjectManager::Rect ProjectManager::ButtonRect(Target::Kind kind) const {
    const Rect main = Main();
    const float top = main.top + 24.0f;
    switch (kind) {
        case Target::Kind::New:
            return {main.right - 136.0f, top, main.right, top + 34.0f};
        case Target::Kind::Browse:
            return {main.right - 136.0f - 10.0f - 100.0f, top, main.right - 146.0f, top + 34.0f};
        case Target::Kind::Scan:
            return {main.right - 256.0f - 10.0f - 136.0f, top, main.right - 256.0f, top + 34.0f};
        case Target::Kind::Back:
            return {main.left - 6.0f, top + 1.0f, main.left + 26.0f, top + 33.0f};
        default:
            return {};
    }
}

ProjectManager::Rect ProjectManager::SearchBox() const {
    const Rect main = Main();
    const float top = main.top + kHeaderHeight + 8.0f;
    return {main.left, top, main.right, top + kSearchHeight};
}

ProjectManager::Rect ProjectManager::ListRect() const {
    const Rect main = Main();
    const float top = SearchBox().bottom + 14.0f + kColumnsHeight;
    // Room is kept under the list for a message.
    return {main.left, top, main.right, std::max(main.bottom - 44.0f, top + kRowHeight)};
}

ProjectManager::Rect ProjectManager::RowRect(int row) const {
    const Rect list = ListRect();
    const float top = list.top + row * kRowHeight - scroll_;
    return {list.left, top, list.right, top + kRowHeight};
}

ProjectManager::Rect ProjectManager::MoreRect(int row) const {
    const Rect box = RowRect(row);
    return {box.right - kMoreColumn + 4.0f, box.top + 16.0f, box.right - 8.0f, box.bottom - 16.0f};
}

// Under the "..." of its row, or above it when the window ends too soon.
ProjectManager::Rect ProjectManager::MenuRect() const {
    const Rect more = MoreRect(menuRow_);
    const float height = kMenuItems * kMenuItemHeight + 8.0f;
    float top = more.bottom + 4.0f;
    if (top + height > windowHeight_ - 8.0f) {
        top = more.top - 4.0f - height;
    }
    return {more.right - kMenuWidth, top, more.right, top + height};
}

ProjectManager::Rect ProjectManager::MenuItemRect(int item) const {
    const Rect menu = MenuRect();
    const float top = menu.top + 4.0f + item * kMenuItemHeight;
    return {menu.left + 4.0f, top, menu.right - 4.0f, top + kMenuItemHeight};
}

bool ProjectManager::ShowsModified() const {
    return Main().Width() >= 620.0f;  // a narrow window keeps the name readable
}

float ProjectManager::ColumnLeft(Column column) const {
    const float right = Main().right - kMoreColumn;
    switch (column) {
        case Column::Opened:   return right - kDateColumn;
        case Column::Modified: return right - 2 * kDateColumn;
        default:               return Main().left + 16.0f;
    }
}

float ProjectManager::MaxScroll() const {
    const Rect list = ListRect();
    return std::max(visible_.size() * kRowHeight - (list.bottom - list.top), 0.0f);
}

ProjectManager::Target ProjectManager::HitTest(int x, int y) const {
    using Kind = Target::Kind;
    if (menuRow_ >= 0) {
        for (int item = 0; item < kMenuItems; ++item) {
            if (MenuItemRect(item).Contains(x, y)) {
                return {Kind::MenuItem, item};
            }
        }
        if (MenuRect().Contains(x, y)) {
            return {};
        }
    }
    for (int view = 0; view < static_cast<int>(View::Count); ++view) {
        if (ViewRect(view).Contains(x, y)) {
            return {Kind::View, view};
        }
    }
    for (const Kind kind : {Kind::New, Kind::Browse, Kind::Scan}) {
        if (ButtonRect(kind).Contains(x, y)) {
            return {kind, 0};
        }
    }
    if (canClose_ && ButtonRect(Kind::Back).Contains(x, y)) {
        return {Kind::Back, 0};
    }
    if (SearchBox().Contains(x, y)) {
        return {Kind::Search, 0};
    }
    const Rect list = ListRect();
    if (y >= list.top - kColumnsHeight && y < list.top && x >= list.left && x < list.right) {
        if (x >= ColumnLeft(Column::Opened) && x < list.right - kMoreColumn) {
            return {Kind::Header, static_cast<int>(Column::Opened)};
        }
        if (ShowsModified() && x >= ColumnLeft(Column::Modified) && x < ColumnLeft(Column::Opened)) {
            return {Kind::Header, static_cast<int>(Column::Modified)};
        }
        if (x < ColumnLeft(ShowsModified() ? Column::Modified : Column::Opened)) {
            return {Kind::Header, static_cast<int>(Column::Name)};
        }
        return {};
    }
    if (list.Contains(x, y)) {
        const int row = static_cast<int>((y - list.top + scroll_) / kRowHeight);
        if (row >= 0 && row < static_cast<int>(visible_.size())) {
            if (MoreRect(row).Contains(x, y)) {
                return {Kind::More, row};
            }
            if (x < list.left + 44.0f) {
                return {Kind::Star, row};
            }
            return {Kind::Row, row};
        }
    }
    return {};
}

bool ProjectManager::OverText(int x, int y) const {
    return menuRow_ < 0 && SearchBox().Contains(x, y);
}

void ProjectManager::SelectVisible(int row) {
    if (visible_.empty()) {
        selected_ = -1;
        return;
    }
    row = std::clamp(row, 0, static_cast<int>(visible_.size()) - 1);
    selected_ = visible_[row];
    const Rect list = ListRect();
    const float top = row * kRowHeight;
    scroll_ = std::min(scroll_, top);
    scroll_ = std::max(scroll_, top + kRowHeight - (list.bottom - list.top));
    scroll_ = std::clamp(scroll_, 0.0f, MaxScroll());
}

// --- Mouse and keyboard ------------------------------------------------------

ProjectManager::Result ProjectManager::OnMouseMove(int x, int y) {
    if (searching_) {
        search_.OnMouseDrag(x);
        caretLit_ = true;
        return Result::Redraw;
    }
    const Target target = HitTest(x, y);
    if (target == hovered_) {
        return Result::None;
    }
    hovered_ = target;
    return Result::Redraw;
}

ProjectManager::Result ProjectManager::OnMouseDown(int x, int y) {
    using Kind = Target::Kind;
    pressed_ = HitTest(x, y);
    if (menuRow_ >= 0 && pressed_.kind != Kind::MenuItem) {
        // A click elsewhere only closes the menu.
        const bool sameMore = pressed_.kind == Kind::More && pressed_.index == menuRow_;
        menuRow_ = -1;
        if (pressed_.kind != Kind::More || sameMore) {
            pressed_ = Target();
            return Result::Redraw;
        }
    }
    switch (pressed_.kind) {
        case Kind::Search:
            search_.OnMouseDown(x);
            searching_ = true;
            caretLit_ = true;
            break;
        case Kind::Row: {
            // A row is selected as soon as it is pressed; pressed twice, it opens.
            const DWORD now = GetTickCount();
            const bool doubleClick = lastPressRow_ == pressed_.index && lastPressTime_ != 0 &&
                                     now - lastPressTime_ <= GetDoubleClickTime();
            lastPressTime_ = doubleClick ? 0 : now;
            lastPressRow_ = pressed_.index;
            SelectVisible(pressed_.index);
            error_.clear();
            if (doubleClick && Selected() && !Selected()->missing) {
                pressed_ = Target();
                return Result::OpenSelected;
            }
            break;
        }
        case Kind::Star:
        case Kind::More:
            SelectVisible(pressed_.index);
            break;
        default:
            break;
    }
    return Result::Redraw;
}

ProjectManager::Result ProjectManager::OnMouseUp(int x, int y) {
    using Kind = Target::Kind;
    searching_ = false;
    const Target target = HitTest(x, y);
    const bool clicked = target.kind != Kind::None && target == pressed_;
    const Target pressed = pressed_;
    pressed_ = Target();
    if (!clicked) {
        return Result::Redraw;
    }
    switch (pressed.kind) {
        case Kind::View:
            view_ = static_cast<View>(pressed.index);
            scroll_ = 0.0f;
            error_.clear();
            Refresh();
            return Result::Redraw;
        case Kind::New:
            return Result::New;
        case Kind::Browse:
            return Result::Browse;
        case Kind::Scan:
            return Result::Scan;
        case Kind::Back:
            return Result::Close;
        case Kind::Header: {
            const Column column = static_cast<Column>(pressed.index);
            if (column == sortColumn_) {
                sortDescending_ = !sortDescending_;
            } else {
                sortColumn_ = column;
                sortDescending_ = column != Column::Name;  // names from A, dates from the latest
            }
            Refresh();
            return Result::Redraw;
        }
        case Kind::Star:
            if (selected_ >= 0) {
                entries_[selected_].favorite = !entries_[selected_].favorite;
                return Result::FavoriteChanged;
            }
            return Result::Redraw;
        case Kind::More:
            menuRow_ = pressed.index;
            return Result::Redraw;
        case Kind::MenuItem:
            menuRow_ = -1;
            if (pressed.index == 0) {
                return Selected() && !Selected()->missing ? Result::OpenSelected : Result::Redraw;
            }
            return pressed.index == 1 ? Result::Reveal : Result::Remove;
        default:
            return Result::Redraw;
    }
}

ProjectManager::Result ProjectManager::OnWheel(double notches) {
    const float before = scroll_;
    scroll_ = std::clamp(scroll_ - static_cast<float>(notches) * kRowHeight, 0.0f, MaxScroll());
    if (scroll_ == before) {
        return Result::None;
    }
    menuRow_ = -1;  // its row moved away
    return Result::Redraw;
}

ProjectManager::Result ProjectManager::OnChar(wchar_t character) {
    // Everything typed goes to the search: no need to click it first.
    const std::wstring before = search_.Text();
    if (!search_.OnChar(character)) {
        return Result::None;
    }
    caretLit_ = true;
    if (search_.Text() != before) {
        scroll_ = 0.0f;
        error_.clear();
        Refresh();
    }
    return Result::Redraw;
}

ProjectManager::Result ProjectManager::OnKey(WPARAM key) {
    switch (key) {
        case VK_UP:
        case VK_DOWN: {
            if (visible_.empty()) {
                return Result::None;
            }
            const int row = SelectedRow();
            SelectVisible(row < 0 ? 0 : row + (key == VK_UP ? -1 : 1));
            menuRow_ = -1;
            error_.clear();
            return Result::Redraw;
        }
        case VK_RETURN:
            return Selected() && !Selected()->missing ? Result::OpenSelected : Result::None;
        case VK_ESCAPE:
            // From the most recent thing to the oldest.
            if (menuRow_ >= 0) {
                menuRow_ = -1;
                return Result::Redraw;
            }
            if (!search_.Text().empty()) {
                search_.SetText(L"");
                Refresh();
                return Result::Redraw;
            }
            return canClose_ ? Result::Close : Result::None;
        default: {
            // Arrows left and right, Home, End, Delete: the search.
            const std::wstring before = search_.Text();
            if (search_.OnKey(key)) {
                caretLit_ = true;
                if (search_.Text() != before) {
                    Refresh();
                }
                return Result::Redraw;
            }
            return Result::None;
        }
    }
}

// --- Drawing -------------------------------------------------------------------

void ProjectManager::DrawRow(UiCanvas& canvas, int row) const {
    using Kind = Target::Kind;
    const Rect box = RowRect(row);
    const ProjectEntry& entry = entries_[visible_[row]];
    const bool selected = visible_[row] == selected_;
    const bool rowHovered = (hovered_.kind == Kind::Row || hovered_.kind == Kind::Star ||
                             hovered_.kind == Kind::More) && hovered_.index == row;
    if (selected || rowHovered || menuRow_ == row) {
        canvas.FillRoundedRect(box.left, box.top + 2.0f, box.right, box.bottom - 2.0f, 8.0f,
                               selected ? theme::kPanel : theme::kPanelTitle);
    }

    // The star: always shown on a favorite, on the others only when pointed at.
    const bool starHot = hovered_.kind == Kind::Star && hovered_.index == row;
    if (entry.favorite || rowHovered) {
        canvas.Text(entry.favorite ? kGlyphStarFilled : kGlyphStar, box.left + 10.0f, box.top,
                    box.left + 40.0f, box.bottom,
                    entry.favorite ? kStarColor : (starHot ? theme::kText : theme::kTextDim),
                    Glyph(14.0f));
    }

    // The tile of the project: its initials on its color.
    const float tileLeft = box.left + 48.0f;
    const float tileTop = box.top + (kRowHeight - kTileSize) / 2.0f;
    canvas.FillRoundedRect(tileLeft, tileTop, tileLeft + kTileSize, tileTop + kTileSize, 9.0f,
                           entry.missing ? theme::kHover : TileColor(entry.name));
    TextStyle initials;
    initials.size = 14.0f;
    initials.bold = true;
    initials.horizontal = TextStyle::Align::Center;
    canvas.Text(Initials(entry.name), tileLeft, tileTop, tileLeft + kTileSize, tileTop + kTileSize,
                entry.missing ? theme::kTextDim : RGB(0xFF, 0xFF, 0xFF), initials);

    // Name, then where it is; a description comes first when there is one.
    const float textLeft = tileLeft + kTileSize + 14.0f;
    const float textRight =
        ColumnLeft(ShowsModified() ? Column::Modified : Column::Opened) - 16.0f;
    TextStyle name;
    name.size = 14.0f;
    name.bold = true;
    TextStyle small;
    small.size = 12.0f;
    canvas.PushClip(textLeft, box.top, textRight, box.bottom);
    canvas.Text(entry.name, textLeft, box.top + 11.0f, textLeft + 2000.0f, box.top + 33.0f,
                entry.missing ? theme::kTextDim : theme::kText, name);
    const std::wstring where =
        entry.description.empty() ? entry.folder : entry.description + L"  \u00B7  " + entry.folder;
    canvas.Text(where, textLeft, box.top + 32.0f, textLeft + 2000.0f, box.top + 52.0f,
                theme::kTextDim, small);
    canvas.PopClip();

    if (entry.missing) {
        canvas.Text(L"Introuvable", ColumnLeft(Column::Opened), box.top, box.right - kMoreColumn,
                    box.bottom, kErrorColor, small);
    } else {
        if (ShowsModified()) {
            canvas.Text(Ago(entry.modified), ColumnLeft(Column::Modified), box.top,
                        ColumnLeft(Column::Opened), box.bottom, theme::kTextDim, small);
        }
        canvas.Text(Ago(entry.opened), ColumnLeft(Column::Opened), box.top,
                    box.right - kMoreColumn, box.bottom, theme::kTextDim, small);
    }

    // The "..." that opens what can be done with the project.
    const Rect more = MoreRect(row);
    const bool moreHot = (hovered_.kind == Kind::More && hovered_.index == row) || menuRow_ == row;
    if (moreHot) {
        canvas.FillRoundedRect(more.left, more.top, more.right, more.bottom, 6.0f, theme::kHover);
    }
    if (rowHovered || selected || menuRow_ == row) {
        canvas.Text(kGlyphMore, more.left, more.top, more.right, more.bottom,
                    moreHot ? theme::kText : theme::kTextDim, Glyph(14.0f));
    }
}

void ProjectManager::DrawMenu(UiCanvas& canvas) const {
    const Rect menu = MenuRect();
    canvas.FillRoundedRect(menu.left, menu.top, menu.right, menu.bottom, 8.0f, theme::kPanel);
    canvas.StrokeRoundedRect(menu.left, menu.top, menu.right, menu.bottom, 8.0f,
                             theme::kSeparator);
    const ProjectEntry* entry = Selected();
    TextStyle label;
    label.size = 12.0f;
    for (int item = 0; item < kMenuItems; ++item) {
        const Rect box = MenuItemRect(item);
        const bool enabled = item != 0 || (entry && !entry->missing);
        const bool hot = enabled && ((hovered_.kind == Target::Kind::MenuItem &&
                                      hovered_.index == item) ||
                                     (pressed_.kind == Target::Kind::MenuItem &&
                                      pressed_.index == item));
        if (hot) {
            canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 5.0f, theme::kHover);
        }
        // Removing is the one thing that is not harmless: it is told apart.
        const COLORREF color =
            !enabled ? theme::kTextDim : (item == 2 ? kErrorColor : theme::kText);
        canvas.Text(kMenuGlyphs[item], box.left + 6.0f, box.top, box.left + 34.0f, box.bottom,
                    color, Glyph(13.0f));
        canvas.Text(kMenuNames[item], box.left + 38.0f, box.top, box.right, box.bottom, color,
                    label);
    }
}

void ProjectManager::DrawEmpty(UiCanvas& canvas) const {
    const Rect list = ListRect();
    const float middle = (list.top + list.bottom) / 2.0f - 20.0f;
    const float center = (list.left + list.right) / 2.0f;
    std::wstring headline = L"Aucun projet pour l'instant";
    std::wstring advice = L"Cr\u00E9ez votre premier projet avec Nouveau projet, ou utilisez "
                          L"Ajouter pour reprendre un projet (.ideproj) d\u00E9j\u00E0 "
                          L"pr\u00E9sent sur cet ordinateur.";
    if (!search_.Text().empty()) {
        headline = L"Aucun projet ne correspond \u00E0 \u201C" + search_.Text() + L"\u201D";
        advice = L"V\u00E9rifiez l'orthographe, ou appuyez sur \u00C9chap pour revoir tous les "
                 L"projets.";
    } else if (view_ == View::Favorites && !entries_.empty()) {
        headline = L"Aucun favori pour l'instant";
        advice = L"Cliquez sur l'\u00E9toile d'un projet pour le garder ici \u00E0 port\u00E9e de "
                 L"main.";
    } else if (view_ == View::Recent && !entries_.empty()) {
        headline = L"Rien d'ouvert cette semaine";
        advice = L"Les projets ouverts ces sept derniers jours apparaissent ici.";
    }
    if (entries_.empty()) {
        DrawAppLogo(canvas, center - 28.0f, middle - 78.0f, 56.0f);
    }
    TextStyle title;
    title.size = 17.0f;
    title.bold = true;
    title.horizontal = TextStyle::Align::Center;
    canvas.Text(headline, list.left, middle, list.right, middle + 28.0f, theme::kText, title);
    TextStyle text;
    text.size = 13.0f;
    text.wrap = true;
    text.horizontal = TextStyle::Align::Center;
    text.vertical = TextStyle::Align::Start;
    canvas.Text(advice, center - 230.0f, middle + 34.0f, center + 230.0f, middle + 90.0f,
                theme::kTextDim, text);
}

void ProjectManager::Draw(UiCanvas& canvas) const {
    if (!open_) {
        return;
    }
    using Kind = Target::Kind;
    const float titleBar = static_cast<float>(Ribbon::kTitleHeight);
    const float width = static_cast<float>(windowWidth_);
    const float height = static_cast<float>(windowHeight_);
    // Everything under the title bar: the model is not shown behind.
    canvas.FillRect(0, titleBar, width, height, theme::kChrome);

    // --- The side bar ---
    canvas.FillRect(0, titleBar, kSidebarWidth, height, kSidebar);
    canvas.Line(kSidebarWidth - 0.5f, titleBar, kSidebarWidth - 0.5f, height, theme::kSeparator);
    DrawAppLogo(canvas, 20.0f, titleBar + 22.0f, 34.0f);
    TextStyle brand;
    brand.size = 16.0f;
    brand.bold = true;
    canvas.Text(L"IdeCAD", 66.0f, titleBar + 20.0f, kSidebarWidth, titleBar + 42.0f, theme::kText,
                brand);
    TextStyle small;
    small.size = 12.0f;
    canvas.Text(L"Gestionnaire de projets", 66.0f, titleBar + 39.0f, kSidebarWidth,
                titleBar + 58.0f, theme::kTextDim, small);

    TextStyle item;
    item.size = 13.0f;
    TextStyle count = small;
    count.horizontal = TextStyle::Align::End;
    for (int view = 0; view < static_cast<int>(View::Count); ++view) {
        const Rect box = ViewRect(view);
        const bool active = static_cast<View>(view) == view_;
        const bool hot = hovered_.kind == Kind::View && hovered_.index == view;
        if (active || hot) {
            canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 6.0f,
                                   active ? theme::kPanel : theme::kPanelTitle);
        }
        const COLORREF color = active ? theme::kText : theme::kTextDim;
        canvas.Text(kViewGlyphs[view], box.left + 8.0f, box.top, box.left + 36.0f, box.bottom,
                    active ? theme::kAccent : theme::kTextDim, Glyph(14.0f));
        canvas.Text(kViewNames[view], box.left + 42.0f, box.top, box.right, box.bottom, color,
                    item);
        canvas.Text(std::to_wstring(CountIn(static_cast<View>(view))), box.left, box.top,
                    box.right - 12.0f, box.bottom, theme::kTextDim, count);
    }

    // Who is signed in, at the bottom.
    if (!accountName_.empty()) {
        const float top = height - 62.0f;
        canvas.Line(0, top - 0.5f, kSidebarWidth - 1.0f, top - 0.5f, theme::kSeparator);
        canvas.FillRoundedRect(18.0f, top + 14.0f, 52.0f, top + 48.0f, 17.0f,
                               theme::kAccentStrong);
        TextStyle initials;
        initials.size = 12.0f;
        initials.bold = true;
        initials.horizontal = TextStyle::Align::Center;
        canvas.Text(Initials(accountName_), 18.0f, top + 14.0f, 52.0f, top + 48.0f, theme::kOnAccent,
                    initials);
        canvas.PushClip(62.0f, top, kSidebarWidth - 10.0f, height);
        TextStyle name;
        name.size = 13.0f;
        name.bold = true;
        canvas.Text(accountName_, 62.0f, top + 12.0f, 600.0f, top + 32.0f, theme::kText, name);
        canvas.Text(accountRole_.empty() ? L"Compte Idem" : accountRole_, 62.0f, top + 30.0f,
                    600.0f, top + 48.0f, theme::kTextDim, small);
        canvas.PopClip();
    }

    // --- The header ---
    const Rect main = Main();
    float titleLeft = main.left;
    if (canClose_) {
        const Rect back = ButtonRect(Kind::Back);
        const bool hot = hovered_.kind == Kind::Back || pressed_.kind == Kind::Back;
        if (hot) {
            canvas.FillRoundedRect(back.left, back.top, back.right, back.bottom, 6.0f,
                                   theme::kHover);
        }
        canvas.Text(kGlyphBack, back.left, back.top, back.right, back.bottom, theme::kText,
                    Glyph(14.0f));
        titleLeft = back.right + 12.0f;
    }
    TextStyle title;
    title.size = 24.0f;
    title.bold = true;
    canvas.Text(kViewNames[static_cast<int>(view_)], titleLeft, main.top + 20.0f, main.right,
                main.top + 62.0f, theme::kText, title);

    TextStyle label;
    label.size = 13.0f;
    for (const Kind kind : {Kind::Scan, Kind::Browse, Kind::New}) {
        const Rect box = ButtonRect(kind);
        const bool primary = kind == Kind::New;
        const bool hot = hovered_.kind == kind || pressed_.kind == kind;
        COLORREF fill = primary ? theme::kAccentStrong : theme::kPanel;
        if (hot) {
            fill = primary ? theme::kAccentHover : theme::kHover;
        }
        canvas.FillRoundedRect(box.left, box.top, box.right, box.bottom, 6.0f, fill);
        if (!primary) {
            canvas.StrokeRoundedRect(box.left + 0.5f, box.top + 0.5f, box.right - 0.5f,
                                     box.bottom - 0.5f, 6.0f, theme::kSeparator);
        }
        TextStyle centered = label;
        centered.horizontal = TextStyle::Align::Center;
        if (primary) {
            canvas.Text(kGlyphAdd, box.left + 10.0f, box.top, box.left + 34.0f, box.bottom,
                        theme::kOnAccent, Glyph(11.0f));
            canvas.Text(L"Nouveau projet", box.left + 22.0f, box.top, box.right, box.bottom,
                        theme::kOnAccent, centered);
        } else {
            canvas.Text(kind == Kind::Scan ? L"Ins\u00E9rer un scan" : L"Ajouter", box.left, box.top, box.right, box.bottom, theme::kText,
                        centered);
        }
    }

    // --- The search ---
    const Rect search = SearchBox();
    canvas.FillRoundedRect(search.left, search.top, search.right, search.bottom, 6.0f,
                           theme::kPanelTitle);
    canvas.StrokeRoundedRect(search.left + 0.5f, search.top + 0.5f, search.right - 0.5f,
                             search.bottom - 0.5f, 6.0f, theme::kSeparator);
    canvas.Text(kGlyphSearch, search.left + 6.0f, search.top, search.left + 36.0f, search.bottom,
                theme::kTextDim, Glyph(13.0f));
    if (search_.Text().empty()) {
        canvas.Text(L"Rechercher un projet", search.left + 38.0f, search.top, search.right,
                    search.bottom, theme::kTextDim, label);
    }
    search_.Draw(canvas, search.left + 30.0f, search.top, search.right - 4.0f, search.bottom, true,
                 caretLit_);

    // --- The names of the columns ---
    const Rect list = ListRect();
    const float columnsTop = list.top - kColumnsHeight;
    TextStyle column;
    column.size = 11.0f;
    column.bold = true;
    const auto header = [&](Column which, const wchar_t* text, float left) {
        const bool sorted = sortColumn_ == which;
        const bool hot = hovered_.kind == Kind::Header && hovered_.index == static_cast<int>(which);
        const COLORREF color = sorted || hot ? theme::kText : theme::kTextDim;
        canvas.Text(text, left, columnsTop, left + 200.0f, list.top, color, column);
        if (sorted) {
            const float arrow = left + canvas.TextWidth(text, column) + 4.0f;
            canvas.Text(sortDescending_ ? kGlyphDown : kGlyphUp, arrow, columnsTop, arrow + 14.0f,
                        list.top, theme::kTextDim, Glyph(8.0f));
        }
    };
    header(Column::Name, L"NOM", ColumnLeft(Column::Name) + 32.0f);
    if (ShowsModified()) {
        header(Column::Modified, L"MODIFI\u00C9", ColumnLeft(Column::Modified));
    }
    header(Column::Opened, L"DERNI\u00C8RE OUVERTURE", ColumnLeft(Column::Opened));
    canvas.Line(list.left, list.top - 0.5f, list.right, list.top - 0.5f, theme::kSeparator);

    // --- The projects ---
    if (visible_.empty()) {
        DrawEmpty(canvas);
    } else {
        canvas.PushClip(list.left, list.top, list.right, list.bottom);
        for (int row = 0; row < static_cast<int>(visible_.size()); ++row) {
            const Rect box = RowRect(row);
            if (box.bottom >= list.top && box.top <= list.bottom) {
                DrawRow(canvas, row);
            }
        }
        canvas.PopClip();
    }

    if (!error_.empty()) {
        canvas.Text(error_, list.left, list.bottom + 6.0f, list.right, height - 10.0f, kErrorColor,
                    small);
    }
    if (menuRow_ >= 0) {
        DrawMenu(canvas);
    }
}
