// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace oobe {

inline std::filesystem::path completionPath(const std::filesystem::path& home)
{
    return home / ".config" / "lingmo" / "oobe.conf";
}

inline bool isComplete(const std::filesystem::path& home)
{
    return std::filesystem::exists(completionPath(home));
}

// The first user is created by a root helper from a request the setup session
// writes here. The session runs as a system user that owns the directory, so
// the request, which carries the password, stays private to that user and root.
inline const std::filesystem::path& stateDirectory()
{
    static const std::filesystem::path path = "/var/lib/lingmo-initial-setup";
    return path;
}

inline std::filesystem::path requestPath()
{
    return stateDirectory() / "request.conf";
}

inline std::filesystem::path resultPath()
{
    return stateDirectory() / "result.conf";
}

struct Request {
    std::string username;
    std::string fullName;
    std::string password;
    std::string hostname;
    bool darkMode = false;
    bool ntp = true;
};

struct Result {
    bool ok = false;
    std::string message;
};

// The password travels as hex so the INI parser cannot trim or reinterpret it.
inline std::string hexEncode(const std::string& value)
{
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2);
    for (const unsigned char character : value) {
        result += digits[character >> 4];
        result += digits[character & 0x0f];
    }
    return result;
}

// Writes the request through a private temporary file; the helper wakes on the
// rename. Returns false, with a reason, when the directory is not writable.
inline bool writeRequest(const Request& request, std::string& error)
{
    std::error_code filesystemError;
    std::filesystem::create_directories(stateDirectory(), filesystemError);

    const std::filesystem::path temporary = stateDirectory() / "request.conf.tmp";
    const int descriptor = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (descriptor < 0) {
        error = "cannot create " + temporary.string() + ": " + std::strerror(errno);
        std::fprintf(stderr, "lingmo-initial-setup: %s\n", error.c_str());
        return false;
    }

    FILE* stream = ::fdopen(descriptor, "w");
    if (!stream) {
        ::close(descriptor);
        std::filesystem::remove(temporary, filesystemError);
        error = "cannot write the setup request";
        return false;
    }

    std::fprintf(stream,
                 "[Account]\n"
                 "Username=%s\n"
                 "FullName=%s\n"
                 "PasswordHex=%s\n"
                 "[System]\n"
                 "Hostname=%s\n"
                 "DarkMode=%s\n"
                 "Ntp=%s\n",
                 request.username.c_str(), request.fullName.c_str(), hexEncode(request.password).c_str(),
                 request.hostname.c_str(), request.darkMode ? "true" : "false",
                 request.ntp ? "true" : "false");

    const bool written = std::fflush(stream) == 0 && std::ferror(stream) == 0;
    std::fclose(stream);
    if (!written) {
        std::filesystem::remove(temporary, filesystemError);
        error = "cannot write the setup request";
        return false;
    }

    std::filesystem::rename(temporary, requestPath(), filesystemError);
    if (filesystemError) {
        std::filesystem::remove(temporary, filesystemError);
        error = "cannot submit the setup request";
        return false;
    }

    return true;
}

// What the helper left behind; nothing until it has run.
inline std::optional<Result> readResult()
{
    std::ifstream stream(resultPath());
    if (!stream)
        return std::nullopt;

    bool haveStatus = false;
    Result result;
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        const size_t equals = line.find('=');
        if (equals == std::string::npos)
            continue;

        const std::string key = line.substr(0, equals);
        const std::string value = line.substr(equals + 1);
        if (key == "Status") {
            haveStatus = true;
            result.ok = value == "ok";
        } else if (key == "Message") {
            result.message = value;
        }
    }

    if (!haveStatus)
        return std::nullopt;

    return result;
}

inline void clearResult()
{
    std::error_code error;
    std::filesystem::remove(resultPath(), error);
}

inline std::string currentHostname()
{
    char name[256] = {};
    if (::gethostname(name, sizeof(name) - 1) != 0)
        return "lingmo";

    std::string hostname(name);
    if (hostname.empty() || hostname == "localhost")
        return "lingmo";

    return hostname;
}

} // namespace oobe
