// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
#pragma once


#include <string>

#include "base/dbus.h"
#include "base/signal.h"
#include "base/timer.h"
#include "shell/common/pending_calls.h"

namespace Lingmo::Shell {

// The input method fcitx5 reports, read from its D-Bus controller at
// /controller: the icon its tray would show, and the layout's short text.
// Clicking calls the same Toggle its tray's left click does. With fcitx not
// running there is nothing to show, and the caller falls back to the seat's
// keyboard layout.
class FcitxStatus
{
public:
    explicit FcitxStatus(base::dbus::Connection *bus);
    ~FcitxStatus();

    bool available() const { return m_available; }
    // A theme icon name, such as "input-keyboard" or "fcitx-pinyin".
    const std::string &iconName() const { return m_icon; }
    // "US"-style text for when the icon cannot be drawn.
    const std::string &label() const { return m_label; }
    void toggle() const;

    base::Signal<> changed;

private:
    void refresh();
    void queryCurrent();
    void queryGroup();
    void queryDefaultLayout(std::string group);
    void setCurrent(std::string icon, std::string label);

    base::dbus::Proxy m_controller;
    base::dbus::Match m_groupChanged;
    base::dbus::NameWatch m_owner;
    // fcitx5 has no signal for a switched input method; its tray icon changes,
    // and its controller is read again on this beat.
    base::Timer m_poll;
    PendingCalls m_calls;
    std::string m_icon = "input-keyboard";
    std::string m_label;
    bool m_available = false;
};

} // namespace Lingmo::Shell
