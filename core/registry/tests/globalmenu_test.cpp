// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Exercises the registry's com.canonical.dbusmenu export against a stand-in
// AppMenu.Registrar: labels, enabled states, shortcuts, actions, updates and
// re-registration after the registrar restarts.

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

static int32_t findId(const Layout& layout, const std::string& label)
{
    const auto& properties = std::get<1>(layout);
    if (auto it = properties.find("label");
        it != properties.end() && it->second.value<std::string>() == label)
        return std::get<0>(layout);
    for (const auto& child : std::get<2>(layout)) {
        if (const int32_t id = findId(child.value<Layout>(), label); id != 0)
            return id;
    }
    return 0;
}

static Registry::GlobalMenu::Entry item(std::string label, std::function<void()> action,
                                        bool enabled = true, std::string shortcut = {})
{
    Registry::GlobalMenu::Entry entry;
    entry.label = std::move(label);
    entry.action = std::move(action);
    entry.enabled = enabled;
    entry.shortcut = std::move(shortcut);
    return entry;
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
    int registrations = 0;
    uint32_t windowId = 0;
    std::string registeredPath;
    registrar.addMethod("RegisterWindow", [&](uint32_t id, base::dbus::ObjectPath path) {
        ++registrations;
        windowId = id;
        registeredPath = path.path;
    });
    bool unregistered = false;
    registrar.addMethod("UnregisterWindow", [&](uint32_t) { unregistered = true; });
    require(registrar.publish(), "registrar object");

    int refreshes = 0;
    int saves = 0;
    int abouts = 0;
    int availableChanges = 0;
    const auto entries = [&] {
        Registry::GlobalMenu::Entry file;
        file.label = "File";
        file.children = {
            item("Refresh", [&] { ++refreshes; }, true, "Ctrl+R"),
            item("Quit", [] {}),
        };
        Registry::GlobalMenu::Entry edit;
        edit.label = "Edit";
        edit.children = {
            item("Save changes", [&] { ++saves; }, false, "Ctrl+S"),
            item("Discard edits", [] {}),
            item("Roll back last save", [] {}),
        };
        Registry::GlobalMenu::Entry help;
        help.label = "Help";
        help.children = {item("About Registry", [&] { ++abouts; }, true, "F1")};
        return std::vector<Registry::GlobalMenu::Entry>{std::move(file), std::move(edit),
                                                        std::move(help)};
    };

    {
        Registry::GlobalMenu menu(bus, entries());
        auto subscription = menu.availabilityChanged.connect([&](bool available) {
            ++availableChanges;
            (void)available;
        });
        require(!menu.isAvailable(), "the menu starts without a registrar");
        require(shell->requestName(kRegistrar), "registrar name");

        wait(app.loop(), [&] { return menu.isAvailable(); }, "availability");
        require(registrations == 1, "the menu registers with the shell");
        require(windowId == 1, "the registration carries the window id");
        require(registeredPath == Registry::GlobalMenu::kPath,
                "the registration carries the menu path");

        base::dbus::Proxy proxy(shell.get(), bus->uniqueName(), Registry::GlobalMenu::kPath,
                                "com.canonical.dbusmenu");
        bool ready = false;
        Layout layout;
        uint32_t revision = 0;
        auto layoutCall = proxy.callAsync(
            "GetLayout",
            [&](const base::dbus::Reply& reply) {
                ready = reply.read(revision, layout);
            },
            int32_t(0), int32_t(-1), std::vector<std::string>{});
        wait(app.loop(), [&] { return ready; }, "layout");

        require(std::get<2>(layout).size() == 3, "the menu bar has three menus");
        require(hasLabel(layout, "File"), "the File menu is exported");
        require(hasLabel(layout, "Edit"), "the Edit menu is exported");
        require(hasLabel(layout, "Help"), "the Help menu is exported");
        require(hasLabel(layout, "Refresh"), "Refresh is exported");
        require(hasLabel(layout, "Quit"), "Quit is exported");
        require(hasLabel(layout, "Save changes"), "Save is exported");
        require(hasLabel(layout, "About Registry"), "About is exported");

        bool propertiesReady = false;
        std::vector<std::tuple<int32_t, base::dbus::VariantMap>> properties;
        auto propertiesCall = proxy.callAsync(
            "GetGroupProperties",
            [&](const base::dbus::Reply& reply) { propertiesReady = reply.read(properties); },
            std::vector<int32_t>{findId(layout, "Save changes"), findId(layout, "About Registry")},
            std::vector<std::string>{});
        wait(app.loop(), [&] { return propertiesReady; }, "properties");
        bool saveEnabled = true;
        bool aboutShortcut = false;
        for (const auto& [id, values] : properties) {
            if (id == findId(layout, "Save changes")) {
                if (auto it = values.find("enabled"); it != values.end())
                    saveEnabled = it->second.value<bool>();
            }
            if (id == findId(layout, "About Registry")) {
                if (auto it = values.find("shortcut"); it != values.end()) {
                    const auto shortcuts =
                            it->second.value<std::vector<std::vector<std::string>>>();
                    aboutShortcut = !shortcuts.empty() && !shortcuts.front().empty()
                                    && shortcuts.front().front() == "F1";
                }
            }
        }
        require(!saveEnabled, "a disabled action is visible to the shell");
        require(aboutShortcut, "a shortcut is visible to the shell");

        bool eventDone = false;
        auto disabledEvent = proxy.callAsync(
            "Event",
            [&](const base::dbus::Reply& reply) { eventDone = !reply.isError(); },
            findId(layout, "Save changes"), std::string("clicked"),
            base::dbus::Variant(int32_t(0)), uint32_t(0));
        wait(app.loop(), [&] { return eventDone; }, "disabled event");
        require(saves == 0, "a disabled action does not run");

        eventDone = false;
        auto refreshEvent = proxy.callAsync(
            "Event",
            [&](const base::dbus::Reply& reply) { eventDone = !reply.isError(); },
            findId(layout, "Refresh"), std::string("clicked"),
            base::dbus::Variant(int32_t(0)), uint32_t(0));
        wait(app.loop(), [&] { return eventDone && refreshes == 1; }, "refresh event");
        require(refreshes == 1, "a clicked action reaches the window");

        menu.update(entries());
        ready = false;
        layout = {};
        auto updatedLayout = proxy.callAsync(
            "GetLayout",
            [&](const base::dbus::Reply& reply) {
                ready = reply.read(revision, layout);
            },
            int32_t(0), int32_t(-1), std::vector<std::string>{});
        wait(app.loop(), [&] { return ready && revision > 1; }, "layout update");
        require(revision > 1, "an update bumps the layout revision");

        shell->releaseName(kRegistrar);
        wait(app.loop(), [&] { return !menu.isAvailable(); }, "registrar loss");
        require(availableChanges >= 2, "losing the registrar restores the fallback");

        require(shell->requestName(kRegistrar), "registrar name again");
        wait(app.loop(), [&] { return menu.isAvailable(); }, "re-registration");
        require(registrations >= 2, "the menu registers again after a registrar restart");
    }

    wait(app.loop(), [&] { return unregistered; }, "unregister");
    std::cout << "Registry global menu integration passed\n";
    return 0;
}
