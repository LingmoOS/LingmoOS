// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "base/dbus.h"
#include "policystore.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

class PolicyService
{
public:
    explicit PolicyService(Lingmo::Policy::PolicyStore &store);

    bool exportTo(Lingmo::Base::DBus::Connection *bus);

private:
    void authorize(Lingmo::Base::DBus::MethodCall &call,
                   std::function<void(Lingmo::Base::DBus::MethodCall &)> operation);
    void notifyGpo(const std::string &id);
    void notifyChanged(const std::string &scope, const std::string &target);

    Lingmo::Policy::PolicyStore &m_store;
    Lingmo::Base::DBus::Connection *m_bus = nullptr;
    std::unique_ptr<Lingmo::Base::DBus::Object> m_object;
};
