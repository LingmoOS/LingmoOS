// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/statusbar/fcitx_status.h"

#include <cctype>
#include <tuple>
#include <utility>
#include <vector>

#include "core/main_loop.h"

namespace Lingmo::Shell {

namespace {

constexpr char kService[] = "org.fcitx.Fcitx5";
constexpr char kPath[] = "/controller";
constexpr char kInterface[] = "org.fcitx.Fcitx.Controller1";

// The layout's short text: "keyboard-us" and "us-intl" both read "US".
std::string upperLayout(std::string layout)
{
    if (layout.rfind("keyboard-", 0) == 0)
        layout.erase(0, 9);
    const size_t end = layout.find_first_of("-_");
    if (end != std::string::npos)
        layout.resize(end);
    for (char &c : layout)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    if (layout.size() > 3)
        layout.resize(3);
    return layout;
}

// fcitx5's own icon names: the keyboard family shares one, every other input
// method has "fcitx-" before its name ("fcitx-pinyin", "fcitx-rime").
std::string iconFor(const std::string &name)
{
    if (name.empty() || name.rfind("keyboard-", 0) == 0)
        return "input-keyboard";
    return "fcitx-" + name;
}

} // namespace

FcitxStatus::FcitxStatus(base::dbus::Connection *bus)
    : m_controller(bus, kService, kPath, kInterface)
    , m_poll(core::mainLoop())
{
    if (!m_controller.isValid())
        return;
    m_groupChanged = m_controller.onSignal("InputMethodGroupsChanged",
                                           [this](const base::dbus::Message &) { refresh(); });
    m_poll.setInterval(std::chrono::seconds(2));
    m_poll.onTimeout = [this] { queryCurrent(); };
    m_owner = bus->watchName(kService, [this](const std::string &owner) {
        const bool was = m_available;
        m_available = !owner.empty();
        if (m_available && !was)
            m_poll.start();
        else if (!m_available)
            m_poll.stop();
        refresh();
    });
}

FcitxStatus::~FcitxStatus() = default;

void FcitxStatus::toggle() const
{
    // The tray's left click: activate or deactivate the input method.
    if (m_available)
        m_controller.send("Toggle");
}

void FcitxStatus::refresh()
{
    if (!m_available) {
        setCurrent(std::string(), std::string());
        return;
    }
    queryCurrent();
}

void FcitxStatus::setCurrent(std::string icon, std::string label)
{
    if (icon == m_icon && label == m_label)
        return;
    m_icon = std::move(icon);
    m_label = std::move(label);
    changed();
}

void FcitxStatus::queryCurrent()
{
    m_calls.track([this](std::function<void()> finished) {
        return m_controller.callAsync("CurrentInputMethod", [this, finished](const base::dbus::Reply &reply) {
            std::string name;
            if (reply)
                reply.read(name);
            finished();
            if (!name.empty()) {
                setCurrent(iconFor(name), upperLayout(name));
                return;
            }
            // No input context is focused: the group's default layout is what
            // the tray icon shows.
            queryGroup();
        });
    });
}

void FcitxStatus::queryGroup()
{
    m_calls.track([this](std::function<void()> finished) {
        return m_controller.callAsync("CurrentInputMethodGroup", [this, finished](const base::dbus::Reply &reply) {
            std::string group;
            if (reply)
                reply.read(group);
            finished();
            if (group.empty())
                setCurrent(iconFor(std::string()), std::string());
            else
                queryDefaultLayout(std::move(group));
        });
    });
}

void FcitxStatus::queryDefaultLayout(std::string group)
{
    m_calls.track([this, group = std::move(group)](std::function<void()> finished) {
        return m_controller.callAsync(
                "InputMethodGroupInfo",
                [this, finished](const base::dbus::Reply &reply) {
                    std::string layout;
                    std::vector<std::tuple<std::string, std::string>> entries;
                    if (reply)
                        reply.read(layout, entries);
                    setCurrent(iconFor(std::string()), upperLayout(layout));
                    finished();
                },
                group);
    });
}

} // namespace Lingmo::Shell
