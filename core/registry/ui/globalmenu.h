// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "base/dbus.h"
#include "base/signal.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace Registry {

class GlobalMenu
{
public:
    struct Entry
    {
        std::string label;
        std::function<void()> action;
        std::string shortcut;
        std::vector<Entry> children;
        bool separator = false;
        bool enabled = true;
    };

    static constexpr const char* kPath = "/org/lingmo/Registry/Menu";

    GlobalMenu(Lingmo::Base::dbus::Connection* bus, std::vector<Entry> entries);
    ~GlobalMenu();

    void update(std::vector<Entry> entries);
    bool isAvailable() const { return m_available; }
    Lingmo::Base::Signal<bool> availabilityChanged;

private:
    using Layout = std::tuple<int32_t, Lingmo::Base::dbus::VariantMap,
                              std::vector<Lingmo::Base::dbus::Variant>>;

    void rebuild();
    const Entry* find(int32_t id) const;
    Lingmo::Base::dbus::VariantMap properties(const Entry& entry) const;
    Layout layout(int32_t id, const std::vector<Entry>& children, int depth) const;
    void registerWindow();
    void setAvailable(bool available);

    Lingmo::Base::dbus::Connection* m_bus;
    Lingmo::Base::dbus::Object m_object;
    std::vector<Entry> m_entries;
    std::map<int32_t, const Entry*> m_ids;
    std::map<const Entry*, int32_t> m_entryIds;
    uint32_t m_revision = 1;
    Lingmo::Base::dbus::NameWatch m_registrar;
    Lingmo::Base::dbus::PendingCall m_registration;
    bool m_available = false;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace Registry
