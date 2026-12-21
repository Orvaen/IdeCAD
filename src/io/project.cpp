#include "io/project.h"

#include <commdlg.h>
#include <shlobj.h>

#include <cstdio>

namespace {

const wchar_t kSection[] = L"project";

bool Exists(const std::wstring& path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring ParentFolder(const std::wstring& path) {
    const std::size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring Read(const std::wstring& file, const wchar_t* key) {
    wchar_t buffer[1024];
    GetPrivateProfileStringW(kSection, key, L"", buffer, 1024, file.c_str());
    return buffer;
}

}  // namespace

bool CreateProject(const std::wstring& parent, const std::wstring& name,
                   const std::wstring& description, Project& project, std::wstring& error) {
    if (name.empty()) {
        error = L"Enter a name for the project.";
        return false;
    }
    if (name.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos || name.back() == L'.' ||
        name.back() == L' ') {
        error = L"The name cannot contain  \\ / : * ? \" < > |  or end with a dot or a space.";
        return false;
    }
    if (parent.empty() || !Exists(parent)) {
        error = L"The directory does not exist.";
        return false;
    }

    Project created{name, description, parent + L"\\" + name};
    if (Exists(created.File())) {
        error = L"A project with this name already exists in this directory.";
        return false;
    }
    if (!CreateDirectoryW(created.folder.c_str(), nullptr) &&
        GetLastError() != ERROR_ALREADY_EXISTS) {
        error = L"The project folder could not be created.";
        return false;
    }

    // Starting the file with this mark makes Windows keep it in Unicode, so
    // names and descriptions keep their accents.
    FILE* file = _wfopen(created.File().c_str(), L"wb");
    if (!file) {
        error = L"The project file could not be written.";
        return false;
    }
    std::fputs("\xFF\xFE", file);
    std::fclose(file);

    const std::wstring path = created.File();
    if (!WritePrivateProfileStringW(kSection, L"name", name.c_str(), path.c_str()) ||
        !WritePrivateProfileStringW(kSection, L"description", description.c_str(), path.c_str())) {
        error = L"The project file could not be written.";
        return false;
    }
    project = created;
    return true;
}

bool OpenProject(const std::wstring& file, Project& project) {
    if (!Exists(file)) {
        return false;
    }
    Project opened;
    opened.name = Read(file, L"name");
    opened.description = Read(file, L"description");
    opened.folder = ParentFolder(file);
    if (opened.name.empty() || opened.folder.empty()) {
        return false;
    }
    project = opened;
    return true;
}

std::wstring DocumentsFolder() {
    wchar_t path[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, path))) {
        return path;
    }
    return {};
}

std::wstring AskProjectFile(HWND owner) {
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFilter = L"IdeCAD project (*.ideproj)\0*.ideproj\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrTitle = L"Open Project";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&dialog) ? std::wstring(path) : std::wstring();
}

std::wstring AskFolder(HWND owner, const std::wstring& title) {
    BROWSEINFOW browse = {};
    browse.hwndOwner = owner;
    browse.lpszTitle = title.c_str();
    browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE chosen = SHBrowseForFolderW(&browse);
    if (!chosen) {
        return {};
    }
    wchar_t path[MAX_PATH] = L"";
    const bool found = SHGetPathFromIDListW(chosen, path) != FALSE;
    CoTaskMemFree(chosen);
    return found ? std::wstring(path) : std::wstring();
}
