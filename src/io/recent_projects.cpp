#include "io/recent_projects.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <ctime>

namespace {

const std::size_t kMaxProjects = 50;

// %LOCALAPPDATA%\IdeCAD\projects.txt, or empty when the profile has no such folder.
std::wstring ListFile(bool createFolder) {
    wchar_t base[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, base))) {
        return {};
    }
    const std::wstring folder = std::wstring(base) + L"\\IdeCAD";
    if (createFolder) {
        CreateDirectoryW(folder.c_str(), nullptr);  // fails when it exists: fine
    }
    return folder + L"\\projects.txt";
}

bool SameFile(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;  // Windows paths ignore case
}

// One project per line: "<seconds since 1970><tab><1 for a favorite><tab><path>",
// in UTF-16 so that paths keep their accents. (The first versions wrote no
// favorite: such a line is still read.)
void Save(const std::vector<RecentProject>& projects) {
    const std::wstring path = ListFile(true);
    if (path.empty()) {
        return;
    }
    FILE* file = _wfopen(path.c_str(), L"wb");
    if (!file) {
        return;
    }
    std::wstring text = L"\uFEFF";
    for (const RecentProject& project : projects) {
        text += std::to_wstring(project.opened) + L"\t" + (project.favorite ? L"1" : L"0") +
                L"\t" + project.file + L"\n";
    }
    std::fwrite(text.data(), sizeof(wchar_t), text.size(), file);
    std::fclose(file);
}

}  // namespace

std::vector<RecentProject> LoadRecentProjects() {
    std::vector<RecentProject> projects;
    const std::wstring path = ListFile(false);
    FILE* file = path.empty() ? nullptr : _wfopen(path.c_str(), L"rb");
    if (!file) {
        return projects;
    }
    std::wstring text;
    wchar_t buffer[1024];
    std::size_t count = 0;
    while ((count = std::fread(buffer, sizeof(wchar_t), 1024, file)) > 0) {
        text.append(buffer, count);
    }
    std::fclose(file);
    if (!text.empty() && text[0] == L'\uFEFF') {
        text.erase(0, 1);
    }

    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) {
            end = text.size();
        }
        std::wstring line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == L'\r') {
            line.pop_back();
        }
        const std::size_t tab = line.find(L'\t');
        if (tab == std::wstring::npos || tab + 1 >= line.size()) {
            continue;
        }
        RecentProject project;
        project.opened = std::wcstoll(line.c_str(), nullptr, 10);
        const std::size_t second = line.find(L'\t', tab + 1);
        if (second == std::wstring::npos) {
            project.file = line.substr(tab + 1);
        } else {
            project.favorite = line.compare(tab + 1, second - tab - 1, L"1") == 0;
            project.file = line.substr(second + 1);
        }
        if (!project.file.empty()) {
            projects.push_back(project);
        }
    }
    std::stable_sort(projects.begin(), projects.end(),
                     [](const RecentProject& a, const RecentProject& b) {
                         return a.opened > b.opened;
                     });
    return projects;
}

void RememberRecentProject(const std::wstring& file) {
    std::vector<RecentProject> projects = LoadRecentProjects();
    RecentProject opened;
    opened.file = file;
    opened.opened = static_cast<long long>(std::time(nullptr));
    for (const RecentProject& project : projects) {
        if (SameFile(project.file, file)) {
            opened.favorite = project.favorite;  // it keeps its star
        }
    }
    projects.erase(std::remove_if(projects.begin(), projects.end(),
                                  [&](const RecentProject& p) { return SameFile(p.file, file); }),
                   projects.end());
    projects.insert(projects.begin(), opened);
    if (projects.size() > kMaxProjects) {
        projects.resize(kMaxProjects);
    }
    Save(projects);
}

void SetRecentProjectFavorite(const std::wstring& file, bool favorite) {
    std::vector<RecentProject> projects = LoadRecentProjects();
    for (RecentProject& project : projects) {
        if (SameFile(project.file, file)) {
            project.favorite = favorite;
        }
    }
    Save(projects);
}

void ForgetRecentProject(const std::wstring& file) {
    std::vector<RecentProject> projects = LoadRecentProjects();
    projects.erase(std::remove_if(projects.begin(), projects.end(),
                                  [&](const RecentProject& p) { return SameFile(p.file, file); }),
                   projects.end());
    Save(projects);
}
