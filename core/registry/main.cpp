// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "etcfilestore.h"
#include "registryservice.h"

#include "base/event_loop.h"
#include "base/logging.h"

int main()
{
    Lingmo::Base::EventLoop loop;
    static const Lingmo::Base::LogCategory log("lingmo.registry");

    EtcFileStore store("/etc", "/var/lib/lingmo-registry/transactions");
    RegistryService service(store);
    Lingmo::Base::DBus::Connection *bus = Lingmo::Base::DBus::Connection::system(&loop);
    if (!bus || !service.exportTo(bus) || !bus->requestName("org.lingmo.Registry")) {
        LM_WARNING(log) << "lingmo-registryd: cannot register on the system bus";
        return 1;
    }

    return loop.run();
}
