// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "globalmenu.h"

#include "base/event_loop.h"
#include "base/i18n.h"

#include <functional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace font {

using namespace Lingmo::base::dbus;
using Lingmo::I18n::tr;

namespace {
constexpr auto kPath = "/org/lingmo/FontViewer/Menu";
constexpr auto kInterface = "com.canonical.dbusmenu";
constexpr auto kRegistrar = "com.canonical.AppMenu.Registrar";
constexpr auto kRegistrarPath = "/com/canonical/AppMenu/Registrar";

// Menu ids: 0 is the bar. 1 is the application menu, 9 View, 6 Help.
// Actions live under 1, categories (radio items) under 9, About under 6.
constexpr int32_t kIdApp = 1;
constexpr int32_t kIdAdd = 2;
constexpr int32_t kIdRemove = 3;
constexpr int32_t kIdRefresh = 4;
constexpr int32_t kIdQuit = 5;
constexpr int32_t kIdHelp = 6;
constexpr int32_t kIdAbout = 7;
constexpr int32_t kIdInstall = 8;
constexpr int32_t kIdView = 9;
constexpr int32_t kIdAll = 10;
constexpr int32_t kIdComputer = 11;
constexpr int32_t kIdUser = 12;
constexpr int32_t kIdFavorites = 13;
constexpr int32_t kIdChinese = 14;
constexpr int32_t kIdMonospaced = 15;
constexpr int32_t kIdVariable = 16;

bool isSubmenu(int32_t id)
{
    return id == kIdApp || id == kIdView || id == kIdHelp;
}

bool isAction(int32_t id)
{
    return id == kIdAdd || id == kIdInstall || id == kIdRemove || id == kIdRefresh || id == kIdQuit ||
           id == kIdAbout || (id >= kIdAll && id <= kIdVariable);
}

std::string labelFor(int32_t id)
{
    switch (id) {
    case kIdApp:
        // The shell shows the application's menus by their own names; the app
        // name is not repeated there.
        return tr("File");
    case kIdAdd:
        return tr("Add Fonts…");
    case kIdInstall:
        return tr("Install Font…");
    case kIdRemove:
        return tr("Remove Font…");
    case kIdRefresh:
        return tr("Refresh");
    case kIdQuit:
        return tr("Quit");
    case kIdHelp:
        return tr("Help");
    case kIdAbout:
        return tr("About Font Manager");
    case kIdView:
        return tr("View");
    case kIdAll:
        return tr("All Fonts");
    case kIdComputer:
        return tr("Computer");
    case kIdUser:
        return tr("User");
    case kIdFavorites:
        return tr("Favorites");
    case kIdChinese:
        return tr("Chinese");
    case kIdMonospaced:
        return tr("Monospaced");
    case kIdVariable:
        return tr("Variable");
    default:
        return {};
    }
}

} // namespace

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

    const auto propertiesFor = [this](int32_t id) {
        VariantMap properties;
        if (id == 0)
            return properties;
        properties["label"] = Variant(labelFor(id));
        properties["enabled"] = Variant(!m_disabled.contains(id));
        properties["visible"] = Variant(true);
        if (isSubmenu(id))
            properties["children-display"] = Variant(std::string("submenu"));
        if (id >= kIdAll && id <= kIdVariable) {
            properties["toggle-type"] = Variant(std::string("radio"));
            properties["toggle-state"] = Variant(int32_t(id == m_checkedCategory ? 1 : 0));
        }
        return properties;
    };

    const auto childrenOf = [](int32_t id) -> std::vector<int32_t> {
        switch (id) {
        case 0:
            return {kIdApp, kIdView, kIdHelp};
        case kIdApp:
            return {kIdAdd, kIdInstall, kIdRemove, kIdRefresh, kIdQuit};
        case kIdView:
            return {kIdAll, kIdComputer, kIdUser, kIdFavorites, kIdChinese, kIdMonospaced, kIdVariable};
        case kIdHelp:
            return {kIdAbout};
        default:
            return {};
        }
    };

    m_object.addMethod("GetLayout", "iias", "u(ia{sv}av)", [this, propertiesFor, childrenOf](MethodCall& call) {
        int32_t parent = 0;
        int32_t depth = -1;
        std::vector<std::string> props;
        call.read(parent, depth, props);
        using V = Variant;
        using M = VariantMap;
        using Node = std::tuple<int32_t, M, std::vector<V>>;
        std::function<Node(int32_t, int)> build = [&](int32_t id, int remaining) -> Node {
            M properties = propertiesFor(id);
            std::vector<V> children;
            if (remaining != 0) {
                for (const int32_t child : childrenOf(id))
                    children.emplace_back(build(child, remaining < 0 ? -1 : remaining - 1));
            }
            return {id, std::move(properties), std::move(children)};
        };
        Node root = build(parent, depth);
        call.reply(uint32_t(1), root);
    });

    m_object.addMethod("GetGroupProperties", "aias", "a(ia{sv})", [this, propertiesFor](MethodCall& call) {
        std::vector<int32_t> ids;
        std::vector<std::string> names;
        call.read(ids, names);
        std::vector<std::tuple<int32_t, VariantMap>> values;
        for (int32_t id : ids) {
            if (id >= kIdApp && id <= kIdVariable)
                values.emplace_back(id, propertiesFor(id));
        }
        call.reply(values);
    });

    m_object.addMethod("GetProperty", "is", "v", [this, propertiesFor](MethodCall& call) {
        int32_t id = 0;
        std::string key;
        call.read(id, key);
        const VariantMap properties = propertiesFor(id);
        const auto found = properties.find(key);
        call.reply(found == properties.end() ? Variant(std::string()) : found->second);
    });

    m_object.addMethod("Event", "isvu", "", [this](MethodCall& call) {
        int32_t id = 0;
        std::string event;
        call.read(id, event);
        call.reply();
        if (event != "clicked" || !isAction(id))
            return;
        const auto activate = m_activate;
        auto alive = m_alive;
        Lingmo::base::EventLoop::current()->post([activate, id, alive] {
            if (*alive && activate)
                activate(id);
        });
    });

    // True so the shell re-reads the enabled and radio states before showing.
    m_object.addMethod("AboutToShow", "i", "b", [](MethodCall& call) {
        int32_t id = 0;
        call.read(id);
        call.reply(true);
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

void GlobalMenu::setActionEnabled(int32_t id, bool enabled)
{
    if (enabled)
        m_disabled.erase(id);
    else
        m_disabled.insert(id);
}

void GlobalMenu::setCheckedCategory(int32_t id)
{
    m_checkedCategory = id;
}

void GlobalMenu::registerMenu()
{
    if (!m_bus)
        return;
    const uint64_t generation = m_generation;
    auto call = m_bus->newMethodCall(kRegistrar, kRegistrarPath, kRegistrar, "RegisterWindow");
    // The registrar's second argument is an object path, not a plain string.
    call.append(uint32_t(1), ObjectPath(kPath));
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

} // namespace font
