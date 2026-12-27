// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The GlobalMenu's D-Bus protocol against a mock AppMenu registrar on an
// isolated session bus (run under dbus-run-session): registration with the
// application window id, the exported layout, clicks invoking the actions,
// dynamic state updates and the registrar going away and coming back.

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

using namespace music;
using namespace std::chrono_literals;

namespace {

using Layout = std::tuple<int32_t, Lingmo::base::dbus::VariantMap, std::vector<Lingmo::base::dbus::Variant>>;

void require(bool value, const char* message)
{
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void wait(Lingmo::base::EventLoop& loop, const std::function<bool()>& ready)
{
    const auto end = std::chrono::steady_clock::now() + 3s;
    while (!ready() && std::chrono::steady_clock::now() < end) {
        pollfd fd{loop.fd(), POLLIN, 0};
        ::poll(&fd, 1, 10);
        loop.dispatch();
    }
    require(ready(), "D-Bus menu update timed out");
}

int32_t item(const Layout& layout, const std::string& label)
{
    const auto& properties = std::get<1>(layout);
    if (auto it = properties.find("label"); it != properties.end()
        && it->second.value<std::string>() == label)
        return std::get<0>(layout);
    for (const auto& child : std::get<2>(layout))
        if (auto id = item(child.value<Layout>(), label); id > 0)
            return id;
    return -1;
}

// The test's own little menu: a playback group and the mandatory help group.
struct MenuState
{
    std::string playLabel = "Play";
    bool shuffle = false;
    int nextClicks = 0;
};

std::vector<GlobalMenu::Entry> entriesFor(MenuState& state)
{
    using E = GlobalMenu::Entry;
    E playback;
    playback.label = "Playback";
    E play;
    play.label = state.playLabel;
    play.action = [] {};
    E next;
    next.label = "Next";
    next.action = [&state] { ++state.nextClicks; };
    E shuffle;
    shuffle.label = "Shuffle";
    shuffle.checkable = true;
    shuffle.checked = state.shuffle;
    shuffle.action = [&state] { state.shuffle = !state.shuffle; };
    playback.children = {play, next, shuffle};
    E help;
    help.label = "Help";
    E about;
    about.label = "About Music Player";
    about.action = [] {};
    help.children = {about};
    return {playback, help};
}

} // namespace

int main(int argc, char** argv)
{
    namespace dbus = Lingmo::base::dbus;
    Lingmo::ui::Application app(argc, argv, Lingmo::ui::Application::Platform::Headless);
    auto* bus = dbus::Connection::session(&app.loop());
    require(bus, "application bus");
    auto shell = dbus::Connection::open(dbus::Connection::Bus::Session, &app.loop());
    require(bool(shell), "shell bus");

    constexpr auto registrarName = "com.canonical.AppMenu.Registrar";
    uint32_t registeredId = 0;
    std::string registeredPath;
    int unregisters = 0;
    dbus::Object registrar(shell.get(), "/com/canonical/AppMenu/Registrar", registrarName);
    registrar.addMethod("RegisterWindow", [&](uint32_t id, dbus::ObjectPath path) {
        registeredId = id;
        registeredPath = path.path;
    });
    registrar.addMethod("UnregisterWindow", [&](uint32_t) { ++unregisters; });
    require(registrar.publish(), "registrar object");

    MenuState state;
    auto menu = std::make_unique<GlobalMenu>(bus, [&state] { return entriesFor(state); },
                                             std::function<void()>{});
    require(!menu->isAvailable(), "no registrar yet");

    require(shell->requestName(registrarName), "start global menus");
    wait(app.loop(), [&] { return menu->isAvailable(); });
    require(registeredId == 1, "application window id registered");
    require(registeredPath == GlobalMenu::kPath, "menu object path registered");

    dbus::Proxy proxy(shell.get(), bus->uniqueName(), GlobalMenu::kPath, "com.canonical.dbusmenu");
    Layout layout;
    uint32_t revision = 0;
    auto fetchLayout = [&] {
        bool ready = false;
        auto pending = proxy.callAsync(
            "GetLayout",
            [&](const dbus::Reply& reply) {
                require(reply.read(revision, layout), "menu layout");
                ready = true;
            },
            int32_t(0), int32_t(-1), std::vector<std::string>{});
        wait(app.loop(), [&] { return ready; });
    };
    fetchLayout();
    require(std::get<2>(layout).size() == 2, "playback and help groups");
    require(item(layout, "Help") > 0, "help menu exported");
    require(item(layout, "About Music Player") > 0, "about exported");
    require(item(layout, "Play") > 0, "play label exported");
    const int32_t nextId = item(layout, "Next");
    const int32_t shuffleId = item(layout, "Shuffle");
    require(nextId > 0 && shuffleId > 0, "transport and shuffle exported");

    // A click runs the action exactly once, after the reply.
    bool replied = false;
    auto eventCall = proxy.callAsync(
        "Event", [&](const dbus::Reply&) { replied = true; }, nextId, std::string("clicked"),
        dbus::Variant(uint32_t(0)), uint32_t(0));
    wait(app.loop(), [&] { return replied && state.nextClicks == 1; });
    require(state.nextClicks == 1, "next clicked once");

    // The toggle flips through its action; update() pushes the new state.
    replied = false;
    eventCall = proxy.callAsync(
        "Event", [&](const dbus::Reply&) { replied = true; }, shuffleId, std::string("clicked"),
        dbus::Variant(uint32_t(0)), uint32_t(0));
    wait(app.loop(), [&] { return replied && state.shuffle; });
    menu->update();
    {
        bool ready = false;
        std::vector<std::tuple<int32_t, dbus::VariantMap>> properties;
        auto pending = proxy.callAsync(
            "GetGroupProperties",
            [&](const dbus::Reply& reply) {
                require(reply.read(properties), "group properties");
                ready = true;
            },
            std::vector<int32_t>{shuffleId}, std::vector<std::string>{});
        wait(app.loop(), [&] { return ready; });
        require(properties.size() == 1, "shuffle properties returned");
        const auto& map = std::get<1>(properties.front());
        require(map.at("toggle-state").value<int32_t>() == 1, "shuffle checked after the toggle");
        require(map.at("toggle-type").value<std::string>() == "radio", "toggle type exported");
    }

    // A label change goes out through the same update().
    state.playLabel = "Pause";
    menu->update();
    fetchLayout();
    require(item(layout, "Pause") > 0 && item(layout, "Play") < 0, "play label became pause");

    // The registrar goes away and comes back: availability follows it.
    shell->releaseName(registrarName);
    wait(app.loop(), [&] { return !menu->isAvailable(); });
    require(shell->requestName(registrarName), "restart global menus");
    wait(app.loop(), [&] { return menu->isAvailable(); });

    menu.reset();
    wait(app.loop(), [&] { return unregisters == 1; });

    std::cout << "Music global menu D-Bus integration passed\n";
    return 0;
}
