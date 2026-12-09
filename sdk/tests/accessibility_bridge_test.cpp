// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "base/dbus.h"
#include "base/event_loop.h"
#include "ui/accessibility_bridge.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/check_box.h"
#include "ui/view.h"
#include "ui/window.h"

using namespace Lingmo::base;
using namespace Lingmo::base::dbus;
using namespace Lingmo::ui;
using namespace std::chrono_literals;

namespace {

using Reference = std::tuple<std::string, ObjectPath>;

// The bridge on a thread of its own, so the test thread can block on calls.
class BridgeService
{
public:
    explicit BridgeService(Window* window)
    {
        std::promise<bool> ready;
        std::future<bool> future = ready.get_future();
        m_thread = std::thread([this, window, &ready] {
            EventLoop loop;
            m_loop = &loop;
            m_handle = loop.handle();
            std::unique_ptr<Connection> connection = Connection::open(Connection::Bus::Session, &loop);
            if (!connection) {
                ready.set_value(false);
                return;
            }
            m_bridge = std::make_unique<AccessibilityBridge>(std::move(connection), loop);
            m_bridge->add(window);
            m_name = m_bridge->busName();
            m_registered = m_bridge->isRegistered();
            m_ready = !m_name.empty();
            ready.set_value(m_ready);
            loop.run();
            m_bridge.reset();
        });
        m_ready = future.get();
    }

    ~BridgeService()
    {
        if (m_ready)
            m_handle.post([this] { m_loop->quit(); });
        if (m_thread.joinable())
            m_thread.join();
    }

    bool isReady() const { return m_ready; }
    bool isRegistered() const { return m_registered; }
    const std::string& name() const { return m_name; }

    void focus(View* view) { m_handle.post([view] { view->setFocus(); }); }

private:
    std::thread m_thread;
    EventLoop* m_loop = nullptr;
    LoopHandle m_handle;
    std::unique_ptr<AccessibilityBridge> m_bridge;
    std::string m_name;
    bool m_ready = false;
    bool m_registered = false;
};

// Stands in for at-spi2-core's registry: answers Socket.Embed at the root
// path, then does what the real registry does next and sets the application
// object's Id through org.a11y.atspi.Application.
class FakeRegistry
{
public:
    static constexpr int32_t kApplicationId = 42;

    FakeRegistry()
    {
        m_idWrittenFuture = m_idWritten.get_future();
        std::promise<bool> ready;
        std::future<bool> future = ready.get_future();
        m_thread = std::thread([this, &ready] {
            EventLoop loop;
            m_loop = &loop;
            m_handle = loop.handle();
            std::unique_ptr<Connection> connection = Connection::open(Connection::Bus::Session, &loop);
            if (!connection
                || !connection->requestName("org.a11y.atspi.Registry", Connection::DoNotQueue)) {
                ready.set_value(false);
                return;
            }

            Connection* bus = connection.get();
            const std::string registryName = connection->uniqueName();
            Object socket(bus, "/org/a11y/atspi/accessible/root", "org.a11y.atspi.Socket");
            PendingCall pending;
            socket.addMethod("Embed", "(so)", "(so)", [this, bus, registryName, &pending](MethodCall& call) {
                Reference application;
                if (!call.read(application)) {
                    call.replyError("org.a11y.atspi.Error.Invalid", "Embed takes an object reference");
                    return;
                }
                m_embedded = true;
                call.replyWith({Type<Reference>::toVariant(
                    Reference{registryName, ObjectPath{"/org/a11y/atspi/accessible/root"}})});

                Message set = bus->newMethodCall(std::get<0>(application), std::get<1>(application).path,
                                                 "org.freedesktop.DBus.Properties", "Set");
                set.append(std::string("org.a11y.atspi.Application"), std::string("Id"),
                           Variant(int32_t(kApplicationId)));
                pending = bus->callAsync(set, [this](const Reply& reply) {
                    if (!m_idWrittenOnce.exchange(true))
                        m_idWritten.set_value(!reply.isError());
                });
            });
            if (!socket.publish()) {
                ready.set_value(false);
                return;
            }
            ready.set_value(true);
            loop.run();
            pending.reset();
        });
        m_ready = future.get();
    }

    ~FakeRegistry()
    {
        if (m_ready)
            m_handle.post([this] { m_loop->quit(); });
        if (m_thread.joinable())
            m_thread.join();
    }

    bool isReady() const { return m_ready; }
    bool embedded() const { return m_embedded.load(); }

    bool waitForApplicationId(std::chrono::milliseconds limit = 2s)
    {
        if (!m_ready || m_idWrittenFuture.wait_for(limit) != std::future_status::ready)
            return false;
        return m_idWrittenFuture.get();
    }

private:
    std::thread m_thread;
    EventLoop* m_loop = nullptr;
    LoopHandle m_handle;
    std::promise<bool> m_idWritten;
    std::future<bool> m_idWrittenFuture;
    std::atomic<bool> m_idWrittenOnce{false};
    std::atomic<bool> m_embedded{false};
    bool m_ready = false;
};

} // namespace

class AccessibilityBridgeTest : public testing::Test
{
protected:
    void SetUp() override
    {
        if (!std::getenv("DBUS_SESSION_BUS_ADDRESS"))
            GTEST_SKIP() << "No session bus; run the tests in dbus-run-session";

        m_window.setTitle("Lingmo test");
        auto content = std::make_unique<View>();
        content->setGeometry({0, 0, 400, 300});
        m_install = content->addChild<Button>("Install");
        m_install->setGeometry({10, 20, 120, 32});
        m_install->onClicked = [this] { ++m_clicks; };
        m_verify = content->addChild<CheckBox>("Verify the written data");
        m_verify->setGeometry({10, 60, 220, 24});
        m_window.setContentView(std::move(content));
        m_window.resize({400, 300});

        m_connection = Connection::open(Connection::Bus::Session, &m_loop);
        ASSERT_TRUE(m_connection);
        m_service = std::make_unique<BridgeService>(&m_window);
        ASSERT_TRUE(m_service->isReady());
    }

    void runFor(std::chrono::milliseconds limit)
    {
        const int timer = m_loop.startTimer(limit, false, [this] { m_loop.quit(); });
        m_loop.run();
        m_loop.stopTimer(timer);
    }

    std::vector<Reference> childrenOf(const std::string& path)
    {
        Proxy proxy(m_connection.get(), m_service->name(), path, "org.a11y.atspi.Accessible");
        return proxy.call("GetChildren").value<std::vector<Reference>>().value_or(std::vector<Reference>());
    }

    std::string firstChild(const std::string& path)
    {
        const std::vector<Reference> children = childrenOf(path);
        return children.empty() ? std::string() : std::get<1>(children.front()).path;
    }

    // The paths the bridge assigns, in tree order below the application.
    std::string framePath() { return firstChild("/org/a11y/atspi/accessible/root"); }
    std::string contentPath() { return firstChild(framePath()); }
    std::string buttonPath() { return firstChild(contentPath()); }
    std::string checkBoxPath()
    {
        const std::vector<Reference> children = childrenOf(contentPath());
        return children.size() > 1 ? std::get<1>(children[1]).path : std::string();
    }

    Window m_window;
    Button* m_install = nullptr;
    CheckBox* m_verify = nullptr;
    std::atomic<int> m_clicks{0};
    EventLoop m_loop;
    std::unique_ptr<Connection> m_connection;
    std::unique_ptr<BridgeService> m_service;
};

TEST_F(AccessibilityBridgeTest, PublishesTheWindowAsAFrameUnderTheApplication)
{
    Proxy root(m_connection.get(), m_service->name(), "/org/a11y/atspi/accessible/root",
               "org.a11y.atspi.Accessible");
    EXPECT_EQ(root.call("GetRole").value<uint32_t>(), 75u); // ATSPI_ROLE_APPLICATION
    EXPECT_FALSE(root.property<std::string>("Name").value_or("").empty());

    const std::vector<Reference> windows = childrenOf("/org/a11y/atspi/accessible/root");
    ASSERT_EQ(windows.size(), 1u);
    EXPECT_EQ(std::get<0>(windows.front()), m_service->name());

    Proxy frame(m_connection.get(), m_service->name(), framePath(), "org.a11y.atspi.Accessible");
    EXPECT_EQ(frame.call("GetRole").value<uint32_t>(), 23u); // ATSPI_ROLE_FRAME
    EXPECT_EQ(frame.property<std::string>("Name").value_or(""), "Lingmo test");
    EXPECT_EQ(childrenOf(framePath()).size(), 1u);
}

TEST_F(AccessibilityBridgeTest, ExportsControlsWithRolesNamesStatesAndExtents)
{
    Proxy button(m_connection.get(), m_service->name(), buttonPath(), "org.a11y.atspi.Accessible");
    EXPECT_EQ(button.call("GetRole").value<uint32_t>(), 43u); // ATSPI_ROLE_BUTTON
    EXPECT_EQ(button.property<std::string>("Name").value_or(""), "Install");

    const std::vector<uint32_t> states =
        button.call("GetState").value<std::vector<uint32_t>>().value_or(std::vector<uint32_t>());
    ASSERT_GE(states.size(), 2u);
    EXPECT_TRUE(states[0] & (1u << 8));  // ENABLED
    EXPECT_TRUE(states[0] & (1u << 24)); // SENSITIVE
    EXPECT_TRUE(states[0] & (1u << 30)); // VISIBLE

    Proxy component(m_connection.get(), m_service->name(), buttonPath(), "org.a11y.atspi.Component");
    const Reply extentsReply = component.call("GetExtents", uint32_t(1));
    ASSERT_FALSE(extentsReply.isError()) << extentsReply.error().name << ": " << extentsReply.error().message;
    const auto extents = extentsReply.value<std::tuple<int32_t, int32_t, int32_t, int32_t>>();
    ASSERT_TRUE(extents);
    EXPECT_EQ(std::get<2>(*extents), 120);
    EXPECT_EQ(std::get<3>(*extents), 32);

    Proxy checkBox(m_connection.get(), m_service->name(), checkBoxPath(), "org.a11y.atspi.Accessible");
    EXPECT_EQ(checkBox.call("GetRole").value<uint32_t>(), 7u); // ATSPI_ROLE_CHECK_BOX
    EXPECT_EQ(checkBox.property<std::string>("Name").value_or(""), "Verify the written data");
}

TEST_F(AccessibilityBridgeTest, ActionsActivateTheControls)
{
    Proxy action(m_connection.get(), m_service->name(), buttonPath(), "org.a11y.atspi.Action");
    EXPECT_EQ(action.property<int32_t>("NActions").value_or(0), 1);
    EXPECT_EQ(action.call("GetName", int32_t(0)).value<std::string>().value_or(""), "click");
    EXPECT_TRUE(action.call("DoAction", int32_t(0)).value<bool>().value_or(false));
    EXPECT_EQ(m_clicks.load(), 1);

    Proxy checkAction(m_connection.get(), m_service->name(), checkBoxPath(), "org.a11y.atspi.Action");
    EXPECT_TRUE(checkAction.call("DoAction", int32_t(0)).value<bool>().value_or(false));

    Proxy checkBox(m_connection.get(), m_service->name(), checkBoxPath(), "org.a11y.atspi.Accessible");
    const std::vector<uint32_t> states =
        checkBox.call("GetState").value<std::vector<uint32_t>>().value_or(std::vector<uint32_t>());
    ASSERT_GE(states.size(), 2u);
    EXPECT_TRUE(states[0] & (1u << 4)); // CHECKED
}

TEST_F(AccessibilityBridgeTest, FocusChangesAnnounceTheFocusedObject)
{
    MatchRule rule;
    rule.sender = m_service->name();
    rule.path = buttonPath();
    rule.interface = "org.a11y.atspi.Event.Object";
    rule.member = "StateChanged";

    std::atomic<bool> focused{false};
    Match match = m_connection->subscribe(rule, [this, &focused](const Message& message) {
        std::string state;
        int32_t enabled = 0;
        int32_t extra = 0;
        Variant value;
        VariantMap properties;
        if (message.read(state, enabled, extra, value, properties) && state == "focused") {
            focused = enabled == 1;
            m_loop.quit();
        }
    });

    // The match is added asynchronously; a turn of the loop installs it.
    runFor(100ms);
    m_service->focus(m_install);
    runFor(2s);
    EXPECT_TRUE(focused.load());
}

// Registration needs the registry to be up before the bridge, so this case
// has a fixture of its own rather than the one that starts the bridge in setUp.
class AccessibilityBridgeRegistrationTest : public testing::Test
{
protected:
    void SetUp() override
    {
        if (!std::getenv("DBUS_SESSION_BUS_ADDRESS"))
            GTEST_SKIP() << "No session bus; run the tests in dbus-run-session";

        m_window.setTitle("Lingmo registered");
        auto content = std::make_unique<View>();
        content->setGeometry({0, 0, 320, 240});
        m_window.setContentView(std::move(content));
        m_window.resize({320, 240});

        m_connection = Connection::open(Connection::Bus::Session, &m_loop);
        ASSERT_TRUE(m_connection);
    }

    Window m_window;
    EventLoop m_loop;
    std::unique_ptr<Connection> m_connection;
};

TEST_F(AccessibilityBridgeRegistrationTest, HandsTheApplicationToTheRegistry)
{
    FakeRegistry registry;
    ASSERT_TRUE(registry.isReady());

    BridgeService service(&m_window);
    ASSERT_TRUE(service.isReady());
    EXPECT_TRUE(service.isRegistered());
    EXPECT_TRUE(registry.embedded());

    ASSERT_TRUE(registry.waitForApplicationId()) << "The registry could not set the application Id";

    Proxy application(m_connection.get(), service.name(), "/org/a11y/atspi/accessible/root",
                      "org.a11y.atspi.Application");
    EXPECT_EQ(application.property<int32_t>("Id").value_or(-1), FakeRegistry::kApplicationId);
}
