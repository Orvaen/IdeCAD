#pragma once

#include <windows.h>

#include <string>

// Border "color" meaning: let Windows draw its usual border
// (same value as DWMWA_COLOR_DEFAULT). Written "default" in config.ini.
const COLORREF kSystemBorderColor = 0xFFFFFFFF;

// What the user changes in the Options window. Saved in config.ini.
struct Settings {
    bool antialiasing = true;  // smooth edges in the 3D view (MSAA)
    bool showGrid = true;      // grid and axes on the ground
    bool lightTheme = false;   // light colors for the interface and the 3D view
    bool ortho = true;         // pipe runs parallel to X or Y (F8)
    bool nozzleSnap = true;    // pipe points jump onto nearby nozzles
    double snapStep = 50.0;    // placed points are multiples of this, in mm
    double elevation = 500.0;  // level of a pipe line started in empty space, in mm
    int threads = 0;           // cores used for long work (drawings); 0: all of them
};

// Settings read from config.ini. Every field has a default, so the
// application still starts when the file or a key is missing.
struct AppConfig {
    std::wstring title = L"IdeCAD";
    int width = 1024;
    int height = 720;

    COLORREF background = RGB(0x14, 0x14, 0x14);
    COLORREF gridMinor = RGB(0x1B, 0x1B, 0x1E);
    COLORREF gridMajor = RGB(0x27, 0x26, 0x2C);
    COLORREF axisX = RGB(0xD9, 0x62, 0x6B);
    COLORREF axisY = RGB(0x7F, 0xB0, 0x69);
    COLORREF axisZ = RGB(0x5B, 0x8D, 0xEF);
    COLORREF selection = RGB(0xF2, 0xA5, 0x41);
    COLORREF borderFocused = RGB(0x6E, 0x56, 0x9F);
    COLORREF borderUnfocused = kSystemBorderColor;

    Settings settings;
    // Address of the Idem Prefa server whose accounts open IdeCAD.
    std::wstring server = L"http://localhost:8080";
    std::wstring file;  // full path of config.ini; empty when it was not found
};

// Looks for config.ini next to the executable, then in its parent folders
// (the executable lives in bin\<Config>\ during development).
AppConfig LoadConfig();

// Writes config.settings back to config.ini. Returns false when there is no
// file to write to or it cannot be written.
bool SaveSettings(const AppConfig& config);
