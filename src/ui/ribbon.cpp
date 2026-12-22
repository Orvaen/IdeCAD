#include "ui/ribbon.h"

#include <algorithm>
#include <initializer_list>

#include "model/pipe_catalog.h"
#include "model/steel.h"
#include "ui/theme.h"

namespace {

const int kButtonWidth = 70;
const int kPanelPadding = 4;      // around the buttons of a panel
const int kPanelTitleHeight = 18;
const int kMinPanelWidth = 96;
const int kTabPadding = 14;       // on each side of a tab's name
const int kTabCharWidth = 7;      // rough width of one letter of a tab's name
const int kFirstTabLeft = 8;

const int kDropdownWidth = 96;
const int kDropdownHeight = 24;
const int kDropdownMargin = 8;    // on each side of the box
const int kDropdownTop = 12;      // below the top of the panel
const int kListItemHeight = 22;

const float kLogoLeft = 10.0f;  // the badge in the title bar
const float kLogoSize = 20.0f;

const int kTabsTop = Ribbon::kTitleHeight;
const int kPanelsTop = Ribbon::kTitleHeight + Ribbon::kTabHeight;
const int kButtonsHeight = Ribbon::kPanelHeight - kPanelTitleHeight;

}  // namespace

Ribbon::Ribbon() {
    Dropdown pipeSize{L"PIPESIZE", {}, DefaultPipeSize(), 13};
    for (const PipeSize& size : PipeSizes()) {
        pipeSize.items.push_back(size.name);
    }

    Dropdown pipeColor{L"PIPECOLOR", {L"Lilas", L"Magenta", L"Rouge", L"Orange", L"Jaune", L"Vert",
                                      L"Bleu", L"Gris"}, 0};
    Dropdown equipmentKind{L"EQUIPKIND", {L"R\u00E9servoir", L"Pompe", L"Ballon horizontal"}, 0};

    // Command names are the ones typed on the command line.
    tabs_ = {
        {L"D\u00E9but",
         {
             {L"Projet",
              {{L"Projets", Icon::ProjectList, L"PROJECTMANAGER"},
               {L"Nouveau", Icon::ProjectNew, L"PROJECTNEW"},
               {L"Ouvrir", Icon::ProjectOpen, L"PROJECTOPEN"},
               {L"Enregistrer", Icon::ProjectSave, L"QSAVE"}}},
             {L"Insertion de pi\u00E8ces",
              {{L"Tracer tuyau", Icon::RoutePipe, L"PLANTPIPEADD"},
               {L"Vanne", Icon::Valve, L"PLANTVALVE"}},
              {pipeSize}},
             {L"Couleur de ligne", {}, {pipeColor}},
             {L"\u00C9quipement",
              {{L"Cr\u00E9er", Icon::Equipment, L"PLANTEQUIPMENTCREATE"}},
              {equipmentKind}},
             {L"Modifier",
         {{L"D\u00E9placer", Icon::Move, L"MOVE"}, {L"Effacer", Icon::Erase, L"ERASE"}}},
             {L"Vue",
              {{L"Dessus", Icon::ViewTop, L"VIEWTOP"},
               {L"Face", Icon::ViewFront, L"VIEWFRONT"},
               {L"Droite", Icon::ViewRight, L"VIEWRIGHT"},
               {L"Iso SO", Icon::ViewSwIsometric, L"VIEWSWISO"},
               {L"Iso SE", Icon::ViewSeIsometric, L"VIEWSEISO"}}},
             {L"Navigation", {{L"Zoom \u00E9tendu", Icon::ZoomExtents, L"ZOOMEXTENTS"}}},
             {L"Param\u00E8tres", {{L"Options", Icon::Options, L"OPTIONS"}}},
         }},
    };
    // The other tabs of Plant 3D, empty until their features exist.
    for (const wchar_t* name : {L"Isos", L"Structure", L"Analyse", L"Mod\u00E9lisation",
                                L"Visualiser", L"Insertion", L"Annoter", L"G\u00E9rer",
                                L"Sortie"}) {
        tabs_.push_back({name, {}});
    }
    tabs_[1].panels = {
        {L"Cr\u00E9ation d'isos", {{L"Iso rapide", Icon::QuickIso, L"PLANTQUICKISO"}}}};

    tabs_[6].panels = {
        {L"Nuage de points", {{L"Importer scan", Icon::PointCloud, L"SCANATTACH"},
          {L"D\u00E9placer scan", Icon::PointCloud, L"SCANMOVE"},
          {L"Mesurer", Icon::ZoomExtents, L"DIST"}}}};

    Dropdown steelProfile{L"STEELPROFILE", {}, DefaultSteelProfile(), kSteelProfilesPerFamily};
    for (const SteelProfile& profile : SteelProfiles()) {
        steelProfile.items.push_back(profile.name);
    }
    Dropdown steelMaterial{L"STEELMATERIAL", {}, kDefaultSteelMaterial};
    for (const SteelMaterial& material : kSteelMaterials) {
        steelMaterial.items.push_back(material.name);
    }
    tabs_[2].panels = {
        {L"Barres",
         {{L"Poutre", Icon::SteelBeam, L"STEELBEAM"},
          {L"Poteau", Icon::SteelColumn, L"STEELCOLUMN"},
          {L"Relier", Icon::SteelBeam, L"STEELLINK"}},
         {steelProfile}},
        {L"Mat\u00E9riau", {}, {steelMaterial}},
        {L"Platines",
         {{L"Platine", Icon::SteelPlate, L"STEELPLATE"},
          {L"Raidisseur", Icon::SteelStiffener, L"STEELSTIFFENER"}}},
        {L"Plans", {{L"Fiche assemblage", Icon::AssemblySheet, L"STEELSHEET"}}},
        {L"Modifier",
         {{L"D\u00E9placer", Icon::Move, L"MOVE"}, {L"Effacer", Icon::Erase, L"ERASE"}}},
    };
}

int Ribbon::PanelWidth(const Panel& panel) {
    int content = static_cast<int>(panel.buttons.size()) * kButtonWidth;
    if (!panel.dropdowns.empty()) {
        content += kDropdownWidth + 2 * kDropdownMargin;
    }
    return std::max(content + 2 * kPanelPadding, kMinPanelWidth);
}

Ribbon::Rect Ribbon::DropdownBox(int panel) const {
    const std::vector<Panel>& panels = tabs_[activeTab_].panels;
    int left = 0;
    for (int p = 0; p < panel; ++p) {
        left += PanelWidth(panels[p]);
    }
    left += kPanelPadding + static_cast<int>(panels[panel].buttons.size()) * kButtonWidth +
            kDropdownMargin;
    const int top = kPanelsTop + kDropdownTop;
    return {left, top, left + kDropdownWidth, top + kDropdownHeight};
}

// The list opens just below its box, over the 3D view.
Ribbon::Rect Ribbon::ListBox(int panel) const {
    const Rect box = DropdownBox(panel);
    return {box.left, box.bottom + 1, box.left + ListColumns(panel) * kDropdownWidth,
            box.bottom + 1 + ListRows(panel) * kListItemHeight};
}

int Ribbon::ListRows(int panel) const {
    const Dropdown& dropdown = tabs_[activeTab_].panels[panel].dropdowns[0];
    const int items = static_cast<int>(dropdown.items.size());
    return dropdown.rows > 0 ? std::min(dropdown.rows, items) : items;
}

int Ribbon::ListColumns(int panel) const {
    const int items =
        static_cast<int>(tabs_[activeTab_].panels[panel].dropdowns[0].items.size());
    const int rows = std::max(ListRows(panel), 1);
    return (items + rows - 1) / rows;
}

bool Ribbon::Covers(int x, int y) const {
    return y < kHeight || (HasOpenList() && ListBox(openPanel_).Contains(x, y));
}

bool Ribbon::CloseList() {
    const bool wasOpen = HasOpenList();
    openPanel_ = -1;
    return wasOpen;
}

int Ribbon::TabWidth(const Tab& tab) {
    return static_cast<int>(tab.title.size()) * kTabCharWidth + 2 * kTabPadding;
}

Ribbon::Target Ribbon::HitTest(int x, int y) const {
    Target target;
    const std::vector<Panel>& activePanels = tabs_[activeTab_].panels;
    if (HasOpenList()) {
        const Rect list = ListBox(openPanel_);
        if (list.Contains(x, y)) {
            // Columns are filled from top to bottom, one after the other.
            const int index = (x - list.left) / kDropdownWidth * ListRows(openPanel_) +
                              (y - list.top) / kListItemHeight;
            const int items = static_cast<int>(
                tabs_[activeTab_].panels[openPanel_].dropdowns[0].items.size());
            if (index < items) {
                target.kind = Target::Kind::Item;
                target.panel = openPanel_;
                target.index = index;
            }
            return target;
        }
    }
    for (int p = 0; p < static_cast<int>(activePanels.size()); ++p) {
        if (!activePanels[p].dropdowns.empty() && DropdownBox(p).Contains(x, y)) {
            target.kind = Target::Kind::Dropdown;
            target.panel = p;
            return target;
        }
    }
    if (y >= kTabsTop && y < kPanelsTop) {
        int left = kFirstTabLeft;
        for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
            const int width = TabWidth(tabs_[i]);
            if (x >= left && x < left + width) {
                target.kind = Target::Kind::Tab;
                target.index = i;
                return target;
            }
            left += width;
        }
    } else if (y >= kPanelsTop && y < kPanelsTop + kButtonsHeight) {
        int left = 0;
        const std::vector<Panel>& panels = tabs_[activeTab_].panels;
        for (int p = 0; p < static_cast<int>(panels.size()); ++p) {
            const int index = (x - left - kPanelPadding) / kButtonWidth;
            if (x >= left + kPanelPadding && index < static_cast<int>(panels[p].buttons.size())) {
                target.kind = Target::Kind::Button;
                target.panel = p;
                target.index = index;
                return target;
            }
            left += PanelWidth(panels[p]);
            if (x < left) {
                break;  // in this panel, but beside its buttons
            }
        }
    }
    return target;
}

bool Ribbon::OnMouseMove(int x, int y) {
    const Target target = HitTest(x, y);
    const bool changed = target != hovered_;
    hovered_ = target;
    return changed;
}

bool Ribbon::OnMouseLeave() {
    const bool changed = hovered_.kind != Target::Kind::None || pressed_.kind != Target::Kind::None;
    hovered_ = Target();
    pressed_ = Target();
    return changed;
}

bool Ribbon::OnMouseDown(int x, int y) {
    pressed_ = HitTest(x, y);
    // A click anywhere but in the open list or on its box closes the list.
    bool closed = false;
    if (pressed_.kind != Target::Kind::Item && pressed_.kind != Target::Kind::Dropdown) {
        closed = CloseList();
    }
    return closed || pressed_.kind != Target::Kind::None;
}

RibbonAction Ribbon::OnMouseUp(int x, int y) {
    const Target target = HitTest(x, y);
    const bool clicked = target.kind != Target::Kind::None && target == pressed_;
    pressed_ = Target();
    if (!clicked) {
        return {};
    }
    switch (target.kind) {
        case Target::Kind::Tab:
            activeTab_ = target.index;
            CloseList();
            return {};
        case Target::Kind::Dropdown:
            openPanel_ = (openPanel_ == target.panel) ? -1 : target.panel;
            return {};
        case Target::Kind::Item: {
            Dropdown& dropdown = tabs_[activeTab_].panels[target.panel].dropdowns[0];
            dropdown.selected = target.index;
            CloseList();
            return {dropdown.command, target.index};
        }
        default:
            return {tabs_[activeTab_].panels[target.panel].buttons[target.index].command, -1};
    }
}

void Ribbon::Draw(UiCanvas& canvas, int windowWidth, const std::wstring& title) const {
    const float width = static_cast<float>(windowWidth);

    // Title bar and tab row.
    canvas.FillRect(0, 0, width, static_cast<float>(kPanelsTop), theme::kChrome);
    TextStyle titleStyle;
    titleStyle.horizontal = TextStyle::Align::Center;
    canvas.Text(title, 0, 0, width, static_cast<float>(kTitleHeight), theme::kTextDim, titleStyle);
    // The badge of the application, where Windows puts the icon of a window.
    DrawAppLogo(canvas, kLogoLeft, (kTitleHeight - kLogoSize) / 2.0f, kLogoSize);

    TextStyle tabStyle;
    tabStyle.horizontal = TextStyle::Align::Center;
    float left = static_cast<float>(kFirstTabLeft);
    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
        const float tabWidth = static_cast<float>(TabWidth(tabs_[i]));
        const bool active = i == activeTab_;
        const Target self{Target::Kind::Tab, 0, i};
        if (active) {
            canvas.FillRect(left, static_cast<float>(kTabsTop + 2), left + tabWidth,
                            static_cast<float>(kPanelsTop), theme::kPanel);
        } else if (hovered_ == self) {
            canvas.FillRect(left, static_cast<float>(kTabsTop + 2), left + tabWidth,
                            static_cast<float>(kPanelsTop), theme::kHover);
        }
        canvas.Text(tabs_[i].title, left, static_cast<float>(kTabsTop + 2), left + tabWidth,
                    static_cast<float>(kPanelsTop), active ? theme::kText : theme::kTextDim,
                    tabStyle);
        left += tabWidth;
    }

    // Panels of the active tab.
    const float panelsTop = static_cast<float>(kPanelsTop);
    const float titleTop = panelsTop + kButtonsHeight;
    const float bottom = static_cast<float>(kHeight);
    canvas.FillRect(0, panelsTop, width, titleTop, theme::kPanel);
    canvas.FillRect(0, titleTop, width, bottom, theme::kPanelTitle);

    TextStyle labelStyle;
    labelStyle.size = 12.0f;
    labelStyle.horizontal = TextStyle::Align::Center;
    labelStyle.vertical = TextStyle::Align::Start;
    labelStyle.wrap = true;
    TextStyle panelTitleStyle;
    panelTitleStyle.size = 11.0f;
    panelTitleStyle.horizontal = TextStyle::Align::Center;

    left = 0;
    const std::vector<Panel>& panels = tabs_[activeTab_].panels;
    for (int p = 0; p < static_cast<int>(panels.size()); ++p) {
        const float panelWidth = static_cast<float>(PanelWidth(panels[p]));

        for (int b = 0; b < static_cast<int>(panels[p].buttons.size()); ++b) {
            const Button& button = panels[p].buttons[b];
            const float buttonLeft = left + kPanelPadding + b * kButtonWidth;
            const Target self{Target::Kind::Button, p, b};
            if (pressed_ == self || hovered_ == self) {
                canvas.FillRoundedRect(buttonLeft + 1, panelsTop + 3, buttonLeft + kButtonWidth - 1,
                                       titleTop - 3, 3.0f,
                                       pressed_ == self ? theme::kPressed : theme::kHover);
            }
            DrawIcon(canvas, button.icon, buttonLeft + (kButtonWidth - kIconSize) / 2,
                     panelsTop + 7);
            canvas.Text(button.label, buttonLeft + 2, panelsTop + 42, buttonLeft + kButtonWidth - 2,
                        titleTop - 2, theme::kText, labelStyle);
        }

        if (!panels[p].dropdowns.empty()) {
            DrawDropdown(canvas, p);
        }

        canvas.Text(panels[p].title, left, titleTop, left + panelWidth, bottom, theme::kTextDim,
                    panelTitleStyle);
        left += panelWidth;
        canvas.Line(left - 0.5f, panelsTop + 4, left - 0.5f, bottom - 3, theme::kSeparator);
    }

    canvas.Line(0, bottom - 0.5f, width, bottom - 0.5f, theme::kSeparator);

    if (HasOpenList()) {
        DrawOpenList(canvas);  // last: it lies on top of everything else
    }
}

void Ribbon::DrawDropdown(UiCanvas& canvas, int panel) const {
    const Dropdown& dropdown = tabs_[activeTab_].panels[panel].dropdowns[0];
    const Rect box = DropdownBox(panel);
    const float left = static_cast<float>(box.left);
    const float top = static_cast<float>(box.top);
    const float right = static_cast<float>(box.right);
    const float bottom = static_cast<float>(box.bottom);

    const Target self{Target::Kind::Dropdown, panel, 0};
    const bool open = openPanel_ == panel;
    canvas.FillRoundedRect(left, top, right, bottom, 3.0f,
                           hovered_ == self ? theme::kHover : theme::kChrome);
    canvas.StrokeRoundedRect(left, top, right, bottom, 3.0f,
                             open ? theme::kAccent : theme::kSeparator);
    canvas.Text(dropdown.items[dropdown.selected], left + 8, top, right - 20, bottom,
                theme::kText);
    // The arrow that tells the box opens a list.
    const float arrowX = right - 13;
    const float arrowY = (top + bottom) / 2;
    canvas.FillPolygon({{arrowX - 4, arrowY - 2}, {arrowX + 4, arrowY - 2}, {arrowX, arrowY + 3}},
                       theme::kTextDim);
}

void Ribbon::DrawOpenList(UiCanvas& canvas) const {
    const Dropdown& dropdown = tabs_[activeTab_].panels[openPanel_].dropdowns[0];
    const Rect list = ListBox(openPanel_);
    const float listLeft = static_cast<float>(list.left);
    const float listRight = static_cast<float>(list.right);
    canvas.FillRect(listLeft, static_cast<float>(list.top), listRight,
                    static_cast<float>(list.bottom), theme::kPanel);

    const int rows = std::max(ListRows(openPanel_), 1);
    for (int i = 0; i < static_cast<int>(dropdown.items.size()); ++i) {
        const float left = listLeft + static_cast<float>(i / rows * kDropdownWidth);
        const float right = left + kDropdownWidth;
        const float top = static_cast<float>(list.top + i % rows * kListItemHeight);
        const Target self{Target::Kind::Item, openPanel_, i};
        if (hovered_ == self) {
            canvas.FillRect(left, top, right, top + kListItemHeight, theme::kHover);
        }
        canvas.Text(dropdown.items[i], left + 8, top, right - 4, top + kListItemHeight,
                    i == dropdown.selected ? theme::kAccent : theme::kText);
    }
    canvas.StrokeRect(listLeft, static_cast<float>(list.top), listRight,
                      static_cast<float>(list.bottom), theme::kSeparator);
}
