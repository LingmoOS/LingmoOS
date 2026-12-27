// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fontwindow.h"

#include "base/dbus.h"
#include "base/i18n.h"
#include "ui/application.h"
#include "ui/window.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <libintl.h>
#include <memory>
#include <string>

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--version") {
            std::puts("Lingmo Font Viewer " FONT_VIEWER_VERSION);
            return 0;
        }
        if (arg == "--help" || arg == "-h") {
            std::puts("Usage: lingmo-font-viewer [FONT-FILE]");
            return 0;
        }
    }

    Lingmo::ui::Application app(argc, argv);
    app.setApplicationId("lingmo-font-viewer");
    Lingmo::I18n::setDomain("lingmo-font-viewer");

    // A per-user install (as in a development prefix) keeps its catalogue
    // under XDG_DATA_HOME; prefer it when it is there.
    {
        const char* dataHome = std::getenv("XDG_DATA_HOME");
        const char* home = std::getenv("HOME");
        const std::string base =
            dataHome && *dataHome ? dataHome : std::string(home ? home : "") + "/.local/share";
        const std::string localeDir = base + "/locale";
        std::error_code error;
        bool hasCatalogue = false;
        if (std::filesystem::is_directory(localeDir, error)) {
            for (std::filesystem::recursive_directory_iterator it(localeDir, error), end;
                 !error && it != end; it.increment(error)) {
                if (it->path().filename() == "lingmo-font-viewer.mo") {
                    hasCatalogue = true;
                    break;
                }
            }
        }
        if (hasCatalogue)
            bindtextdomain("lingmo-font-viewer", localeDir.c_str());
    }

    // The font to open: the first argument, or none (an empty viewer).
    std::string path;
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '-') {
            path = argv[i];
            break;
        }
    }

    // One window per session: a second launch hands its font file and the
    // compositor's activation token to the window that already exists.
    const std::string service = "org.lingmo.FontViewer";
    const std::string objectPath = "/org/lingmo/FontViewer";
    const std::string interface = "org.lingmo.FontViewer";
    const std::string activationToken = app.takeActivationToken();

    Lingmo::base::dbus::Connection* bus = app.sessionBus();
    if (bus && !bus->requestName(service, Lingmo::base::dbus::Connection::DoNotQueue)) {
        auto call = bus->newMethodCall(service, objectPath, interface, "Present");
        call.append(path);
        call.append(activationToken);
        bus->call(call);
        return 0;
    }

    font::FontWindow window(path);
    std::unique_ptr<Lingmo::base::dbus::Object> presenter;
    if (bus) {
        presenter = std::make_unique<Lingmo::base::dbus::Object>(bus, objectPath, interface);
        presenter->addMethod("Present", [&window](std::string fontPath, std::string token) {
            if (!fontPath.empty())
                window.openFont(fontPath);
            if (!token.empty())
                window.window().activate(token);
            else
                window.window().activate();
        });
        presenter->publish();
    }

    window.show();
    return app.run();
}
