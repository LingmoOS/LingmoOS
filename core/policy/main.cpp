// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "policyservice.h"
#include "policystore.h"

#include "base/event_loop.h"
#include "base/logging.h"

int main()
{
    Lingmo::Base::EventLoop loop;
    static const Lingmo::Base::LogCategory log("lingmo.policy");

    Lingmo::Policy::PolicyStore store(Lingmo::Policy::PolicyPaths{});
    if (const auto refreshed = store.refresh(); !refreshed)
        LM_WARNING(log) << "lingmo-policyd: cannot refresh effective policy: " << refreshed.error.message;

    PolicyService service(store);
    Lingmo::Base::DBus::Connection *bus = Lingmo::Base::DBus::Connection::system(&loop);
    if (!bus || !service.exportTo(bus) || !bus->requestName("org.lingmo.Policy")) {
        LM_WARNING(log) << "lingmo-policyd: cannot register on the system bus";
        return 1;
    }

    return loop.run();
}
