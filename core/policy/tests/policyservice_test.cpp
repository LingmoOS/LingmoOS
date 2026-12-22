// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "policyservice.h"

#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/strings.h"
#include "base/timer.h"

#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

#include <gtest/gtest.h>

namespace dbus = Lingmo::base::dbus;
using namespace std::chrono_literals;
using namespace Lingmo::Policy;

namespace {

bool waitFor(Lingmo::base::EventLoop &loop, const std::function<bool()> &condition,
             std::chrono::milliseconds timeout = 5s)
{
    if (condition())
        return true;
    Lingmo::base::Timer poll(&loop);
    poll.onTimeout = [&] {
        if (condition())
            loop.quit();
    };
    Lingmo::base::Timer limit(&loop);
    limit.setSingleShot(true);
    limit.onTimeout = [&] { loop.quit(); };
    poll.start(5ms);
    limit.start(timeout);
    loop.run();
    poll.stop();
    limit.stop();
    return condition();
}

template<typename... Args>
void callAndWait(Lingmo::base::EventLoop &loop, const dbus::Proxy &proxy, const std::string &method,
                 const std::function<void(const dbus::Reply &)> &handler, Args &&...args)
{
    bool done = false;
    dbus::Reply result;
    {
        const dbus::PendingCall pending = proxy.callAsync(
                method,
                [&](const dbus::Reply &reply) {
                    result = reply;
                    done = true;
                },
                std::forward<Args>(args)...);
        ASSERT_TRUE(waitFor(loop, [&] { return done; })) << method << " timed out";
    }
    handler(result);
}

[[noreturn]] void runPolkit(bool authorized, int readyFd)
{
    Lingmo::base::EventLoop loop;
    dbus::Connection *bus = dbus::Connection::session(&loop);
    if (!bus)
        _exit(1);
    dbus::Object authority(bus, "/org/freedesktop/PolicyKit1/Authority",
                           "org.freedesktop.PolicyKit1.Authority");
    authority.addMethod(
            "CheckAuthorization", "(sa{sv})sa{ss}us", "(bba{ss})",
            [authorized](dbus::MethodCall &call) {
                call.reply(std::tuple<bool, bool, std::map<std::string, std::string>>(
                        authorized, false, {}));
            });
    if (!authority.publish() || !bus->requestName("org.freedesktop.PolicyKit1"))
        _exit(1);
    const char ready = 'R';
    if (::write(readyFd, &ready, 1) != 1)
        _exit(1);
    ::close(readyFd);
    _exit(loop.run());
}

class PolicyServiceTest : public testing::Test
{
protected:
    void SetUp() override
    {
        std::string pattern =
                (std::filesystem::temp_directory_path() / "lingmo-policy-service-test-XXXXXX").string();
        char *created = ::mkdtemp(pattern.data());
        ASSERT_NE(created, nullptr);
        m_root = created;
        m_paths.configRoot = (m_root / "etc").string();
        m_paths.runtimeRoot = (m_root / "run").string();
        m_paths.dataRoot = (m_root / "data").string();
        m_paths.extraDataRoot = "";
        m_paths.transactionRoot = (m_root / "transactions").string();
        write(m_paths.dataRoot + "/definitions/desktop.conf", R"([definition org.lingmo.policy.desktop.locked]
category = Desktop
type = bool
scope = computer
description = Lock the desktop
)");
        write(m_paths.dataRoot + "/features/bluetooth.conf", R"([component]
id = bluetooth
name = Bluetooth

[feature adapter]
name = Bluetooth adapter
scope = computer
default = enabled
activation = live
enforcers = systemd,rfkill

[feature printing]
name = Printing
scope = computer
default = enabled
activation = relogin
requires = org.lingmo.feature.bluetooth.adapter
enforcers = systemd
)");
    }

    void TearDown() override
    {
        if (m_polkit > 0) {
            ::kill(m_polkit, SIGTERM);
            ::waitpid(m_polkit, nullptr, 0);
            m_polkit = -1;
        }
        if (!m_root.empty())
            std::filesystem::remove_all(m_root);
    }

    void startPolkit(bool authorized)
    {
        int ready[2];
        ASSERT_EQ(::pipe(ready), 0);
        m_polkit = ::fork();
        ASSERT_GE(m_polkit, 0);
        if (m_polkit == 0) {
            ::close(ready[0]);
            runPolkit(authorized, ready[1]);
        }
        ::close(ready[1]);
        char marker = 0;
        ASSERT_EQ(::read(ready[0], &marker, 1), 1);
        ::close(ready[0]);
    }

    static void write(const std::filesystem::path &path, const std::string &contents)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream output(path, std::ios::binary);
        ASSERT_TRUE(output);
        output.write(contents.data(), std::streamsize(contents.size()));
        ASSERT_TRUE(output);
    }

    std::filesystem::path m_root;
    PolicyPaths m_paths;
    pid_t m_polkit = -1;
};

TEST_F(PolicyServiceTest, ServesAuthorizedMutationsAndOpenReads)
{
    startPolkit(true);

    Lingmo::base::EventLoop loop;
    dbus::Connection *bus = dbus::Connection::session(&loop);
    ASSERT_NE(bus, nullptr);

    PolicyStore store(m_paths);
    PolicyService service(store);
    ASSERT_TRUE(service.exportTo(bus));
    ASSERT_TRUE(bus->requestName("org.lingmo.Policy"));

    const dbus::Proxy policy(bus, "org.lingmo.Policy", "/org/lingmo/Policy", "org.lingmo.Policy");

    std::map<std::string, dbus::VariantMap> features;
    callAndWait(loop, policy, "ListFeatures", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
        ASSERT_TRUE(reply.read(features));
    });
    ASSERT_EQ(features.size(), 2u);
    EXPECT_EQ(features.at("org.lingmo.feature.bluetooth.adapter").at("scope").value<std::string>(), "computer");
    EXPECT_EQ(features.at("org.lingmo.feature.bluetooth.printing").at("activation").value<std::string>(),
              "relogin");

    std::string gpoId;
    callAndWait(loop, policy, "CreateGPO", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
        ASSERT_TRUE(reply.read(gpoId));
    }, std::string("Managed"));
    ASSERT_FALSE(gpoId.empty());

    callAndWait(loop, policy, "SetAssignments", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
    }, std::string("computer"), std::vector<std::tuple<std::string, bool>>{{gpoId, false}});

    std::string errorName;
    callAndWait(loop, policy, "SetPolicy", [&](const dbus::Reply &reply) {
        errorName = reply.isError() ? reply.error().name : "";
    }, gpoId, std::string("computer"), std::string("org.lingmo.policy.desktop.locked"),
            std::string("not-a-bool"));
    EXPECT_EQ(errorName, "org.lingmo.Policy.Error.InvalidValue");

    callAndWait(loop, policy, "SetPolicy", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
    }, gpoId, std::string("computer"), std::string("org.lingmo.policy.desktop.locked"),
            std::string("true"));

    std::map<std::string, dbus::VariantMap> effective;
    callAndWait(loop, policy, "GetEffective", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
        ASSERT_TRUE(reply.read(effective));
    }, std::string("computer"));
    ASSERT_TRUE(effective.contains("org.lingmo.policy.desktop.locked"));
    EXPECT_EQ(effective.at("org.lingmo.policy.desktop.locked").at("value").value<std::string>(), "true");
    EXPECT_EQ(effective.at("org.lingmo.policy.desktop.locked").at("source").value<std::string>(), gpoId);
    EXPECT_TRUE(effective.at("org.lingmo.policy.desktop.locked").at("locked").value<bool>());

    callAndWait(loop, policy, "SetFeaturePolicy", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
    }, std::string("org.lingmo.feature.bluetooth.adapter"), std::string("computer"),
            std::string("disabled"));

    std::map<std::string, dbus::VariantMap> states;
    callAndWait(loop, policy, "GetFeatureStates", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
        ASSERT_TRUE(reply.read(states));
    }, std::string("computer"));
    ASSERT_TRUE(states.contains("org.lingmo.feature.bluetooth.adapter"));
    EXPECT_EQ(states.at("org.lingmo.feature.bluetooth.adapter").at("effective").value<std::string>(),
              "disabled");
    EXPECT_TRUE(states.at("org.lingmo.feature.bluetooth.adapter").at("locked").value<bool>());
    EXPECT_FALSE(states.at("org.lingmo.feature.bluetooth.printing").at("available").value<bool>());
    EXPECT_EQ(states.at("org.lingmo.feature.bluetooth.printing").at("blockedBy").value<std::string>(),
              "org.lingmo.feature.bluetooth.adapter");

    std::string report;
    callAndWait(loop, policy, "GetReport", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
        ASSERT_TRUE(reply.read(report));
    }, std::string("computer"));
    EXPECT_NE(report.find("\"target\": \"computer\""), std::string::npos) << report;
    EXPECT_NE(report.find("\"org.lingmo.feature.bluetooth.adapter\""), std::string::npos) << report;
    EXPECT_NE(report.find("\"effective\": \"disabled\""), std::string::npos) << report;

    std::vector<std::tuple<std::string, bool>> assignments;
    callAndWait(loop, policy, "GetAssignments", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
        ASSERT_TRUE(reply.read(assignments));
    }, std::string("computer"));
    ASSERT_FALSE(assignments.empty());
    EXPECT_EQ(std::get<0>(assignments.back()), "gpo-local");

    // Replace the assignment list (authorized) then roll it back.
    callAndWait(loop, policy, "SetAssignments", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
    }, std::string("computer"),
            std::vector<std::tuple<std::string, bool>>{{gpoId, false}});
    callAndWait(loop, policy, "GetAssignments", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError());
        ASSERT_TRUE(reply.read(assignments));
    }, std::string("computer"));
    ASSERT_EQ(assignments.size(), 1u);
    EXPECT_EQ(std::get<0>(assignments.front()), gpoId);

    uint64_t revision = 0;
    callAndWait(loop, policy, "Refresh", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
        ASSERT_TRUE(reply.read(revision));
    });
    EXPECT_GT(revision, 0u);

    std::vector<std::string> transactions;
    callAndWait(loop, policy, "ListTransactions", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
        ASSERT_TRUE(reply.read(transactions));
    });
    ASSERT_FALSE(transactions.empty());

    callAndWait(loop, policy, "Rollback", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
    }, std::string("latest"));
    callAndWait(loop, policy, "GetAssignments", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError());
        ASSERT_TRUE(reply.read(assignments));
    }, std::string("computer"));
    ASSERT_FALSE(assignments.empty());
    EXPECT_EQ(std::get<0>(assignments.back()), "gpo-local");
}

TEST_F(PolicyServiceTest, AllowsReadsButRejectsUnauthorizedMutations)
{
    startPolkit(false);

    Lingmo::base::EventLoop loop;
    dbus::Connection *bus = dbus::Connection::session(&loop);
    ASSERT_NE(bus, nullptr);

    PolicyStore store(m_paths);
    PolicyService service(store);
    ASSERT_TRUE(service.exportTo(bus));
    ASSERT_TRUE(bus->requestName("org.lingmo.Policy"));

    const dbus::Proxy policy(bus, "org.lingmo.Policy", "/org/lingmo/Policy", "org.lingmo.Policy");

    std::map<std::string, dbus::VariantMap> features;
    callAndWait(loop, policy, "ListFeatures", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
        ASSERT_TRUE(reply.read(features));
    });
    EXPECT_EQ(features.size(), 2u);

    std::map<std::string, dbus::VariantMap> states;
    callAndWait(loop, policy, "GetFeatureStates", [&](const dbus::Reply &reply) {
        ASSERT_FALSE(reply.isError()) << reply.error().message;
        ASSERT_TRUE(reply.read(states));
    }, std::string("computer"));
    EXPECT_TRUE(states.at("org.lingmo.feature.bluetooth.adapter").at("available").value<bool>());

    std::string errorName;
    callAndWait(loop, policy, "CreateGPO", [&](const dbus::Reply &reply) {
        errorName = reply.isError() ? reply.error().name : "";
    }, std::string("Denied"));
    EXPECT_EQ(errorName, "org.freedesktop.DBus.Error.AccessDenied");

    errorName.clear();
    callAndWait(loop, policy, "SetFeaturePolicy", [&](const dbus::Reply &reply) {
        errorName = reply.isError() ? reply.error().name : "";
    }, std::string("org.lingmo.feature.bluetooth.adapter"), std::string("computer"),
            std::string("disabled"));
    EXPECT_EQ(errorName, "org.freedesktop.DBus.Error.AccessDenied");
    EXPECT_FALSE(std::filesystem::exists(m_paths.configRoot + "/gpos/gpo-local"));
}

} // namespace
