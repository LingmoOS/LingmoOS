// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "crash/crash_report.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <execinfo.h>
#include <fcntl.h>
#include <limits.h>
#include <string_view>
#include <unistd.h>

#include "base/logging.h"

namespace {

constexpr int kMaxLines = 48;
constexpr int kMaxLineLength = 240;

char g_log[kMaxLines][kMaxLineLength] = {};
int g_logLengths[kMaxLines] = {};
std::atomic<unsigned> g_sequence {0};
char g_reportPath[PATH_MAX] = {};
std::atomic<bool> g_handling {false};

void writeAll(int fd, const char *data, size_t size)
{
    size_t written = 0;
    while (written < size) {
        const ssize_t result = ::write(fd, data + written, size - written);
        if (result > 0) {
            written += size_t(result);
            continue;
        }
        if (result < 0 && errno == EINTR)
            continue;
        break;
    }
}

void writeText(int fd, const char *text)
{
    if (text && *text)
        writeAll(fd, text, std::strlen(text));
}

void writeHex(int fd, uint64_t value)
{
    static constexpr char digits[] = "0123456789abcdef";
    char buffer[2 + 16] = {'0', 'x'};
    int length = 2;
    bool started = false;
    for (int shift = 60; shift >= 0; shift -= 4) {
        const unsigned nibble = unsigned((value >> shift) & 0xF);
        if (!started && nibble == 0 && shift != 0)
            continue;
        started = true;
        buffer[length++] = digits[nibble];
    }
    writeAll(fd, buffer, size_t(length));
}

void recordLogLine(std::string_view line)
{
    const unsigned sequence = g_sequence.fetch_add(1, std::memory_order_acq_rel);
    const int slot = int(sequence % unsigned(kMaxLines));
    const size_t length = std::min(line.size(), size_t(kMaxLineLength - 1));
    if (length > 0)
        std::memcpy(g_log[slot], line.data(), length);
    g_log[slot][length] = '\0';
    __atomic_store_n(&g_logLengths[slot], int(length), __ATOMIC_RELEASE);
}

void writeLogTail(int fd)
{
    const unsigned sequence = g_sequence.load(std::memory_order_acquire);
    const unsigned first = sequence > unsigned(kMaxLines) ? sequence - unsigned(kMaxLines) : 0;
    bool any = false;
    for (unsigned index = first; index < sequence; ++index) {
        const int slot = int(index % unsigned(kMaxLines));
        const int length = __atomic_load_n(&g_logLengths[slot], __ATOMIC_ACQUIRE);
        if (length <= 0)
            continue;
        writeText(fd, "  ");
        writeAll(fd, g_log[slot], size_t(length));
        writeText(fd, "\n");
        any = true;
    }
    if (!any)
        writeText(fd, "  (no recent log lines)\n");
}

const char *signalLine(int signal)
{
    switch (signal) {
    case SIGSEGV: return "Signal: SIGSEGV (11) - Segmentation fault\n";
    case SIGBUS:  return "Signal: SIGBUS (7) - Bus error\n";
    case SIGABRT: return "Signal: SIGABRT (6) - Aborted\n";
    case SIGFPE:  return "Signal: SIGFPE (8) - Floating-point exception\n";
    case SIGILL:  return "Signal: SIGILL (4) - Illegal instruction\n";
#ifdef SIGSYS
    case SIGSYS:  return "Signal: SIGSYS (31) - Bad system call\n";
#endif
    default:      return "Signal: unknown fatal signal\n";
    }
}

bool reportHasAddress(int signal)
{
    return signal == SIGSEGV || signal == SIGBUS || signal == SIGILL || signal == SIGFPE;
}

void fatalHandler(int signal, siginfo_t *info, void *)
{
    if (g_handling.exchange(true, std::memory_order_acq_rel))
        _exit(128 + signal);

    const int fd = ::open(g_reportPath, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd >= 0) {
        writeText(fd, signalLine(signal));
        if (info && reportHasAddress(signal)) {
            writeText(fd, "Fault address: ");
            writeHex(fd, uint64_t(reinterpret_cast<uintptr_t>(info->si_addr)));
            writeText(fd, "\n");
        }
        writeText(fd, "Process: lingmo-aurora\n");
        writeText(fd, "\nBacktrace:\n");
        void *frames[48] = {};
        const int count = backtrace(frames, 48);
        if (count > 0) {
            backtrace_symbols_fd(frames, count, fd);
        } else {
            writeText(fd, "  (backtrace unavailable)\n");
        }
        writeText(fd, "\nRecent log:\n");
        writeLogTail(fd);
        ::close(fd);
    }

    // SA_RESETHAND put the default action back; re-raise so the parent sees
    // the real signal, like any other crash.
    ::raise(signal);
    _exit(128 + signal);
}

void installHandlers()
{
    static char altStack[64 * 1024];
    stack_t stack {};
    stack.ss_sp = altStack;
    stack.ss_size = sizeof(altStack);
    sigaltstack(&stack, nullptr);

    // Load libgcc's unwinder now, not inside the signal handler.
    void *warmup[2] = {};
    backtrace(warmup, 2);

    struct sigaction action {};
    action.sa_sigaction = &fatalHandler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    for (const int signal : {SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL
#ifdef SIGSYS
                             , SIGSYS
#endif
                             })
        sigaction(signal, &action, nullptr);
}

} // namespace

namespace Lingmo::Crash {

std::string reportPath()
{
    const char *runtime = std::getenv("XDG_RUNTIME_DIR");
    if (runtime && *runtime)
        return std::string(runtime) + "/lingmo-aurora-crash.txt";
    return "/tmp/lingmo-aurora-crash-" + std::to_string(::getuid()) + ".txt";
}

void install()
{
    const std::string path = reportPath();
    if (path.size() < sizeof(g_reportPath))
        std::memcpy(g_reportPath, path.c_str(), path.size() + 1);
    else
        g_reportPath[0] = '\0';

    base::logging::setHandler([](const base::LogCategory &category, base::LogLevel level,
                                 std::string_view message) {
        std::string line = base::logging::formatLine(category, level, message);
        recordLogLine(line);
        line += '\n';
        writeAll(STDERR_FILENO, line.data(), line.size());
    });

    installHandlers();
}

void writeFailure(const char *reason)
{
    if (!g_reportPath[0])
        return;
    const int fd = ::open(g_reportPath, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0)
        return;
    writeText(fd, "Reason: ");
    writeText(fd, reason ? reason : "The compositor failed to start");
    writeText(fd, "\nProcess: lingmo-aurora\n\nRecent log:\n");
    writeLogTail(fd);
    ::close(fd);
}

} // namespace Lingmo::Crash
