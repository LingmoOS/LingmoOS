// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "base/dbus.h"
#include "etcfilestore.h"

#include <functional>
#include <memory>

class RegistryService
{
public:
    explicit RegistryService(EtcFileStore &store);

    bool exportTo(Lingmo::Base::DBus::Connection *bus);

private:
    void authorize(Lingmo::Base::DBus::MethodCall &call,
                   std::function<void(Lingmo::Base::DBus::MethodCall &)> operation);

    EtcFileStore &m_store;
    Lingmo::Base::DBus::Connection *m_bus = nullptr;
    std::unique_ptr<Lingmo::Base::DBus::Object> m_object;
};
