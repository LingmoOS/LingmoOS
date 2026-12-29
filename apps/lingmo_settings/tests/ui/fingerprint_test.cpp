// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>
#include <systemd/sd-bus.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/timer.h"
#include "pages/fingerprint/fingers.h"
#include "ui/application.h"
#include "ui/label.h"
#include "ui/test_input.h"
#include "ui/view.h"
#include "ui/window.h"
#include "widgets/listrow.h"
#include "window/page.h"
#include "window/settingswindow.h"

using namespace Lingmo;
using namespace Lingmo::ui;
using namespace settings;
using Lingmo::fprint::Finger;
using namespace std::chrono_literals;

namespace {

constexpr const char* kDevicePath = "/net/reactivated/Fprint/Device/0";

int getAllProperties(sd_bus_message* message, void*, sd_bus_error*)
{
    if (!sd_bus_message_is_method_call(message, "org.freedesktop.DBus.Properties", "GetAll"))
        return 0;
    sd_bus_message* reply = nullptr;
    sd_bus_message_new_method_return(message, &reply);
    sd_bus_message_open_container(reply, 'a', "{sv}");
    sd_bus_message_append(reply, "{sv}", "name", "s", "Test Sensor");
    sd_bus_message_append(reply, "{sv}", "scan-type", "s", "press");
    sd_bus_message_append(reply, "{sv}", "num-enroll-stages", "i", int32_t(6));
    sd_bus_message_close_container(reply);
    sd_bus_send(nullptr, reply, nullptr);
    sd_bus_message_unref(reply);
    return 1;
}

// net.reactivated.Fprint on the session bus, on the test's own connection.
struct FakeFprintd
{
    explicit FakeFprintd(base::EventLoop& loop)
        : bus(base::dbus::Connection::open(base::dbus::Connection::Bus::Session, &loop))
        , manager(bus.get(), "/net/reactivated/Fprint/Manager", "net.reactivated.Fprint.Manager")
        , device(bus.get(), kDevicePath, "net.reactivated.Fprint.Device")
    {
        using namespace base::dbus;
        manager.addMethod("GetDefaultDevice", "", "o", [](MethodCall& call) {
            call.reply(ObjectPath{kDevicePath});
        });
        device.addMethod("Claim", "s", "", [this](MethodCall& call) {
            if (!claimError.empty()) {
                call.replyError(claimError, "claim refused");
                return;
            }
            ++claims;
            call.reply();
        });
        device.addMethod("Release", "", "", [this](MethodCall& call) {
            ++releases;
            call.reply();
        });
        device.addMethod("ListEnrolledFingers", "s", "as", [this](MethodCall& call) {
            if (enrolled.empty()) {
                call.replyError("net.reactivated.Fprint.Error.NoEnrolledPrints", "No fingerprints enrolled");
                return;
            }
            call.reply(enrolled);
        });
        device.addMethod("DeleteEnrolledFinger", "s", "", [this](MethodCall& call) {
            std::string finger;
            call.read(finger);
            std::erase(enrolled, finger);
            call.reply();
        });
        device.addMethod("EnrollStart", "s", "", [this](MethodCall& call) {
            if (!enrollError.empty()) {
                call.replyError(enrollError, "Not Authorized: net.reactivated.fprint.device.enroll");
                return;
            }
            call.read(enrolling);
            call.reply();
        });
        device.addMethod("EnrollStop", "", "", [this](MethodCall& call) {
            ++enrollStops;
            call.reply();
        });
        device.addSignal("EnrollStatus", "sb");
        manager.publish();
        device.publish();
        sd_bus_add_object(bus->bus(), &properties, kDevicePath, getAllProperties, this);
    }

    ~FakeFprintd() { sd_bus_slot_unref(properties); }

    bool registerService() { return bus->requestName("net.reactivated.Fprint"); }

    void status(const std::string& result, bool done)
    {
        if (done && result == "enroll-completed")
            enrolled.push_back(enrolling);
        device.emitSignal("EnrollStatus", result, done);
    }

    std::unique_ptr<base::dbus::Connection> bus;
    base::dbus::Object manager;
    base::dbus::Object device;
    sd_bus_slot* properties = nullptr;
    std::vector<std::string> enrolled;
    std::string enrollError;
    std::string claimError;
    std::string enrolling;
    int claims = 0;
    int releases = 0;
    int enrollStops = 0;
};

bool waitFor(const std::function<bool()>& condition, std::chrono::milliseconds timeout = 5s)
{
    base::EventLoop& loop = Application::instance()->loop();
    if (condition())
        return true;
    base::Timer poll(&loop);
    poll.onTimeout = [&] {
        if (condition())
            loop.quit();
    };
    base::Timer limit(&loop);
    limit.setSingleShot(true);
    limit.onTimeout = [&loop] { loop.quit(); };
    poll.start(5ms);
    limit.start(timeout);
    loop.run();
    return condition();
}

View* findView(View* view, const std::string& name)
{
    if (!view)
        return nullptr;
    if (view->name() == name)
        return view;
    for (const auto& child : view->children()) {
        if (View* found = findView(child.get(), name))
            return found;
    }
    return nullptr;
}

bool isShown(View* view)
{
    for (; view; view = view->parent()) {
        if (!view->isVisible())
            return false;
    }
    return true;
}

bool shows(SettingsWindow& window, const std::string& name)
{
    window.window().grab();
    View* view = findView(window.currentPage(), name);
    return view && isShown(view);
}

struct FingerprintPageTest : testing::Test
{
    void SetUp() override
    {
        setFingerprintBus(base::dbus::Connection::session());
        fake = std::make_unique<FakeFprintd>(Application::instance()->loop());
        ASSERT_TRUE(fake->registerService());
    }

    void TearDown() override
    {
        window.reset();
        fake.reset();
        setFingerprintBus(nullptr);
    }

    void openPage()
    {
        window = std::make_unique<SettingsWindow>();
        window->window().setScale(1.5);
        window->window().resize({900, 820});
        window->switchToPage("fingerprint");
        ASSERT_TRUE(waitFor([this] {
            return shows(*window, "fingerprint:list") || shows(*window, "fingerprint:empty");
        }));
        window->window().grab();
    }

    std::unique_ptr<FakeFprintd> fake;
    std::unique_ptr<SettingsWindow> window;
};

} // namespace

TEST(Fingerprint, NewFingerprintsTakeTheIndexFingersFirst)
{
    std::vector<Finger> enrolled;
    EXPECT_EQ(freeFinger(enrolled), Finger::RightIndex);
    enrolled.push_back(Finger::RightIndex);
    EXPECT_EQ(freeFinger(enrolled), Finger::LeftIndex);
    enrolled.push_back(Finger::LeftIndex);
    EXPECT_EQ(freeFinger(enrolled), Finger::RightMiddle);
}

TEST(Fingerprint, AFreedFingerIsTakenAgain)
{
    const std::vector<Finger> enrolled = {Finger::RightIndex, Finger::RightMiddle};
    EXPECT_EQ(freeFinger(enrolled), Finger::LeftIndex);
}

TEST(Fingerprint, NoFingerIsFreeOnceAllAreStored)
{
    std::vector<Finger> enrolled;
    for (int i = 0; i < Lingmo::fprint::kFingerCount; ++i)
        enrolled.push_back(Finger(i));
    EXPECT_FALSE(freeFinger(enrolled));
}

TEST(Fingerprint, TheListFollowsTheOrderOfTheFingers)
{
    const std::vector<Finger> enrolled = {Finger::LeftThumb, Finger::LeftIndex, Finger::RightIndex};
    EXPECT_EQ(inFingerOrder(enrolled), (std::vector<Finger>{Finger::RightIndex, Finger::LeftIndex, Finger::LeftThumb}));
}

TEST(Fingerprint, TheGripIsAskedForInTheLastThird)
{
    EXPECT_EQ(enrollmentStep(0, 21), EnrollmentStep::Place);
    EXPECT_EQ(enrollmentStep(13, 21), EnrollmentStep::Place);
    EXPECT_EQ(enrollmentStep(14, 21), EnrollmentStep::AdjustGrip);
    EXPECT_EQ(enrollmentStep(20, 21), EnrollmentStep::AdjustGrip);
    EXPECT_EQ(enrollmentStep(2, 5), EnrollmentStep::Place);
    EXPECT_EQ(enrollmentStep(3, 5), EnrollmentStep::AdjustGrip);
}

TEST(Fingerprint, ReadersThatWantFewScansAskForNoGrip)
{
    EXPECT_EQ(enrollmentStep(2, 3), EnrollmentStep::Place);
    EXPECT_EQ(enrollmentStep(1, 1), EnrollmentStep::Place);
}

TEST_F(FingerprintPageTest, WithoutFingerprintsThePageInvitesToAddOne)
{
    openPage();
    EXPECT_TRUE(shows(*window, "fingerprint:empty"));
    EXPECT_FALSE(shows(*window, "fingerprint:list"));
    EXPECT_TRUE(shows(*window, "fingerprint:add"));
}

TEST_F(FingerprintPageTest, ListsTheStoredFingerprintsInOrder)
{
    fake->enrolled = {"left-thumb", "right-index-finger"};
    openPage();
    EXPECT_TRUE(shows(*window, "fingerprint:list"));
    EXPECT_FALSE(shows(*window, "fingerprint:empty"));
    EXPECT_TRUE(shows(*window, "fingerprint:row:1"));
    EXPECT_TRUE(shows(*window, "fingerprint:row:2"));
    EXPECT_FALSE(shows(*window, "fingerprint:row:3"));
    EXPECT_TRUE(shows(*window, "fingerprint:add"));
}

TEST_F(FingerprintPageTest, FiveFingerprintsAreTheMost)
{
    fake->enrolled = {"right-index-finger", "left-index-finger", "right-middle-finger",
                      "left-middle-finger", "right-thumb"};
    openPage();
    EXPECT_TRUE(shows(*window, "fingerprint:row:5"));
    EXPECT_FALSE(shows(*window, "fingerprint:add"));
}

TEST_F(FingerprintPageTest, AddingAFingerprintClaimsTheReaderForAFreeFinger)
{
    fake->enrolled = {"right-index-finger"};
    openPage();
    View* add = findView(window->currentPage(), "fingerprint:add");
    ASSERT_TRUE(add != nullptr);
    ASSERT_TRUE(add->isEnabled());
    const PointF centre = add->mapToWindow({add->geometry().width / 2, add->geometry().height / 2});
    TestInput::click(window->window(), centre);
    ASSERT_TRUE(waitFor([this] { return fake->claims == 1; }));
    EXPECT_EQ(fake->enrolling, "left-index-finger");
}

TEST_F(FingerprintPageTest, RefusingThePasswordLeavesThePageUsable)
{
    fake->enrollError = "net.reactivated.Fprint.Error.PermissionDenied";
    openPage();
    View* add = findView(window->currentPage(), "fingerprint:add");
    ASSERT_TRUE(add != nullptr);
    const PointF centre = add->mapToWindow({add->geometry().width / 2, add->geometry().height / 2});
    TestInput::click(window->window(), centre);
    ASSERT_TRUE(waitFor([this] { return fake->releases == 1; }));
    ASSERT_TRUE(waitFor([this] {
        View* button = findView(window->currentPage(), "fingerprint:add");
        return button && button->isEnabled();
    }));
    EXPECT_TRUE(shows(*window, "fingerprint:add"));
}
