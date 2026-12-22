#include "core/config.h"

#include "core/parallel.h"

#include <cmath>
#include <cwchar>
#include <string>

namespace {

const wchar_t kFileName[] = L"config.ini";
const int kParentLevels = 3;

bool FileExists(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring ParentFolder(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

// Returns the folder that contains config.ini, or an empty string.
std::wstring FindConfigFolder() {
    wchar_t exePath[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (length == 0 || length == MAX_PATH) {
        return {};
    }
    std::wstring folder = ParentFolder(exePath);
    for (int level = 0; level <= kParentLevels && !folder.empty(); ++level) {
        if (FileExists(folder + L"\\" + kFileName)) {
            return folder;
        }
        folder = ParentFolder(folder);
    }
    return {};
}

std::wstring ReadString(const std::wstring& file, const wchar_t* section, const wchar_t* key,
                        const std::wstring& fallback) {
    wchar_t buffer[1024];
    GetPrivateProfileStringW(section, key, fallback.c_str(), buffer, 1024, file.c_str());
    return buffer;
}

int ReadInt(const std::wstring& file, const wchar_t* section, const wchar_t* key,
            int fallback, int minimum, int maximum) {
    const int value = static_cast<int>(GetPrivateProfileIntW(section, key, fallback, file.c_str()));
    return value < minimum || value > maximum ? fallback : value;
}

// Accepts "#RRGGBB" or "RRGGBB".
COLORREF ReadColor(const std::wstring& file, const wchar_t* section, const wchar_t* key,
                   COLORREF fallback) {
    std::wstring text = ReadString(file, section, key, L"");
    if (!text.empty() && text[0] == L'#') {
        text.erase(0, 1);
    }
    if (text.size() != 6) {
        return fallback;
    }
    wchar_t* end = nullptr;
    const unsigned long rgb = std::wcstoul(text.c_str(), &end, 16);
    if (end != text.c_str() + 6) {
        return fallback;
    }
    return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

// A border accepts a color, or "default" for the usual Windows border.
COLORREF ReadBorderColor(const std::wstring& file, const wchar_t* key, COLORREF fallback) {
    if (_wcsicmp(ReadString(file, L"theme", key, L"").c_str(), L"default") == 0) {
        return kSystemBorderColor;
    }
    return ReadColor(file, L"theme", key, fallback);
}

}  // namespace

AppConfig LoadConfig() {
    AppConfig config;
    const std::wstring folder = FindConfigFolder();
    if (folder.empty()) {
        return config;
    }
    const std::wstring file = folder + L"\\" + kFileName;

    config.title = ReadString(file, L"window", L"title", config.title);
    config.width = ReadInt(file, L"window", L"width", config.width, 320, 16384);
    config.height = ReadInt(file, L"window", L"height", config.height, 240, 16384);

    config.background = ReadColor(file, L"theme", L"background", config.background);
    config.gridMinor = ReadColor(file, L"theme", L"grid_minor", config.gridMinor);
    config.gridMajor = ReadColor(file, L"theme", L"grid_major", config.gridMajor);
    config.axisX = ReadColor(file, L"theme", L"axis_x", config.axisX);
    config.axisY = ReadColor(file, L"theme", L"axis_y", config.axisY);
    config.axisZ = ReadColor(file, L"theme", L"axis_z", config.axisZ);
    config.selection = ReadColor(file, L"theme", L"selection", config.selection);
    config.borderFocused = ReadBorderColor(file, L"border_focused", config.borderFocused);
    config.borderUnfocused = ReadBorderColor(file, L"border_unfocused", config.borderUnfocused);

    Settings& settings = config.settings;
    settings.antialiasing = ReadInt(file, L"display", L"antialiasing", 1, 0, 1) != 0;
    settings.showGrid = ReadInt(file, L"display", L"grid", 1, 0, 1) != 0;
    settings.lightTheme = ReadInt(file, L"display", L"light", 0, 0, 1) != 0;
    settings.ortho = ReadInt(file, L"drafting", L"ortho", 1, 0, 1) != 0;
    settings.nozzleSnap = ReadInt(file, L"drafting", L"nozzle_snap", 1, 0, 1) != 0;
    settings.snapStep = ReadInt(file, L"drafting", L"snap_step", 50, 1, 10000);
    settings.elevation = ReadInt(file, L"drafting", L"elevation", 500, -1000000, 1000000);
    settings.threads = ReadInt(file, L"performance", L"threads", 0, 0, 256);
    WorkerSetting() = settings.threads;
    const std::wstring server = ReadString(file, L"account", L"server", L"");
    if (!server.empty()) {
        config.server = server;
    }
    config.file = file;
    return config;
}

bool SaveSettings(const AppConfig& config) {
    if (config.file.empty()) {
        return false;
    }
    const Settings& settings = config.settings;
    const auto write = [&](const wchar_t* section, const wchar_t* key, long value) {
        return WritePrivateProfileStringW(section, key, std::to_wstring(value).c_str(),
                                          config.file.c_str()) != FALSE;
    };
    // Every key is attempted, even after a failure.
    bool saved = write(L"display", L"antialiasing", settings.antialiasing);
    saved = write(L"display", L"grid", settings.showGrid) && saved;
    saved = write(L"display", L"light", settings.lightTheme) && saved;
    saved = write(L"drafting", L"ortho", settings.ortho) && saved;
    saved = write(L"drafting", L"nozzle_snap", settings.nozzleSnap) && saved;
    saved = write(L"drafting", L"snap_step", std::lround(settings.snapStep)) && saved;
    saved = write(L"drafting", L"elevation", std::lround(settings.elevation)) && saved;
    saved = write(L"performance", L"threads", settings.threads) && saved;
    return saved;
}
