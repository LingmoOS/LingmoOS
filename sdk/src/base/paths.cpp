// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/paths.h"

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <pwd.h>
#include <regex>
#include <unistd.h>

#include "base/file.h"

namespace Lingmo::base::paths {

std::string home()
{
    static const std::string directory = [] {
        passwd entry{};
        passwd* result = nullptr;
        char buffer[4096];
        if (getpwuid_r(getuid(), &entry, buffer, sizeof(buffer), &result) == 0 && result && result->pw_dir)
            return std::string(result->pw_dir);
        return std::string("/");
    }();
    return directory;
}

std::string configHome()
{
    return home() + "/.config";
}

namespace {
// A variable's value, if it is set to something.
std::optional<std::string> environment(const char* name)
{
    const char* value = std::getenv(name);
    if (!value || !*value)
        return std::nullopt;
    return std::string(value);
}

// A colon-separated list of directories: its empty entries and the trailing
// slashes XDG leaves legal come out, and a directory listed twice comes out
// once.
std::vector<std::string> splitDirectories(const std::string& list)
{
    std::vector<std::string> result;
    size_t start = 0;
    while (true) {
        const size_t end = list.find(':', start);
        std::string directory = list.substr(start, end == std::string::npos ? std::string::npos : end - start);
        while (directory.size() > 1 && directory.back() == '/')
            directory.pop_back();
        if (!directory.empty() && std::find(result.begin(), result.end(), directory) == result.end())
            result.push_back(directory);
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    return result;
}
} // namespace

std::string dataHome()
{
    return environment("XDG_DATA_HOME").value_or(home() + "/.local/share");
}

std::string cacheHome()
{
    return home() + "/.cache";
}

std::string stateHome()
{
    return home() + "/.local/state";
}

std::string runtimeDirectory()
{
    return "/run/user/" + std::to_string(getuid());
}

std::vector<std::string> dataDirectories()
{
    // The variable is the list; what it defaults to is the pair of system
    // directories this used to return outright. A session sets neither, so
    // nothing changes for a machine without anything extra installed.
    std::vector<std::string> result =
            splitDirectories(environment("XDG_DATA_DIRS").value_or("/usr/local/share:/usr/share"));

    // Flatpak keeps the entries, icons and MIME types of the applications it
    // installs in data directories of its own, which a session adds to the
    // variable. The shell is started by the display manager rather than by a
    // login shell, though, so /etc/profile.d/flatpak.sh may never have run and
    // the variable may name neither: they go in ahead of the rest, where that
    // script puts them, when they are there and are not listed already. A
    // Flatpak application is otherwise installed and absent from every menu.
    std::vector<std::string> flatpak;
    for (const std::string& directory : {dataHome() + "/flatpak/exports/share",
                                         std::string("/var/lib/flatpak/exports/share")}) {
        if (access(directory.c_str(), R_OK) != 0)
            continue;
        if (std::find(result.begin(), result.end(), directory) != result.end())
            continue;
        flatpak.push_back(directory);
    }
    result.insert(result.begin(), flatpak.begin(), flatpak.end());
    return result;
}

std::vector<std::string> configDirectories()
{
    return {"/etc/xdg"};
}

std::string lingmoConfig(const std::string& name)
{
    return configHome() + "/lingmo/" + name + ".conf";
}

std::string userDirectory(UserDirectory directory)
{
    return userDirectory(directory, configHome() + "/user-dirs.dirs");
}

std::string userDirectory(UserDirectory directory, const std::string& userDirsFile)
{
    static const struct
    {
        const char* key;
        const char* fallback;
    } names[] = {
        {"DESKTOP", "/Desktop"},     {"DOCUMENTS", "/Documents"}, {"DOWNLOAD", "/Downloads"},
        {"MUSIC", "/Music"},         {"PICTURES", "/Pictures"},   {"PUBLICSHARE", "/Public"},
        {"TEMPLATES", "/Templates"}, {"VIDEOS", "/Videos"},
    };
    const auto& name = names[size_t(directory)];

    // The last line of the form XDG_<KEY>_DIR=<value> counts, its quotes and
    // one trailing slash go, and a leading $HOME is the home directory, whether
    // a slash follows or not.
    if (const std::optional<std::string> contents = file::read(userDirsFile)) {
        static const std::regex line("^XDG_(.*)_DIR=(.*)$");
        std::optional<std::string> result;
        size_t start = 0;
        while (start < contents->size()) {
            size_t end = contents->find('\n', start);
            if (end == std::string::npos)
                end = contents->size();
            std::string text = contents->substr(start, end - start);
            start = end + 1;
            if (!text.empty() && text.back() == '\r')
                text.pop_back();
            std::smatch match;
            if (!std::regex_match(text, match, line) || match[1].str() != name.key)
                continue;
            std::string value = match[2].str();
            if (value.size() > 2 && value.front() == '"' && value.back() == '"')
                value = value.substr(1, value.size() - 2);
            if (value.starts_with("$HOME"))
                value = home() + value.substr(5);
            if (value.size() > 1 && value.back() == '/')
                value.pop_back();
            result = value;
        }
        if (result)
            return *result;
    }
    return home() + name.fallback;
}

std::string findExecutable(const std::string& program)
{
    if (program.empty())
        return {};
    if (program.find('/') != std::string::npos)
        return access(program.c_str(), X_OK) == 0 ? program : std::string();

    const std::string directories[] = {home() + "/.local/bin", "/usr/local/sbin", "/usr/local/bin",
                                       "/usr/sbin", "/usr/bin", "/sbin", "/bin"};
    for (const std::string& directory : directories) {
        const std::string path = directory + "/" + program;
        if (access(path.c_str(), X_OK) == 0)
            return path;
    }
    return {};
}

} // namespace Lingmo::base::paths
