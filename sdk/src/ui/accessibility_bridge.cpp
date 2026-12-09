// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/accessibility_bridge.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include "base/dbus.h"
#include "base/event_loop.h"
#include "ui/accessibility.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/geometry.h"
#include "ui/toggle_control.h"
#include "ui/view.h"
#include "ui/window.h"

namespace Lingmo::ui {

namespace {

namespace dbus = base::dbus;
using base::EventLoop;

constexpr const char* kRootPath = "/org/a11y/atspi/accessible/root";
constexpr const char* kNullPath = "/org/a11y/atspi/null";
constexpr const char* kRegistryService = "org.a11y.atspi.Registry";
// The registry's root object implements Socket.Embed and emits Available
// from there; org.a11y.atspi.Registry itself only tracks event listeners.
constexpr const char* kRegistryRootPath = "/org/a11y/atspi/accessible/root";
// The AT-SPI event interface and the state names a screen reader listens to.
constexpr const char* kEventObject = "org.a11y.atspi.Event.Object";

constexpr uint32_t kRoleApplication = 75; // ATSPI_ROLE_APPLICATION
constexpr uint32_t kRoleFrame = 23;       // ATSPI_ROLE_FRAME

// A reference to an accessible object: the bus name and the object path.
using Reference = std::tuple<std::string, dbus::ObjectPath>;
// org.a11y.atspi.Accessible.GetRelationSet's elements.
using Relation = std::tuple<uint32_t, std::vector<Reference>>;

Reference nullReference()
{
    return {std::string(), dbus::ObjectPath{kNullPath}};
}

std::string framePath(int id)
{
    return "/org/lingmo/a11y/frame" + std::to_string(id);
}

std::string viewPath(int id)
{
    return "/org/lingmo/a11y/node" + std::to_string(id);
}

// A button, check box or switch draws its text in a child label; announcing
// both would repeat the name, so the label is folded into its control. The
// same rule as accessibilityTree.
bool isInnerLabel(AccessibleRole role, AccessibleRole parent)
{
    if (role != AccessibleRole::Label)
        return false;
    return parent == AccessibleRole::Button || parent == AccessibleRole::CheckBox
        || parent == AccessibleRole::RadioButton || parent == AccessibleRole::Switch;
}

bool isActionable(const View* view)
{
    return dynamic_cast<const Button*>(view) || dynamic_cast<const ToggleControl*>(view);
}

} // namespace

struct AccessibilityBridge::Private : std::enable_shared_from_this<AccessibilityBridge::Private>
{
    enum class Kind {
        Application,
        Frame,
        View,
    };

    struct Node
    {
        Kind kind = Kind::Application;
        View* view = nullptr;
        Window* window = nullptr;
        std::weak_ptr<Node> parent;
        std::vector<std::shared_ptr<Node>> children;
        std::string path;
        int index = -1;
        // The exported interfaces; destroyed when the node leaves the tree.
        std::vector<std::unique_ptr<dbus::Object>> objects;
    };

    Private(std::unique_ptr<dbus::Connection> bus, EventLoop& eventLoop)
        : loop(eventLoop)
        , connection(std::move(bus))
    {
        root = std::make_shared<Node>();
        root->kind = Kind::Application;
        root->path = kRootPath;
        publish(root);

        if (!connection)
            return;

        // The registry may start after the application; register when it
        // says it is available, and once now in case it already is.
        dbus::MatchRule rule;
        rule.sender = kRegistryService;
        rule.path = kRegistryRootPath;
        rule.interface = "org.a11y.atspi.Socket";
        rule.member = "Available";
        available = connection->subscribe(rule, [this](const dbus::Message&) { embed(); });
        embed();
    }

    void add(Window* window);
    void remove(Window* window);
    void refresh();
    void focusChanged(View* previous, View* now);

    void sync();
    void addView(const std::shared_ptr<Node>& parent, View* view, Window* window, std::set<const View*>& seen);
    std::shared_ptr<Node> makeNode(Kind kind);
    void publish(const std::shared_ptr<Node>& node);
    void addAccessible(dbus::Object* object, const std::shared_ptr<Node>& node);
    void addComponent(dbus::Object* object, const std::shared_ptr<Node>& node);
    void addAction(dbus::Object* object, const std::shared_ptr<Node>& node);
    void addApplication(dbus::Object* object);
    void embed();
    void emitStateChanged(const std::shared_ptr<Node>& node, const std::string& state, bool value);

    Reference reference(const std::shared_ptr<Node>& node) const;
    Reference parentReference(const std::shared_ptr<Node>& node) const;
    Reference applicationReference() const;
    std::string nameOf(const std::shared_ptr<Node>& node) const;
    std::string descriptionOf(const std::shared_ptr<Node>& node) const;
    std::string idOf(const std::shared_ptr<Node>& node) const;
    std::string helpOf(const std::shared_ptr<Node>& node) const;
    std::string roleNameOf(const std::shared_ptr<Node>& node) const;
    uint32_t roleOf(const std::shared_ptr<Node>& node) const;
    std::vector<uint32_t> statesOf(const std::shared_ptr<Node>& node) const;
    std::map<std::string, std::string> attributesOf(const std::shared_ptr<Node>& node) const;
    std::vector<std::string> interfacesOf(const std::shared_ptr<Node>& node) const;
    std::tuple<int32_t, int32_t, int32_t, int32_t> extentsOf(const std::shared_ptr<Node>& node,
                                                             uint32_t coordinateType) const;
    PointF windowOrigin(const Window* window) const;
    bool activate(const std::shared_ptr<Node>& node);
    void updateFocusCallback(Window* window);

    EventLoop& loop;
    std::unique_ptr<dbus::Connection> connection;
    std::string applicationName;
    int applicationId = 0;
    bool registered = false;
    dbus::Match available;
    std::vector<Window*> windows;
    std::shared_ptr<Node> root;
    // The nodes keep their paths and objects while their views stay in the
    // tree, so an object reference a client holds stays valid.
    std::map<const Window*, std::shared_ptr<Node>> windowNodes;
    std::map<const View*, std::shared_ptr<Node>> viewNodes;
    int nextFrameId = 1;
    int nextViewId = 1;
};

void AccessibilityBridge::Private::add(Window* window)
{
    if (!window || window->isPopup())
        return;
    if (std::find(windows.begin(), windows.end(), window) != windows.end())
        return;

    windows.push_back(window);
    updateFocusCallback(window);
    sync();
    // The registry may have started since the last window was shown.
    embed();
}

void AccessibilityBridge::Private::remove(Window* window)
{
    if (std::erase(windows, window) > 0)
        sync();
}

void AccessibilityBridge::Private::refresh()
{
    sync();
}

void AccessibilityBridge::Private::updateFocusCallback(Window* window)
{
    std::weak_ptr<Private> weak = weak_from_this();
    window->addFocusViewChangedCallback([weak](View* oldView, View* now) {
        if (const std::shared_ptr<Private> self = weak.lock())
            self->focusChanged(oldView, now);
    });
}

void AccessibilityBridge::Private::focusChanged(View* previous, View* now)
{
    sync();
    if (previous) {
        const auto it = viewNodes.find(previous);
        if (it != viewNodes.end())
            emitStateChanged(it->second, "focused", false);
    }
    if (now) {
        const auto it = viewNodes.find(now);
        if (it != viewNodes.end())
            emitStateChanged(it->second, "focused", true);
    }
}

void AccessibilityBridge::Private::emitStateChanged(const std::shared_ptr<Node>& node, const std::string& state,
                                                     bool value)
{
    if (!connection || !node)
        return;
    connection->emitSignal(node->path, kEventObject, "StateChanged", state, int32_t(value ? 1 : 0), int32_t(0),
                           dbus::Variant(value), dbus::VariantMap{});
}

void AccessibilityBridge::Private::sync()
{
    if (!connection || !root)
        return;

    std::set<const Window*> seenWindows;
    std::set<const View*> seenViews;
    root->children.clear();

    for (Window* window : windows) {
        if (!window)
            continue;
        std::shared_ptr<Node> node;
        const auto existing = windowNodes.find(window);
        if (existing != windowNodes.end()) {
            node = existing->second;
        } else {
            node = makeNode(Kind::Frame);
            windowNodes.emplace(window, node);
            publish(node);
        }
        node->view = nullptr;
        node->window = window;
        node->parent = root;
        node->index = int(root->children.size());
        node->children.clear();
        root->children.push_back(node);
        seenWindows.insert(window);

        // The overlay() accessor creates its view; only content is published
        // until the overlay can be reached without a side effect.
        addView(node, window->contentView(), window, seenViews);
    }

    for (auto it = windowNodes.begin(); it != windowNodes.end();) {
        if (!seenWindows.count(it->first))
            it = windowNodes.erase(it);
        else
            ++it;
    }
    for (auto it = viewNodes.begin(); it != viewNodes.end();) {
        if (!seenViews.count(it->first))
            it = viewNodes.erase(it);
        else
            ++it;
    }
}

void AccessibilityBridge::Private::addView(const std::shared_ptr<Node>& parent, View* view, Window* window,
                                           std::set<const View*>& seen)
{
    if (!view || !view->isVisible())
        return;

    std::shared_ptr<Node> node;
    const auto existing = viewNodes.find(view);
    if (existing != viewNodes.end()) {
        node = existing->second;
    } else {
        node = makeNode(Kind::View);
        node->view = view;
        viewNodes.emplace(view, node);
        publish(node);
    }
    node->view = view;
    node->window = window;
    node->parent = parent;
    node->index = int(parent->children.size());
    node->children.clear();
    parent->children.push_back(node);
    seen.insert(view);

    const AccessibleRole role = accessibleRole(*view);
    for (const auto& child : view->children()) {
        if (isInnerLabel(accessibleRole(*child), role))
            continue;
        addView(node, child.get(), window, seen);
    }
}

std::shared_ptr<AccessibilityBridge::Private::Node> AccessibilityBridge::Private::makeNode(Kind kind)
{
    auto node = std::make_shared<Node>();
    node->kind = kind;
    node->path = kind == Kind::Frame ? framePath(nextFrameId++) : viewPath(nextViewId++);
    return node;
}

void AccessibilityBridge::Private::publish(const std::shared_ptr<Node>& node)
{
    if (!connection || !node)
        return;

    auto accessible = std::make_unique<dbus::Object>(connection.get(), node->path, "org.a11y.atspi.Accessible");
    addAccessible(accessible.get(), node);
    if (accessible->publish())
        node->objects.push_back(std::move(accessible));

    if (node->kind == Kind::Application) {
        auto application = std::make_unique<dbus::Object>(connection.get(), node->path,
                                                          "org.a11y.atspi.Application");
        addApplication(application.get());
        if (application->publish())
            node->objects.push_back(std::move(application));
        return;
    }

    auto component = std::make_unique<dbus::Object>(connection.get(), node->path, "org.a11y.atspi.Component");
    addComponent(component.get(), node);
    if (component->publish())
        node->objects.push_back(std::move(component));

    if (node->kind == Kind::View && isActionable(node->view)) {
        auto action = std::make_unique<dbus::Object>(connection.get(), node->path, "org.a11y.atspi.Action");
        addAction(action.get(), node);
        if (action->publish())
            node->objects.push_back(std::move(action));
    }
}

void AccessibilityBridge::Private::addAccessible(dbus::Object* object, const std::shared_ptr<Node>& node)
{
    object->addProperty("version", [] { return uint32_t(1); });
    object->addProperty("Name", [this, node] { return nameOf(node); });
    object->addProperty("Description", [this, node] { return descriptionOf(node); });
    object->addProperty("Parent", [this, node] { return parentReference(node); });
    object->addProperty("ChildCount", [this, node] {
        sync();
        return int32_t(node->children.size());
    });
    object->addProperty("Locale", [] { return std::string(); });
    object->addProperty("AccessibleId", [this, node] { return idOf(node); });
    object->addProperty("HelpText", [this, node] { return helpOf(node); });

    // A struct return is a single D-Bus argument, not several: a tuple
    // returned from a typed handler would be split into its fields.
    object->addMethod("GetChildAtIndex", "i", "(so)", [this, node](dbus::MethodCall& call) {
        int32_t index = 0;
        call.read(index);
        sync();
        const Reference child = index < 0 || size_t(index) >= node->children.size()
            ? nullReference()
            : reference(node->children[size_t(index)]);
        call.replyWith({dbus::Type<Reference>::toVariant(child)});
    });
    object->addMethod("GetChildren", [this, node] {
        sync();
        std::vector<Reference> children;
        children.reserve(node->children.size());
        for (const auto& child : node->children)
            children.push_back(reference(child));
        return children;
    });
    object->addMethod("GetIndexInParent", [node] { return int32_t(node->index); });
    object->addMethod("GetRelationSet", [] { return std::vector<Relation>(); });
    object->addMethod("GetRole", [this, node] { return roleOf(node); });
    object->addMethod("GetRoleName", [this, node] { return roleNameOf(node); });
    object->addMethod("GetLocalizedRoleName", [this, node] { return roleNameOf(node); });
    object->addMethod("GetState", [this, node] { return statesOf(node); });
    object->addMethod("GetAttributes", [this, node] { return attributesOf(node); });
    object->addMethod("GetApplication", "", "(so)", [this](dbus::MethodCall& call) {
        call.replyWith({dbus::Type<Reference>::toVariant(applicationReference())});
    });
    object->addMethod("GetInterfaces", [this, node] { return interfacesOf(node); });
}

void AccessibilityBridge::Private::addComponent(dbus::Object* object, const std::shared_ptr<Node>& node)
{
    object->addProperty("version", [] { return uint32_t(1); });
    object->addMethod("Contains", [this, node](int32_t x, int32_t y, uint32_t coordinateType) {
        const auto [left, top, width, height] = extentsOf(node, coordinateType);
        return x >= left && x < left + width && y >= top && y < top + height;
    });
    object->addMethod("GetAccessibleAtPoint", "iiu", "(so)", [this, node](dbus::MethodCall& call) {
        call.replyWith({dbus::Type<Reference>::toVariant(reference(node))});
    });
    object->addMethod("GetExtents", "u", "(iiii)", [this, node](dbus::MethodCall& call) {
        uint32_t coordinateType = 0;
        call.read(coordinateType);
        using Extents = std::tuple<int32_t, int32_t, int32_t, int32_t>;
        call.replyWith({dbus::Type<Extents>::toVariant(extentsOf(node, coordinateType))});
    });
    object->addMethod("GetPosition", [this, node](uint32_t coordinateType) {
        const auto [left, top, width, height] = extentsOf(node, coordinateType);
        return std::make_tuple(left, top);
    });
    object->addMethod("GetSize", [this, node] {
        const auto [left, top, width, height] = extentsOf(node, 1);
        return std::make_tuple(width, height);
    });
    object->addMethod("GetLayer", [node] {
        return node->kind == Kind::Frame ? uint32_t(7) : uint32_t(3);
    });
    object->addMethod("GetMDIZOrder", [] { return int16_t(-1); });
    object->addMethod("GrabFocus", [node] {
        View* view = node->view;
        if (!view || !view->isEnabled() || !view->acceptsFocus())
            return false;
        view->setFocus();
        return true;
    });
    object->addMethod("GetAlpha", [node] {
        return node->view ? node->view->opacity() : 1.0;
    });
}

void AccessibilityBridge::Private::addAction(dbus::Object* object, const std::shared_ptr<Node>& node)
{
    object->addProperty("version", [] { return uint32_t(1); });
    object->addProperty("NActions", [] { return int32_t(1); });
    object->addMethod("GetDescription", [](int32_t) { return std::string(); });
    object->addMethod("GetName", [](int32_t) { return std::string("click"); });
    object->addMethod("GetLocalizedName", [](int32_t) { return std::string("Click"); });
    object->addMethod("GetKeyBinding", [](int32_t) { return std::string(); });
    object->addMethod("GetActions", [] {
        return std::vector<std::tuple<std::string, std::string, std::string>>{
            std::make_tuple(std::string("Click"), std::string(), std::string())};
    });
    object->addMethod("DoAction", [this, node](int32_t index) {
        if (index != 0)
            return false;
        return activate(node);
    });
}

void AccessibilityBridge::Private::addApplication(dbus::Object* object)
{
    object->addProperty("ToolkitName", [] { return std::string("Lingmo"); });
    object->addProperty("Version", [] { return std::string("1.0"); });
    object->addProperty("ToolkitVersion", [] { return std::string("1.0"); });
    object->addProperty("AtspiVersion", [] { return std::string("2.1"); });
    object->addProperty("InterfaceVersion", [] { return uint32_t(1); });
    object->addProperty(
        "Id", [this] { return int32_t(applicationId); },
        [this](int32_t value) {
            applicationId = value;
            return true;
        });
    object->addMethod("GetLocale", [](uint32_t) { return std::string(); });
    object->addMethod("GetApplicationBusAddress", [] { return std::string(); });
}

void AccessibilityBridge::Private::embed()
{
    if (!connection || registered)
        return;
    auto call = connection->newMethodCall(kRegistryService, kRegistryRootPath, "org.a11y.atspi.Socket", "Embed");
    call.append(std::make_tuple(connection->uniqueName(), dbus::ObjectPath{kRootPath}));
    const dbus::Reply reply = connection->call(call, std::chrono::milliseconds(2000));
    registered = !reply.isError();
}

bool AccessibilityBridge::Private::activate(const std::shared_ptr<Node>& node)
{
    View* view = node ? node->view : nullptr;
    if (!view || !view->isEnabled())
        return false;

    if (auto* button = dynamic_cast<Button*>(view)) {
        if (button->onClicked)
            button->onClicked();
        return true;
    }
    if (auto* toggle = dynamic_cast<ToggleControl*>(view)) {
        const bool next = !toggle->isChecked();
        toggle->activate();
        emitStateChanged(node, "checked", next);
        return true;
    }
    return false;
}

Reference AccessibilityBridge::Private::reference(const std::shared_ptr<Node>& node) const
{
    if (!node || !connection)
        return nullReference();
    return {connection->uniqueName(), dbus::ObjectPath{node->path}};
}

Reference AccessibilityBridge::Private::parentReference(const std::shared_ptr<Node>& node) const
{
    const std::shared_ptr<Node> parent = node ? node->parent.lock() : nullptr;
    return parent ? reference(parent) : nullReference();
}

Reference AccessibilityBridge::Private::applicationReference() const
{
    if (!connection)
        return nullReference();
    return {connection->uniqueName(), dbus::ObjectPath{kRootPath}};
}

std::string AccessibilityBridge::Private::nameOf(const std::shared_ptr<Node>& node) const
{
    if (!node)
        return {};
    if (node->kind == Kind::Application)
        return applicationName;
    if (node->kind == Kind::Frame)
        return node->window ? node->window->title() : std::string();
    return node->view ? accessibleName(*node->view) : std::string();
}

std::string AccessibilityBridge::Private::descriptionOf(const std::shared_ptr<Node>& node) const
{
    return node && node->view ? node->view->accessibleDescription() : std::string();
}

std::string AccessibilityBridge::Private::idOf(const std::shared_ptr<Node>& node) const
{
    return node && node->view ? node->view->name() : std::string();
}

std::string AccessibilityBridge::Private::helpOf(const std::shared_ptr<Node>& node) const
{
    return node && node->view ? node->view->toolTip() : std::string();
}

std::string AccessibilityBridge::Private::roleNameOf(const std::shared_ptr<Node>& node) const
{
    if (!node)
        return "unknown";
    if (node->kind == Kind::Application)
        return "application";
    if (node->kind == Kind::Frame)
        return "frame";
    return accessibleRoleName(accessibleRole(*node->view));
}

uint32_t AccessibilityBridge::Private::roleOf(const std::shared_ptr<Node>& node) const
{
    if (!node || node->kind == Kind::Application)
        return kRoleApplication;
    if (node->kind == Kind::Frame)
        return kRoleFrame;
    return uint32_t(atspiRole(accessibleRole(*node->view)));
}

std::vector<uint32_t> AccessibilityBridge::Private::statesOf(const std::shared_ptr<Node>& node) const
{
    if (!node)
        return {};
    if (node->kind == Kind::View) {
        const AccessibleStates states = atspiStates(*node->view);
        return {states.first, states.second};
    }

    // The application and its frames are enabled, sensitive and showing;
    // a frame of the active window is active too.
    uint32_t bits = (1u << 8) | (1u << 24) | (1u << 30) | (1u << 25);
    if (node->kind == Kind::Frame && node->window && node->window->isActive())
        bits |= 1u << 1;
    return {bits, 0u};
}

std::map<std::string, std::string> AccessibilityBridge::Private::attributesOf(
    const std::shared_ptr<Node>& node) const
{
    std::map<std::string, std::string> attributes;
    if (node && node->view && !node->view->name().empty())
        attributes.emplace("accessible-id", node->view->name());
    return attributes;
}

std::vector<std::string> AccessibilityBridge::Private::interfacesOf(const std::shared_ptr<Node>& node) const
{
    std::vector<std::string> interfaces{"org.a11y.atspi.Accessible"};
    if (node && node->kind == Kind::Application) {
        interfaces.push_back("org.a11y.atspi.Application");
        return interfaces;
    }
    interfaces.push_back("org.a11y.atspi.Component");
    if (node && node->kind == Kind::View && isActionable(node->view))
        interfaces.push_back("org.a11y.atspi.Action");
    return interfaces;
}

PointF AccessibilityBridge::Private::windowOrigin(const Window* window) const
{
    if (!window)
        return {};
    const std::optional<PointF>& position = window->screenPosition();
    return position ? *position : PointF{};
}

std::tuple<int32_t, int32_t, int32_t, int32_t> AccessibilityBridge::Private::extentsOf(
    const std::shared_ptr<Node>& node, uint32_t coordinateType) const
{
    if (!node)
        return {};

    if (node->kind == Kind::Frame) {
        if (!node->window)
            return {};
        const PointF origin = coordinateType == 0 ? windowOrigin(node->window) : PointF{};
        return {int32_t(origin.x), int32_t(origin.y), int32_t(node->window->size().width),
                int32_t(node->window->size().height)};
    }

    View* view = node->view;
    if (!view)
        return {};
    const RectF geometry = view->geometry();
    PointF origin;
    if (coordinateType == 2) {
        // Relative to the immediate parent.
        origin = {geometry.x, geometry.y};
    } else {
        origin = view->mapToWindow({0, 0});
        if (coordinateType == 0)
            origin += windowOrigin(node->window);
    }
    return {int32_t(origin.x), int32_t(origin.y), int32_t(geometry.width), int32_t(geometry.height)};
}

// The bridges of the loops of this thread, as dbus::Connection does for its
// shared connections.
static thread_local std::map<EventLoop*, std::unique_ptr<AccessibilityBridge>> s_bridges;

static std::unique_ptr<dbus::Connection> findAccessibilityConnection(EventLoop& loop)
{
    dbus::Connection* session = dbus::Connection::session(&loop);
    if (!session)
        return nullptr;
    const dbus::Message call =
        session->newMethodCall("org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus", "GetAddress");
    const dbus::Reply reply = session->call(call, std::chrono::milliseconds(2000));
    const std::optional<std::string> address = reply.value<std::string>();
    if (!address || address->empty())
        return nullptr;
    return dbus::Connection::openAddress(*address, &loop);
}

AccessibilityBridge::AccessibilityBridge(std::unique_ptr<base::dbus::Connection> connection, base::EventLoop& loop)
    : d(std::make_shared<Private>(std::move(connection), loop))
{
    if (Application::instance() && !Application::instance()->applicationId().empty())
        d->applicationName = Application::instance()->applicationId();
    else
        d->applicationName = "Lingmo";
}

AccessibilityBridge::~AccessibilityBridge() = default;

void AccessibilityBridge::addWindow(Window* window)
{
    if (!window)
        return;
    EventLoop* loop = EventLoop::current();
    if (!loop)
        return;

    AccessibilityBridge* bridge = instance();
    if (!bridge) {
        std::unique_ptr<dbus::Connection> connection = findAccessibilityConnection(*loop);
        if (!connection)
            return;
        auto created = std::make_unique<AccessibilityBridge>(std::move(connection), *loop);
        bridge = created.get();
        s_bridges.emplace(loop, std::move(created));
        loop->addDestroyHook([loop] { s_bridges.erase(loop); });
    }
    bridge->add(window);
}

void AccessibilityBridge::removeWindow(Window* window)
{
    if (AccessibilityBridge* bridge = instance())
        bridge->remove(window);
}

AccessibilityBridge* AccessibilityBridge::instance()
{
    EventLoop* loop = EventLoop::current();
    if (!loop)
        return nullptr;
    const auto it = s_bridges.find(loop);
    return it == s_bridges.end() ? nullptr : it->second.get();
}

void AccessibilityBridge::add(Window* window)
{
    d->add(window);
}

void AccessibilityBridge::remove(Window* window)
{
    d->remove(window);
}

void AccessibilityBridge::refresh()
{
    d->refresh();
}

std::string AccessibilityBridge::busName() const
{
    return d->connection ? d->connection->uniqueName() : std::string();
}

bool AccessibilityBridge::isRegistered() const
{
    return d->registered;
}

} // namespace Lingmo::ui
