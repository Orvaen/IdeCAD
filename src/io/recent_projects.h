#pragma once

#include <string>
#include <vector>

// The projects this user has opened, for the Project Manager shown at start.
// Kept in the user's profile (%LOCALAPPDATA%\IdeCAD\projects.txt), not in
// config.ini: the list belongs to a person, not to the installation.
struct RecentProject {
    std::wstring file;      // full path of the .ideproj
    long long opened = 0;   // when it was last opened, in seconds since 1970
    bool favorite = false;  // kept at hand with the star of the Project Manager
};

// Most recently opened first.
std::vector<RecentProject> LoadRecentProjects();
// Puts the project at the top of the list, opened now.
void RememberRecentProject(const std::wstring& file);
// Switches the star of a project of the list.
void SetRecentProjectFavorite(const std::wstring& file, bool favorite);
// Takes the project out of the list. Its files are not touched.
void ForgetRecentProject(const std::wstring& file);
