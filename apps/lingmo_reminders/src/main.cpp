// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <string>

#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/locale.h"
#include "base/session_language.h"
#include "noticeservice.h"
#include "reminderstore.h"
#include "reminderswindow.h"
#include "ui/application.h"

extern char** environ;

namespace {

// The name the background copy holds. A session has one of it, and the window
// asks for the name to know whether its own announcements would be a second
// copy of the same message.
constexpr const char* kWatcherName = "org.lingmo.RemindersWatcher";

// Runs the app's window in a process of its own, detached, as the launcher
// would.
void openWindow()
{
    char* arguments[] = {const_cast<char*>("lingmo-reminders"), nullptr};
    const pid_t child = fork();
    if (child == 0) {
        setsid();
        pid_t pid;
        _exit(posix_spawnp(&pid, arguments[0], nullptr, nullptr, arguments, environ) == 0 ? 0 : 1);
    }
    if (child > 0)
        waitpid(child, nullptr, 0);
}

// The windowless copy the session starts at login: it reads the reminders the
// page writes and announces the ones that come due. It never writes them, so
// the two copies cannot disagree over the file.
int runBackground()
{
    Lingmo::base::Locale::setProcessLocale();
    Lingmo::I18n::setDomain("lingmo-reminders");

    Lingmo::base::EventLoop loop;
    Lingmo::base::dbus::Connection* bus = Lingmo::base::dbus::Connection::session(&loop);
    if (!bus || !bus->requestName(kWatcherName))
        return 0;
    Lingmo::base::SessionLanguage language(bus);

    Reminders::Store store = Reminders::Store::load();
    Reminders::NoticeService notices(store, loop);
    // The page writes the reminders; this copy has to read them again for
    // every look, or it would announce what was there at login.
    notices.setReload([&store] { store = Reminders::Store::load(); });
    notices.setOpen([](const Reminders::Notice&) { openWindow(); });
    notices.start();
    return loop.run();
}

} // namespace

int main(int argc, char** argv)
{
    bool background = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--version") {
            std::puts("Lingmo Reminders " REMINDERS_VERSION);
            return 0;
        }
        if (arg == "--help" || arg == "-h") {
            std::puts("Usage: lingmo-reminders [--background] [--version]");
            std::puts("  --background  announce the reminders that come due, without a window");
            return 0;
        }
        if (arg == "--background")
            background = true;
    }
    if (background)
        return runBackground();

    Lingmo::ui::Application app(argc, argv);
    Lingmo::I18n::setDomain("lingmo-reminders");
    app.setApplicationId("lingmo-reminders");

    Reminders::RemindersWindow window;
    window.show();
    return app.run();
}
