// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "globalmenu.h"

#include "base/event_loop.h"
#include "base/i18n.h"

namespace disk {

using namespace Lingmo::base::dbus;
using Lingmo::I18n::tr;

namespace {
constexpr auto kPath = "/org/lingmo/DiskManager/Menu";
constexpr auto kInterface = "com.canonical.dbusmenu";
constexpr auto kRegistrar = "com.canonical.AppMenu.Registrar";
constexpr auto kRegistrarPath = "/com/canonical/AppMenu/Registrar";

constexpr int32_t kIdRoot = 1;
constexpr int32_t kIdQuit = 2;
constexpr int32_t kIdHelp = 3;
constexpr int32_t kIdAbout = 4;
} // namespace

static std::string labelFor(int32_t id)
{
    switch (id) {
    case kIdRoot:
        return tr("Disk Manager");
    case kIdQuit:
        return tr("Quit");
    case kIdHelp:
        return tr("Help");
    case kIdAbout:
        return tr("About Disk Manager");
    default:
        return {};
    }
}

GlobalMenu::GlobalMenu(Connection* bus, std::function<void(int32_t)> activate)
    : m_bus(bus)
    , m_activate(std::move(activate))
    , m_object(bus, kPath, kInterface)
{
    if (!bus)
        return;

    m_object.addProperty("Version", [] { return uint32_t(3); });
    m_object.addProperty("TextDirection", [] { return std::string("ltr"); });
    m_object.addProperty("Status", [] { return std::string("normal"); });
    m_object.addProperty("IconThemePath", [] { return std::vector<std::string>(); });

    m_object.addMethod("GetLayout", "iias", "u(ia{sv}av)", [this](MethodCall& call) {
        int32_t parent = 0;
        int32_t depth = -1;
        std::vector<std::string> props;
        call.read(parent, depth, props);
        using V = Variant;
        using M = VariantMap;
        std::vector<V> items;
        auto add = [&](int32_t id, std::string label) {
            M p;
            p["label"] = V(std::move(label));
            p["enabled"] = V(true);
            p["visible"] = V(true);
            items.emplace_back(std::tuple<int32_t, M, std::vector<V>>(id, std::move(p), std::vector<V>{}));
        };
        auto submenu = [&](int32_t id, std::string label) {
            M p;
            p["label"] = V(std::move(label));
            p["enabled"] = V(true);
            p["visible"] = V(true);
            p["children-display"] = V(std::string("submenu"));
            items.emplace_back(std::tuple<int32_t, M, std::vector<V>>(id, std::move(p), std::vector<V>{}));
        };
        if (parent == 0) {
            submenu(kIdRoot, tr("Disk Manager"));
            submenu(kIdHelp, tr("Help"));
        } else if (parent == kIdRoot) {
            add(kIdQuit, tr("Quit"));
        } else if (parent == kIdHelp) {
            add(kIdAbout, tr("About Disk Manager"));
        }
        call.reply(uint32_t(1), std::tuple<int32_t, M, std::vector<V>>(parent, std::move(M{}), std::move(items)));
    });

    m_object.addMethod("GetGroupProperties", "aias", "a(ia{sv})", [](MethodCall& call) {
        std::vector<int32_t> ids;
        std::vector<std::string> names;
        call.read(ids, names);
        std::vector<std::tuple<int32_t, VariantMap>> values;
        for (int32_t id : ids) {
            if (id == kIdQuit || id == kIdAbout) {
                VariantMap properties;
                properties["label"] = Variant(labelFor(id));
                properties["enabled"] = Variant(true);
                properties["visible"] = Variant(true);
                values.emplace_back(id, std::move(properties));
            }
        }
        call.reply(values);
    });

    m_object.addMethod("GetProperty", "is", "v", [](MethodCall& call) {
        int32_t id = 0;
        std::string key;
        call.read(id, key);
        if (key == "label")
            call.reply(Variant(labelFor(id)));
        else
            call.reply(Variant(std::string()));
    });

    m_object.addMethod("Event", "isvu", "", [this](MethodCall& call) {
        int32_t id = 0;
        std::string event;
        call.read(id, event);
        call.reply();
        if (event == "clicked" && id != kIdRoot && id != kIdHelp) {
            const auto activate = m_activate;
            auto alive = m_alive;
            Lingmo::base::EventLoop::current()->post([activate, id, alive] {
                if (*alive && activate)
                    activate(id);
            });
        }
    });

    m_object.addMethod("AboutToShow", "i", "b", [](MethodCall& call) {
        int32_t id = 0;
        call.read(id);
        call.reply(false);
    });

    m_object.publish();

    m_watch = bus->watchName(kRegistrar, [this, alive = m_alive](const std::string& owner) {
        if (!*alive)
            return;
        ++m_generation;
        m_registration.reset();
        if (m_available) {
            m_available = false;
            availabilityChanged(false);
        }
        if (!owner.empty())
            registerMenu();
    });
}

void GlobalMenu::registerMenu()
{
    if (!m_bus)
        return;
    const uint64_t generation = m_generation;
    auto call = m_bus->newMethodCall(kRegistrar, kRegistrarPath, kRegistrar, "RegisterWindow");
    call.append(uint32_t(1), std::string(kPath));
    auto alive = m_alive;
    m_registration = m_bus->callAsync(call, [this, alive, generation](const Reply& reply) {
        if (!*alive || generation != m_generation)
            return;
        const bool available = !reply.isError();
        if (m_available != available) {
            m_available = available;
            availabilityChanged(m_available);
        }
    });
}

GlobalMenu::~GlobalMenu()
{
    *m_alive = false;
    m_registration.reset();
    m_watch = {};
    if (m_available && m_bus) {
        auto call = m_bus->newMethodCall(kRegistrar, kRegistrarPath, kRegistrar, "UnregisterWindow");
        call.append(uint32_t(1));
        m_bus->send(call);
    }
}

} // namespace disk
