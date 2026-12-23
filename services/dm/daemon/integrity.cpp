// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "integrity.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <iterator>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>

#include "base/logging.h"

namespace fs = std::filesystem;

namespace dm {

namespace {

using Clock = std::chrono::steady_clock;

constexpr const char *kVendorSubdirs[] = {"bin", "etc", "firmware", "include", "lib", "share"};
constexpr const char *kSystemSubdirs[] = {"bin", "etc", "include", "lib", "share", "utils"};

unsigned g_backupCounter = 0;

std::string directoryError(const fs::path &path)
{
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(path, ec);
    if (ec || status.type() == fs::file_type::not_found) {
        if (!ec || ec == std::errc::no_such_file_or_directory)
            return "Required directory " + path.string() + " does not exist";
        return "Required directory " + path.string() + " cannot be inspected: " + ec.message();
    }
    std::error_code dirEc;
    if (!fs::is_directory(path, dirEc))
        return "Required directory " + path.string() + " is not a directory";
    if (dirEc)
        return "Required directory " + path.string() + " cannot be inspected: " + dirEc.message();
    return {};
}

std::string auroraError(const fs::path &path)
{
    struct stat info {};
    if (::stat(path.c_str(), &info) != 0) {
        if (errno == ENOENT || errno == ENOTDIR)
            return "Required program " + path.string() + " does not exist";
        return "Required program " + path.string() + " cannot be inspected: " + std::strerror(errno);
    }
    if (!S_ISREG(info.st_mode))
        return "Required program " + path.string() + " is not a regular file";
    if (info.st_size <= 0)
        return "Required program " + path.string() + " is empty";
    if ((info.st_mode & 0111) == 0)
        return "Required program " + path.string() + " is not executable";
    return {};
}

bool auroraExecutable(const fs::path &path)
{
    return auroraError(path).empty();
}

bool regularNonEmpty(const fs::path &path)
{
    std::error_code ec;
    if (!fs::is_regular_file(path, ec) || ec)
        return false;
    const uintmax_t size = fs::file_size(path, ec);
    return !ec && size > 0;
}

// Moves whatever is at `path` into the backup directory so an invalid entry is
// not silently destroyed when its replacement is created.
bool moveAside(const fs::path &path, const SystemPaths &paths, std::string &error)
{
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(path, ec);
    if (!ec && status.type() == fs::file_type::not_found)
        return true;
    if (ec && ec != std::errc::no_such_file_or_directory) {
        error = "Cannot inspect " + path.string() + ": " + ec.message();
        return false;
    }

    std::error_code dirEc;
    fs::create_directories(paths.backupRoot, dirEc);
    if (dirEc) {
        error = "Cannot create backup directory " + paths.backupRoot + ": " + dirEc.message();
        return false;
    }
    const std::string name = path.filename().string() + "." + std::to_string(::getpid())
            + "." + std::to_string(++g_backupCounter);
    const fs::path backup = fs::path(paths.backupRoot) / name;

    std::error_code renameEc;
    fs::rename(path, backup, renameEc);
    if (!renameEc)
        return true;

    // A different filesystem (for example /usr on another mount) cannot be
    // renamed into /var; copy it across before removing the broken entry.
    std::error_code copyEc;
    fs::copy(path, backup,
             fs::copy_options::recursive | fs::copy_options::copy_symlinks
                     | fs::copy_options::overwrite_existing,
             copyEc);
    if (copyEc) {
        error = "Cannot move " + path.string() + " aside: " + copyEc.message();
        return false;
    }
    std::error_code removeEc;
    fs::remove_all(path, removeEc);
    if (removeEc) {
        error = "Cannot remove invalid " + path.string() + ": " + removeEc.message();
        return false;
    }
    return true;
}

std::string repairDirectory(const fs::path &path, const char *const *subdirs, size_t subdirCount,
                            const SystemPaths &paths, SystemCheckResult &result)
{
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(path, ec);
    const bool present = !ec && status.type() != fs::file_type::not_found;
    if (present) {
        std::string moveError;
        if (!moveAside(path, paths, moveError))
            return moveError;
    }

    std::error_code createEc;
    fs::create_directories(path, createEc);
    if (createEc)
        return "Cannot create " + path.string() + ": " + createEc.message();
    ::chmod(path.c_str(), 0755);
    for (size_t index = 0; index < subdirCount; ++index) {
        const fs::path child = path / subdirs[index];
        std::error_code childEc;
        fs::create_directories(child, childEc);
        if (childEc)
            return "Cannot create " + child.string() + ": " + childEc.message();
        ::chmod(child.c_str(), 0755);
    }
    if (!directoryError(path).empty())
        return path.string() + " is still not usable after repair";
    result.repairs.push_back("Recreated " + path.string() + " with its standard subdirectories");
    return {};
}

std::string repairAurora(const SystemPaths &paths, SystemCheckResult &result)
{
    const fs::path target(paths.aurora);
    struct stat info {};
    if (::stat(target.c_str(), &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0) {
        if ((info.st_mode & 0111) != 0)
            return {};
        if (::chmod(target.c_str(), (info.st_mode & 07777) | 0111) == 0 && auroraExecutable(target)) {
            result.repairs.push_back("Restored execute permission on " + target.string());
            return {};
        }
    }

    std::error_code ec;
    const fs::file_status status = fs::symlink_status(target, ec);
    if ((!ec && status.type() != fs::file_type::not_found)
        || (ec && ec != std::errc::no_such_file_or_directory)) {
        std::string moveError;
        if (!moveAside(target, paths, moveError))
            return moveError;
    }

    const fs::path recovery(paths.auroraRecovery);
    if (!regularNonEmpty(recovery))
        return "Cannot restore " + target.string() + ": recovery copy "
                + recovery.string() + " is missing";

    std::error_code dirEc;
    const fs::path parent = target.parent_path();
    if (!parent.empty()) {
        fs::create_directories(parent, dirEc);
        if (dirEc)
            return "Cannot create " + parent.string() + ": " + dirEc.message();
    }

    const fs::path temporary = target.string() + ".repair." + std::to_string(::getpid());
    std::error_code copyEc;
    fs::copy_file(recovery, temporary, fs::copy_options::overwrite_existing, copyEc);
    if (copyEc)
        return "Cannot copy " + recovery.string() + ": " + copyEc.message();
    if (::chmod(temporary.c_str(), 0755) != 0) {
        const std::string reason = std::strerror(errno);
        std::error_code removeEc;
        fs::remove(temporary, removeEc);
        return "Cannot make " + target.string() + " executable: " + reason;
    }
    std::error_code renameEc;
    fs::rename(temporary, target, renameEc);
    if (renameEc) {
        const std::string reason = renameEc.message();
        std::error_code removeEc;
        fs::remove(temporary, removeEc);
        return "Cannot install " + target.string() + ": " + reason;
    }
    if (!auroraExecutable(target))
        return "Restored " + target.string() + " is still not executable";
    result.repairs.push_back("Restored " + target.string() + " from " + recovery.string());
    return {};
}

bool writeReport(const std::string &path, const std::string &content)
{
    const fs::path reportPath(path);
    if (reportPath.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(reportPath.parent_path(), ec);
    }
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    size_t written = 0;
    while (written < content.size()) {
        const ssize_t count = ::write(fd, content.data() + written, content.size() - written);
        if (count > 0) {
            written += size_t(count);
            continue;
        }
        if (count < 0 && errno == EINTR)
            continue;
        ::close(fd);
        return false;
    }
    return ::close(fd) == 0;
}

// Runs a short-lived program as root (only used to release the boot splash
// before the crash screen paints on the DRM outputs).
void runShortProgram(const std::string &program, const char *const *arguments)
{
    const pid_t child = ::fork();
    if (child == 0) {
        sigset_t empty;
        sigemptyset(&empty);
        ::sigprocmask(SIG_SETMASK, &empty, nullptr);
        ::signal(SIGPIPE, SIG_DFL);
        ::signal(SIGTERM, SIG_DFL);
        ::signal(SIGINT, SIG_DFL);
        ::execv(program.c_str(), const_cast<char *const *>(arguments));
        _exit(127);
    }
    if (child < 0)
        return;
    for (int waited = 0; waited < 4000; waited += 25) {
        int status = 0;
        const pid_t result = ::waitpid(child, &status, WNOHANG);
        if (result == child || (result < 0 && errno != EINTR))
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    ::kill(child, SIGKILL);
    ::waitpid(child, nullptr, 0);
}

void quitBootSplash(const SystemPaths &paths)
{
    if (!paths.quitPlymouth || paths.plymouth.empty()
        || ::access(paths.plymouth.c_str(), X_OK) != 0)
        return;
    const char *arguments[] = {"plymouth", "quit", "--retain-splash", nullptr};
    runShortProgram(paths.plymouth, arguments);
}

pid_t startCrashScreen(const SystemPaths &paths)
{
    const pid_t child = ::fork();
    if (child == 0) {
        sigset_t empty;
        sigemptyset(&empty);
        ::sigprocmask(SIG_SETMASK, &empty, nullptr);
        ::signal(SIGPIPE, SIG_DFL);
        ::signal(SIGTERM, SIG_DFL);
        ::signal(SIGINT, SIG_DFL);
        ::execl(paths.crashScreen.c_str(), paths.crashScreen.c_str(), "--report",
                paths.reportPath.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    return child;
}

void stopCrashScreen(pid_t child)
{
    if (child <= 0)
        return;
    ::kill(child, SIGTERM);
    for (int waited = 0; waited < 1500; waited += 25) {
        int status = 0;
        const pid_t result = ::waitpid(child, &status, WNOHANG);
        if (result == child || (result < 0 && errno != EINTR))
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    ::kill(child, SIGKILL);
    ::waitpid(child, nullptr, 0);
}

void logResult(const SystemCheckResult &result)
{
    const auto &category = Lingmo::base::LogCategory::defaultCategory();
    for (const std::string &error : result.errors)
        LM_WARNING(category) << "System integrity:" << error;
    for (const std::string &repair : result.repairs)
        LM_INFO(category) << "System integrity repair:" << repair;
    for (const std::string &problem : result.unresolved)
        LM_CRITICAL(category) << "System integrity unresolved:" << problem;
}

} // namespace

SystemCheckResult checkSystemIntegrity(const SystemPaths &paths, bool repair)
{
    SystemCheckResult result;

    const auto checkDirectory = [&](const std::string &path, const char *const *subdirs,
                                    size_t subdirCount) {
        const std::string error = directoryError(fs::path(path));
        if (error.empty())
            return;
        result.errors.push_back(error);
        if (!repair) {
            result.unresolved.push_back(error);
            return;
        }
        const std::string failure = repairDirectory(fs::path(path), subdirs, subdirCount,
                                                     paths, result);
        if (!failure.empty())
            result.unresolved.push_back(failure);
    };
    checkDirectory(paths.vendor, kVendorSubdirs, std::size(kVendorSubdirs));
    checkDirectory(paths.system, kSystemSubdirs, std::size(kSystemSubdirs));

    const std::string auroraProblem = auroraError(fs::path(paths.aurora));
    if (!auroraProblem.empty()) {
        result.errors.push_back(auroraProblem);
        if (!repair) {
            result.unresolved.push_back(auroraProblem);
        } else {
            const std::string failure = repairAurora(paths, result);
            if (!failure.empty())
                result.unresolved.push_back(failure);
        }
    }
    return result;
}

std::string integrityReport(const SystemCheckResult &result)
{
    std::string report;
    report += "Stop code: SYSTEM_INTEGRITY_FAILED\n";
    report += "What failed: System integrity check at boot\n\n";
    report += "Errors:\n";
    for (const std::string &error : result.errors)
        report += "  " + error + "\n";
    if (!result.repairs.empty()) {
        report += "\nAutomatic repair:\n";
        for (const std::string &repair : result.repairs)
            report += "  " + repair + "\n";
    }
    if (!result.unresolved.empty()) {
        report += "\nUnresolved:\n";
        for (const std::string &problem : result.unresolved)
            report += "  " + problem + "\n";
        report += "\nResult: Automatic repair could not fix every problem.\n";
    } else {
        report += "\nResult: Automatic repair succeeded; startup will continue.\n";
    }
    return report;
}

bool runBootIntegrityCheck(const SystemPaths &paths, int holdMs, int maxAttempts)
{
    SystemCheckResult result = checkSystemIntegrity(paths, paths.repair);
    if (!result.failed())
        return true;

    logResult(result);
    quitBootSplash(paths);

    pid_t screen = -1;
    for (int attempt = 1;; ++attempt) {
        if (!writeReport(paths.reportPath, integrityReport(result)))
            LM_WARNING(Lingmo::base::LogCategory::defaultCategory())
                    << "Cannot write the system integrity report to" << paths.reportPath;
        if (screen < 0) {
            screen = startCrashScreen(paths);
            if (screen < 0) {
                LM_WARNING(Lingmo::base::LogCategory::defaultCategory())
                        << "Cannot start" << paths.crashScreen;
            }
        }

        // Keep the blue screen up for the hold time; stop waiting early only
        // when the helper itself has gone away (for example with no DRM).
        const auto deadline = Clock::now() + std::chrono::milliseconds(holdMs);
        bool screenExited = false;
        while (Clock::now() < deadline) {
            if (screen > 0) {
                int status = 0;
                const pid_t done = ::waitpid(screen, &status, WNOHANG);
                if (done == screen) {
                    screen = -1;
                    screenExited = true;
                    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                        LM_WARNING(Lingmo::base::LogCategory::defaultCategory())
                                << "The crash screen exited before the hold time";
                    }
                    break;
                }
                if (done < 0 && errno != EINTR) {
                    screen = -1;
                    screenExited = true;
                    break;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }

        if (result.unresolved.empty()) {
            stopCrashScreen(screen);
            LM_INFO(Lingmo::base::LogCategory::defaultCategory())
                    << "Automatic system repair completed; continuing startup";
            return true;
        }
        if (maxAttempts > 0 && attempt >= maxAttempts) {
            stopCrashScreen(screen);
            LM_CRITICAL(Lingmo::base::LogCategory::defaultCategory())
                    << "System integrity could not be repaired after" << attempt << "attempts";
            return false;
        }
        if (screenExited)
            std::this_thread::sleep_for(std::chrono::milliseconds(holdMs));

        // Retry while the blue screen stays up, in case a later repair succeeds.
        SystemCheckResult retried = checkSystemIntegrity(paths, paths.repair);
        logResult(retried);
        if (!retried.failed()) {
            stopCrashScreen(screen);
            LM_INFO(Lingmo::base::LogCategory::defaultCategory())
                    << "System integrity repaired on retry; continuing startup";
            return true;
        }
        const bool changed = retried.errors != result.errors || retried.repairs != result.repairs
                || retried.unresolved != result.unresolved;
        result = std::move(retried);
        if (changed && screen >= 0) {
            stopCrashScreen(screen);
            screen = -1;
        }
    }
}

} // namespace dm
