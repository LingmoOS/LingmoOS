// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/dbus.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace dbus = Lingmo::Base::dbus;

namespace {

constexpr char kService[] = "org.lingmo.Registry";
constexpr char kObject[] = "/org/lingmo/Registry";
constexpr char kInterface[] = "org.lingmo.Registry";

class TemporaryFile
{
public:
    TemporaryFile()
    {
        std::string pattern = "/tmp/lingmo-registry-XXXXXX";
        const int fd = ::mkostemp(pattern.data(), O_CLOEXEC);
        if (fd < 0)
            return;
        m_path = std::move(pattern);
        m_fd = fd;
    }

    ~TemporaryFile()
    {
        if (m_fd >= 0)
            ::close(m_fd);
        if (!m_path.empty())
            ::unlink(m_path.c_str());
    }

    bool isValid() const { return m_fd >= 0; }
    const std::string &path() const { return m_path; }

    bool write(const std::vector<uint8_t> &contents)
    {
        size_t offset = 0;
        while (offset < contents.size()) {
            const ssize_t count = ::write(m_fd, contents.data() + offset, contents.size() - offset);
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0) {
                if (count == 0)
                    errno = EIO;
                return false;
            }
            offset += size_t(count);
        }
        const int syncResult = ::fsync(m_fd);
        const int syncError = errno;
        const int closeResult = ::close(m_fd);
        const int closeError = errno;
        m_fd = -1;
        if (syncResult != 0) {
            errno = syncError;
            return false;
        }
        if (closeResult != 0) {
            errno = closeError;
            return false;
        }
        return true;
    }

private:
    std::string m_path;
    int m_fd = -1;
};

std::optional<std::vector<uint8_t>> readLocalFile(const std::string &path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
        return std::nullopt;
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

std::optional<std::vector<std::string>> splitCommand(std::string_view command)
{
    std::vector<std::string> arguments;
    std::string argument;
    char quote = 0;
    bool escaped = false;
    bool started = false;

    for (const char c : command) {
        if (escaped) {
            argument.push_back(c);
            escaped = false;
            started = true;
        } else if (quote && c == '\\') {
            escaped = true;
        } else if (quote && c == quote) {
            quote = 0;
        } else if (!quote && (c == '\'' || c == '"')) {
            quote = c;
            started = true;
        } else if (!quote && (c == ' ' || c == '\t')) {
            if (started) {
                arguments.push_back(std::move(argument));
                argument.clear();
                started = false;
            }
        } else {
            argument.push_back(c);
            started = true;
        }
    }

    if (escaped || quote)
        return std::nullopt;
    if (started)
        arguments.push_back(std::move(argument));
    if (arguments.empty())
        return std::nullopt;
    return arguments;
}

bool readSnapshot(const dbus::Proxy &registry, const std::string &path,
                  std::vector<uint8_t> &contents, std::string &resolvedPath)
{
    const dbus::Reply reply = registry.call("ReadFile", path);
    if (!reply.read(contents, resolvedPath)) {
        std::cerr << "Cannot read /etc/" << path << ": "
                  << (reply.isError() ? reply.error().message : "invalid service response") << '\n';
        return false;
    }
    return true;
}

bool replaceFile(const dbus::Proxy &registry, const std::string &path,
                 const std::string &resolvedPath, const std::vector<uint8_t> &original,
                 const std::vector<uint8_t> &updated)
{
    const dbus::Reply reply = registry.call("WriteFile", path, resolvedPath, original, updated);
    const auto transactionId = reply.value<std::string>();
    if (!transactionId) {
        std::cerr << "Cannot update /etc/" << path << ": "
                  << (reply.isError() ? reply.error().message : "invalid service response") << '\n';
        return false;
    }
    std::cout << "Saved /etc/" << path << "; rollback transaction: " << *transactionId << '\n';
    return true;
}

int usage()
{
    std::cerr << "Usage:\n"
              << "  lingmo-registry list\n"
              << "  lingmo-registry show <relative-path>\n"
              << "  lingmo-registry edit <relative-path> [editor]\n"
              << "  lingmo-registry replace <relative-path> <contents-file|->\n"
              << "  lingmo-registry rollback <transaction-id>\n";
    return 2;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2)
        return usage();

    auto bus = dbus::Connection::open(dbus::Connection::Bus::System);
    if (!bus) {
        std::cerr << "Cannot connect to the system D-Bus\n";
        return 1;
    }
    dbus::Proxy registry(bus.get(), kService, kObject, kInterface);
    registry.setInteractiveAuthorizationAllowed(true);
    registry.setTimeout(std::chrono::hours(24));

    const std::string command = argv[1];
    if (command == "list" && argc == 2) {
        const dbus::Reply reply = registry.call("ListFiles");
        const auto paths = reply.value<std::vector<std::string>>();
        if (!paths) {
            std::cerr << "Cannot list /etc files: "
                      << (reply.isError() ? reply.error().message : "invalid service response") << '\n';
            return 1;
        }
        for (const std::string &path : *paths)
            std::cout << "/etc/" << path << '\n';
        return 0;
    }

    if (command == "show" && argc == 3) {
        std::vector<uint8_t> contents;
        std::string resolvedPath;
        if (!readSnapshot(registry, argv[2], contents, resolvedPath))
            return 1;
        std::cout.write(reinterpret_cast<const char *>(contents.data()), std::streamsize(contents.size()));
        return std::cout ? 0 : 1;
    }

    if (command == "edit" && (argc == 3 || argc == 4)) {
        std::vector<uint8_t> original;
        std::string resolvedPath;
        if (!readSnapshot(registry, argv[2], original, resolvedPath))
            return 1;
        if (std::find(original.begin(), original.end(), uint8_t(0)) != original.end()) {
            std::cerr << "Binary configuration: use 'replace' with an edited contents file\n";
            return 1;
        }

        TemporaryFile temporary;
        if (!temporary.isValid() || !temporary.write(original)) {
            std::cerr << "Cannot prepare a private temporary file: " << std::strerror(errno) << '\n';
            return 1;
        }
        const char *configuredEditor = std::getenv("VISUAL");
        if (!configuredEditor || !*configuredEditor)
            configuredEditor = std::getenv("EDITOR");
        const std::string editorCommand =
                argc == 4 ? argv[3] : (configuredEditor && *configuredEditor ? configuredEditor : "vi");
        auto editorArguments = splitCommand(editorCommand);
        if (!editorArguments) {
            std::cerr << "Invalid editor command\n";
            return 1;
        }
        editorArguments->push_back(temporary.path());
        std::vector<char *> editorArgv;
        editorArgv.reserve(editorArguments->size() + 1);
        for (std::string &argument : *editorArguments)
            editorArgv.push_back(argument.data());
        editorArgv.push_back(nullptr);

        const pid_t child = ::fork();
        if (child < 0) {
            std::cerr << "Cannot start editor: " << std::strerror(errno) << '\n';
            return 1;
        }
        if (child == 0) {
            ::execvp(editorArgv.front(), editorArgv.data());
            _exit(127);
        }
        int status = 0;
        while (::waitpid(child, &status, 0) < 0) {
            if (errno == EINTR)
                continue;
            std::cerr << "Cannot wait for editor: " << std::strerror(errno) << '\n';
            return 1;
        }
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            std::cerr << "Editor did not complete successfully\n";
            return 1;
        }
        const auto updated = readLocalFile(temporary.path());
        if (!updated) {
            std::cerr << "Cannot read edited temporary file\n";
            return 1;
        }
        if (*updated == original) {
            std::cout << "No changes made\n";
            return 0;
        }
        return replaceFile(registry, argv[2], resolvedPath, original, *updated) ? 0 : 1;
    }

    if (command == "replace" && argc == 4) {
        std::vector<uint8_t> original;
        std::string resolvedPath;
        if (!readSnapshot(registry, argv[2], original, resolvedPath))
            return 1;
        std::optional<std::vector<uint8_t>> updated;
        if (std::string(argv[3]) == "-") {
            updated = std::vector<uint8_t>(std::istreambuf_iterator<char>(std::cin),
                                           std::istreambuf_iterator<char>());
        } else {
            updated = readLocalFile(argv[3]);
        }
        if (!updated) {
            std::cerr << "Cannot read replacement contents\n";
            return 1;
        }
        return replaceFile(registry, argv[2], resolvedPath, original, *updated) ? 0 : 1;
    }

    if (command == "rollback" && argc == 3) {
        const dbus::Reply reply = registry.call("Rollback", std::string(argv[2]));
        if (!reply) {
            std::cerr << "Cannot roll back transaction: " << reply.error().message << '\n';
            return 1;
        }
        std::cout << "Transaction rolled back\n";
        return 0;
    }

    return usage();
}
