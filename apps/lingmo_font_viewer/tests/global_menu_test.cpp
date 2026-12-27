// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Exercises the viewer's com.canonical.dbusmenu export against a stand-in
// AppMenu.Registrar: the shell finds a "File", "View" and "Help" menu bar,
// the actions it reads match the application, and clicks and disabled states
// reach the window.

#include "globalmenu.h"

#include "base/dbus.h"
#include "base/event_loop.h"
#include "ui/application.h"

#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <poll.h>
#include <string>
#include <tuple>
#include <vector>

using namespace Lingmo;
using namespace std::chrono_literals;

using Layout = std::tuple<int32_t, base::dbus::VariantMap, std::vector<base::dbus::Variant>>;

static void require(bool value, const char* message)
{
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

static void wait(base::EventLoop& loop, const std::function<bool()>& ready, const char* step)
{
    const auto end = std::chrono::steady_clock::now() + 3s;
    while (!ready() && std::chrono::steady_clock::now() < end) {
        pollfd fd{loop.fd(), POLLIN, 0};
        ::poll(&fd, 1, 10);
        loop.dispatch();
    }
    if (!ready())
        std::cerr << "timeout at: " << step << '\n';
    require(ready(), "timed out");
}

static bool hasLabel(const Layout& layout, const std::string& label)
{
    const auto& properties = std::get<1>(layout);
    if (auto it = properties.find("label");
        it != properties.end() && it->second.value<std::string>() == label)
        return true;
    for (const auto& child : std::get<2>(layout)) {
        if (hasLabel(child.value<Layout>(), label))
            return true;
    }
    return false;
}

int main(int argc, char** argv)
{
    ui::Application app(argc, argv, ui::Application::Platform::Headless);
    auto* bus = base::dbus::Connection::session(&app.loop());
    require(bool(bus), "application bus");
    auto shell = base::dbus::Connection::open(base::dbus::Connection::Bus::Session, &app.loop());
    require(bool(shell), "shell bus");

    constexpr auto kRegistrar = "com.canonical.AppMenu.Registrar";
    base::dbus::Object registrar(shell.get(), "/com/canonical/AppMenu/Registrar", kRegistrar);
    bool registered = false;
    uint32_t windowId = 0;
    std::string registeredPath;
    registrar.addMethod("RegisterWindow", [&](uint32_t id, base::dbus::ObjectPath path) {
        windowId = id;
        registeredPath = path.path;
        registered = true;
    });
    bool unregistered = false;
    registrar.addMethod("UnregisterWindow", [&](uint32_t) { unregistered = true; });
    require(registrar.publish(), "registrar object");

    int32_t activated = -1;
    {
        font::GlobalMenu menu(bus, [&](int32_t id) { activated = id; });
        require(!menu.available(), "the menu starts without a registrar");
        require(shell->requestName(kRegistrar), "registrar name");

        wait(app.loop(), [&] { return menu.available(); }, "availability");
        require(registered, "the menu registers with the shell");
        require(windowId == 1, "the registration carries the window id");
        require(registeredPath == "/org/lingmo/FontViewer/Menu", "the registration carries the menu path");

        base::dbus::Proxy proxy(shell.get(), bus->uniqueName(), "/org/lingmo/FontViewer/Menu",
                                "com.canonical.dbusmenu");
        bool ready = false;
        Layout layout;
        uint32_t revision = 0;
        auto layoutCall = proxy.callAsync(
            "GetLayout",
            [&](const base::dbus::Reply& reply) {
                if (reply.isError())
                    std::cerr << "GetLayout error: " << reply.error().name << ' '
                              << reply.error().message << '\n';
                ready = reply.read(revision, layout);
                if (!ready)
                    std::cerr << "GetLayout reply could not be read\n";
            },
            int32_t(0), int32_t(-1), std::vector<std::string>{});
        wait(app.loop(), [&] { return ready; }, "layout");

        require(std::get<2>(layout).size() == 3, "the menu bar has three menus");
        require(hasLabel(layout, "File"), "the File menu is exported");
        require(hasLabel(layout, "View"), "the View menu is exported");
        require(hasLabel(layout, "Help"), "the Help menu is exported");
        require(hasLabel(layout, "Add Fonts…"), "Add Fonts is exported");
        require(hasLabel(layout, "Install Font…"), "Install Font is exported");
        require(hasLabel(layout, "Remove Font…"), "Remove Font is exported");
        require(hasLabel(layout, "Refresh"), "Refresh is exported");
        require(hasLabel(layout, "Quit"), "Quit is exported");
        require(hasLabel(layout, "About Font Manager"), "About is exported");
        require(hasLabel(layout, "All Fonts"), "the categories are exported");
        require(!hasLabel(layout, "Font Manager"), "the app name is not repeated in the menu bar");

        bool clicked = false;
        auto eventCall = proxy.callAsync(
            "Event",
            [&](const base::dbus::Reply& reply) { clicked = !reply.isError(); }, int32_t(4),
            std::string("clicked"), base::dbus::Variant(int32_t(0)), uint32_t(0));
        wait(app.loop(), [&] { return clicked && activated == 4; }, "event");
        require(activated == 4, "a clicked action reaches the window");

        menu.setActionEnabled(3, false);
        bool propertiesReady = false;
        std::vector<std::tuple<int32_t, base::dbus::VariantMap>> properties;
        auto propertiesCall = proxy.callAsync(
            "GetGroupProperties",
            [&](const base::dbus::Reply& reply) { propertiesReady = reply.read(properties); },
            std::vector<int32_t>{3}, std::vector<std::string>{});
        wait(app.loop(), [&] { return propertiesReady; }, "properties");
        bool enabled = true;
        for (const auto& [id, values] : properties) {
            if (id != 3)
                continue;
            if (auto it = values.find("enabled"); it != values.end())
                enabled = it->second.value<bool>();
        }
        require(!enabled, "a disabled action is visible to the shell");
    }

    wait(app.loop(), [&] { return unregistered; }, "unregister");
    std::cout << "Font viewer global menu integration passed\n";
    return 0;
}
