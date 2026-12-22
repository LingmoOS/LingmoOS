// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "globalmenu.h"

#include "base/event_loop.h"

namespace PolicyUI {
namespace {

using Lingmo::Base::dbus::MethodCall;
using Lingmo::Base::dbus::Variant;
using Lingmo::Base::dbus::VariantMap;

constexpr uint32_t kApplicationWindowId = 1;
constexpr char kInterface[] = "com.canonical.dbusmenu";
constexpr char kRegistrar[] = "com.canonical.AppMenu.Registrar";
constexpr char kRegistrarPath[] = "/com/canonical/AppMenu/Registrar";

std::string dbusLabel(const std::string& text)
{
    std::string label;
    for (const char c : text) {
        if (c == '_')
            label += "__";
        else
            label += c;
    }
    return label;
}

} // namespace

GlobalMenu::GlobalMenu(Lingmo::Base::dbus::Connection* bus, std::vector<Entry> entries)
    : m_bus(bus)
    , m_object(bus, kPath, kInterface)
    , m_entries(std::move(entries))
{
    rebuild();
    if (!bus)
        return;

    m_object.addProperty("Version", [] { return uint32_t(3); });
    m_object.addProperty("TextDirection", [] { return std::string("ltr"); });
    m_object.addProperty("Status", [] { return std::string("normal"); });
    m_object.addProperty("IconThemePath", [] { return std::vector<std::string>(); });
    m_object.addMethod("GetLayout", "iias", "u(ia{sv}av)", [this](MethodCall& call) {
        int32_t parent = 0;
        int32_t depth = -1;
        std::vector<std::string> names;
        if (!call.read(parent, depth, names)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Invalid menu layout request");
            return;
        }
        if (parent == 0) {
            call.reply(m_revision, layout(0, m_entries, depth));
            return;
        }
        const Entry* entry = find(parent);
        if (!entry) {
            call.replyError("com.canonical.dbusmenu.Error", "No such item");
            return;
        }
        call.reply(m_revision, layout(parent, entry->children, depth));
    });
    m_object.addMethod("GetGroupProperties", "aias", "a(ia{sv})", [this](MethodCall& call) {
        std::vector<int32_t> ids;
        std::vector<std::string> names;
        if (!call.read(ids, names)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Invalid menu property request");
            return;
        }
        std::vector<std::tuple<int32_t, VariantMap>> result;
        for (const int32_t id : ids) {
            if (const Entry* entry = find(id))
                result.emplace_back(id, properties(*entry));
        }
        call.reply(result);
    });
    m_object.addMethod("GetProperty", "is", "v", [this](MethodCall& call) {
        int32_t id = 0;
        std::string name;
        if (!call.read(id, name)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Invalid menu property request");
            return;
        }
        const Entry* entry = find(id);
        if (!entry) {
            call.replyError("com.canonical.dbusmenu.Error", "No such item");
            return;
        }
        const VariantMap values = properties(*entry);
        const auto found = values.find(name);
        call.reply(found != values.end() ? found->second : Variant(std::string()));
    });
    m_object.addMethod("Event", "isvu", "", [this](MethodCall& call) {
        int32_t id = 0;
        std::string event;
        Variant data;
        uint32_t timestamp = 0;
        if (!call.read(id, event, data, timestamp)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Invalid menu event");
            return;
        }
        call.reply();
        const Entry* entry = find(id);
        if (event != "clicked" || !entry || !entry->action || !entry->enabled)
            return;
        base::EventLoop::current()->post([action = entry->action, alive = m_alive] {
            if (*alive)
                action();
        });
    });
    m_object.addMethod("AboutToShow", "i", "b", [this](MethodCall& call) {
        int32_t id = 0;
        if (!call.read(id)) {
            call.replyError("org.freedesktop.DBus.Error.InvalidArgs", "Invalid menu item");
            return;
        }
        if (id != 0 && !find(id)) {
            call.replyError("com.canonical.dbusmenu.Error", "No such item");
            return;
        }
        call.reply(true);
    });
    m_object.addSignal("LayoutUpdated", "ui");
    m_object.addSignal("ItemsPropertiesUpdated", "a(ia{sv})a(ias)");
    m_object.addSignal("ItemActivationRequested", "iu");
    if (!m_object.publish())
        return;

    m_registrar = bus->watchName(kRegistrar, [this, alive = m_alive](const std::string& owner) {
        if (!*alive)
            return;
        m_registration = {};
        setAvailable(false);
        if (!owner.empty())
            registerWindow();
    });
}

GlobalMenu::~GlobalMenu()
{
    *m_alive = false;
    if (m_bus) {
        Lingmo::Base::dbus::Proxy registrar(m_bus, kRegistrar, kRegistrarPath, kRegistrar);
        registrar.send("UnregisterWindow", kApplicationWindowId);
    }
}

void GlobalMenu::update(std::vector<Entry> entries)
{
    m_entries = std::move(entries);
    rebuild();
    ++m_revision;
    if (m_bus) {
        m_object.emitSignal("LayoutUpdated", m_revision, int32_t(0));
        for (const auto& [id, entry] : m_ids) {
            if (!entry->children.empty())
                m_object.emitSignal("LayoutUpdated", m_revision, id);
        }
    }
}

void GlobalMenu::registerWindow()
{
    Lingmo::Base::dbus::Proxy registrar(m_bus, kRegistrar, kRegistrarPath, kRegistrar);
    m_registration = registrar.callAsync("RegisterWindow", [this, alive = m_alive](const auto& reply) {
        if (*alive)
            setAvailable(!reply.isError());
    }, kApplicationWindowId, Lingmo::Base::dbus::ObjectPath{kPath});
}

void GlobalMenu::setAvailable(bool available)
{
    if (m_available == available)
        return;
    m_available = available;
    availabilityChanged.emit(available);
}

void GlobalMenu::rebuild()
{
    m_ids.clear();
    m_entryIds.clear();
    int32_t next = 1;
    std::function<void(const std::vector<Entry>&)> number = [&](const std::vector<Entry>& entries) {
        for (const Entry& entry : entries) {
            m_ids[next] = &entry;
            m_entryIds[&entry] = next++;
            number(entry.children);
        }
    };
    number(m_entries);
}

const GlobalMenu::Entry* GlobalMenu::find(int32_t id) const
{
    const auto found = m_ids.find(id);
    return found == m_ids.end() ? nullptr : found->second;
}

VariantMap GlobalMenu::properties(const Entry& entry) const
{
    VariantMap result;
    if (entry.separator)
        result["type"] = Variant(std::string("separator"));
    else
        result["label"] = Variant(dbusLabel(entry.label));
    if (!entry.enabled)
        result["enabled"] = Variant(false);
    if (!entry.children.empty())
        result["children-display"] = Variant(std::string("submenu"));
    if (!entry.shortcut.empty())
        result["shortcut"] = Variant(std::vector<std::vector<std::string>>{{entry.shortcut}});
    return result;
}

GlobalMenu::Layout GlobalMenu::layout(int32_t id, const std::vector<Entry>& children, int depth) const
{
    VariantMap itemProperties;
    if (id == 0)
        itemProperties["children-display"] = Variant(std::string("submenu"));
    else if (const Entry* entry = find(id))
        itemProperties = properties(*entry);
    std::vector<Variant> items;
    if (depth != 0) {
        for (const Entry& child : children) {
            const auto childId = m_entryIds.find(&child);
            if (childId != m_entryIds.end())
                items.push_back(Variant(layout(childId->second, child.children, depth < 0 ? -1 : depth - 1)));
        }
    }
    return {id, itemProperties, items};
}

} // namespace PolicyUI
