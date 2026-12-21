#pragma once

#include <windows.h>

// Colors of the interface around the 3D view (title bar, ribbon, command
// line). The 3D view itself takes its colors from config.ini.
namespace theme {

const COLORREF kChrome = RGB(0x1E, 0x1E, 0x22);         // title bar and tab row
const COLORREF kPanel = RGB(0x2A, 0x2A, 0x30);          // ribbon panels, active tab
const COLORREF kPanelTitle = RGB(0x24, 0x24, 0x29);     // strip under each panel
const COLORREF kSeparator = RGB(0x3A, 0x38, 0x43);
const COLORREF kHover = RGB(0x3A, 0x38, 0x43);
const COLORREF kPressed = RGB(0x4A, 0x48, 0x56);
const COLORREF kText = RGB(0xE6, 0xE4, 0xEE);
const COLORREF kTextDim = RGB(0x9A, 0x98, 0xA6);
const COLORREF kAccent = RGB(0xA3, 0x94, 0xD6);         // lilac of the logo
const COLORREF kAccentStrong = RGB(0x6E, 0x56, 0x9F);   // amethyst

}  // namespace theme
