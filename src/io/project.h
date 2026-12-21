#pragma once

#include <windows.h>

#include <string>

// A project: a folder on disk that holds the project file (its name and
// description) and the model.
//
//   <folder>\<name>.ideproj   the project file
//   <folder>\Model.idecad     the 3D model (see io/model_file.h)
struct Project {
    std::wstring name;
    std::wstring description;
    std::wstring folder;

    std::wstring File() const { return folder + L"\\" + name + L".ideproj"; }
    std::wstring ModelFile() const { return folder + L"\\Model.idecad"; }
};

// Creates the folder "parent\name" and its project file. On failure, returns
// false and puts the reason, ready to show, in "error".
bool CreateProject(const std::wstring& parent, const std::wstring& name,
                   const std::wstring& description, Project& project, std::wstring& error);

// Reads a project file (.ideproj).
bool OpenProject(const std::wstring& file, Project& project);

// The user's Documents folder: where new projects go by default.
std::wstring DocumentsFolder();

// Windows' own dialogs. Both return an empty string when the user cancels.
std::wstring AskProjectFile(HWND owner);
std::wstring AskFolder(HWND owner, const std::wstring& title);
