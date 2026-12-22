// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "registryservice.h"

#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/file.h"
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

class RegistryServiceTest : public testing::Test
{
protected:
    void SetUp() override
    {
        std::string pattern =
                (std::filesystem::temp_directory_path() / "lingmo-registry-service-test-XXXXXX")
                        .string();
        char *created = ::mkdtemp(pattern.data());
        ASSERT_NE(created, nullptr);
        m_root = created;
        m_etc = m_root / "etc";
        m_transactions = m_root / "transactions";
        std::filesystem::create_directories(m_etc);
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

    void write(const std::filesystem::path &path, const std::string &contents)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream output(path, std::ios::binary);
        ASSERT_TRUE(output);
        output.write(contents.data(), std::streamsize(contents.size()));
        ASSERT_TRUE(output);
    }

    std::filesystem::path m_root;
    std::filesystem::path m_etc;
    std::filesystem::path m_transactions;
    pid_t m_polkit = -1;
};

TEST_F(RegistryServiceTest, ServesAuthorizedReadsWritesAndRollbacks)
{
    write(m_etc / "service.conf", "before");
    write(m_root / "outside.conf", "outside");
    std::filesystem::create_symlink("../outside.conf", m_etc / "escape.conf");
    startPolkit(true);

    Lingmo::base::EventLoop loop;
    dbus::Connection *bus = dbus::Connection::session(&loop);
    ASSERT_NE(bus, nullptr);

    EtcFileStore store(m_etc.string(), m_transactions.string());
    RegistryService service(store);
    ASSERT_TRUE(service.exportTo(bus));
    ASSERT_TRUE(bus->requestName("org.lingmo.Registry"));

    const dbus::Proxy registry(bus, "org.lingmo.Registry", "/org/lingmo/Registry",
                               "org.lingmo.Registry");
    std::vector<std::string> files;
    std::string listedError;
    bool listed = false;
    const dbus::PendingCall listCall = registry.callAsync("ListFiles", [&](const dbus::Reply &reply) {
        if (reply.isError())
            listedError = reply.error().name;
        else
            reply.read(files);
        listed = true;
    });
    ASSERT_TRUE(waitFor(loop, [&] { return listed; })) << "ListFiles timed out";
    EXPECT_EQ(listedError, "");
    EXPECT_EQ(files, (std::vector<std::string>{"service.conf"}));

    std::vector<uint8_t> contents;
    std::string resolvedPath;
    std::string readError;
    bool read = false;
    const dbus::PendingCall escapeCall = registry.callAsync("ReadFile", [&](const dbus::Reply &reply) {
        if (reply.isError())
            readError = reply.error().name;
        else
            reply.read(contents, resolvedPath);
        read = true;
    }, std::string("escape.conf"));
    ASSERT_TRUE(waitFor(loop, [&] { return read; })) << "ReadFile timed out";
    EXPECT_EQ(readError, "org.lingmo.Registry.Error.InvalidPath");

    contents.clear();
    resolvedPath.clear();
    readError.clear();
    read = false;
    const dbus::PendingCall readCall = registry.callAsync("ReadFile", [&](const dbus::Reply &reply) {
        if (reply.isError())
            readError = reply.error().name;
        else
            reply.read(contents, resolvedPath);
        read = true;
    }, std::string("service.conf"));
    ASSERT_TRUE(waitFor(loop, [&] { return read; })) << "ReadFile timed out";
    EXPECT_EQ(readError, "");
    EXPECT_EQ(std::string(contents.begin(), contents.end()), "before");

    std::string transactionId;
    std::string writeError;
    bool written = false;
    const dbus::PendingCall writeCall = registry.callAsync("WriteFile", [&](const dbus::Reply &reply) {
        if (reply.isError())
            writeError = reply.error().name;
        else
            reply.read(transactionId);
        written = true;
    }, std::string("service.conf"), resolvedPath, contents,
            std::vector<uint8_t>{'a', 'f', 't', 'e', 'r'});
    ASSERT_TRUE(waitFor(loop, [&] { return written; })) << "WriteFile timed out";
    EXPECT_EQ(writeError, "");
    ASSERT_FALSE(transactionId.empty());
    EXPECT_EQ(*Lingmo::base::file::read((m_etc / "service.conf").string()), "after");

    std::string rollbackError;
    bool rolledBack = false;
    const dbus::PendingCall rollbackCall = registry.callAsync("Rollback", [&](const dbus::Reply &reply) {
        if (reply.isError())
            rollbackError = reply.error().name;
        rolledBack = true;
    }, transactionId);
    ASSERT_TRUE(waitFor(loop, [&] { return rolledBack; })) << "Rollback timed out";
    EXPECT_EQ(rollbackError, "");
    EXPECT_EQ(*Lingmo::base::file::read((m_etc / "service.conf").string()), "before");
    EXPECT_FALSE(std::filesystem::exists(m_transactions / transactionId));
}

TEST_F(RegistryServiceTest, RejectsOperationsWhenPolicyKitDeniesAuthorization)
{
    write(m_etc / "service.conf", "before");
    startPolkit(false);

    Lingmo::base::EventLoop loop;
    dbus::Connection *bus = dbus::Connection::session(&loop);
    ASSERT_NE(bus, nullptr);

    EtcFileStore store(m_etc.string(), m_transactions.string());
    RegistryService service(store);
    ASSERT_TRUE(service.exportTo(bus));
    ASSERT_TRUE(bus->requestName("org.lingmo.Registry"));

    const dbus::Proxy registry(bus, "org.lingmo.Registry", "/org/lingmo/Registry",
                               "org.lingmo.Registry");
    std::string error;
    bool done = false;
    const dbus::PendingCall deniedCall = registry.callAsync("ReadFile", [&](const dbus::Reply &reply) {
        if (reply.isError())
            error = reply.error().name;
        done = true;
    }, std::string("service.conf"));
    ASSERT_TRUE(waitFor(loop, [&] { return done; })) << "ReadFile timed out";
    EXPECT_EQ(error, "org.freedesktop.DBus.Error.AccessDenied");
}

} // namespace
