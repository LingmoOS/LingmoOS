// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <chrono>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "daemon/integrity.h"

namespace fs = std::filesystem;

namespace {

class IntegrityTree
{
public:
    IntegrityTree()
    {
        static unsigned counter = 0;
        m_root = fs::temp_directory_path()
                / ("lingmo-integrity-" + std::to_string(::getpid()) + "-"
                   + std::to_string(++counter));
        fs::remove_all(m_root);
        fs::create_directories(m_root);
        paths.vendor = (m_root / "vendor").string();
        paths.system = (m_root / "system").string();
        paths.aurora = (m_root / "usr/bin/lingmo-aurora").string();
        paths.auroraRecovery = (m_root / "usr/share/lingmo-aurora/lingmo-aurora.recovery").string();
        paths.backupRoot = (m_root / "var/lib/lingmo-integrity/backup").string();
        paths.reportPath = (m_root / "run/system-integrity.txt").string();
        paths.crashScreen = (m_root / "usr/bin/lingmo-crash-screen").string();
        paths.plymouth = {};
        paths.quitPlymouth = false;
    }

    ~IntegrityTree()
    {
        std::error_code ec;
        fs::remove_all(m_root, ec);
    }

    void makeExecutable(const std::string &path, const std::string &content = "binary")
    {
        fs::create_directories(fs::path(path).parent_path());
        writeFile(path, content, 0755);
    }

    void writeFile(const std::string &path, const std::string &content, mode_t mode = 0644)
    {
        fs::create_directories(fs::path(path).parent_path());
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream << content;
        stream.close();
        ::chmod(path.c_str(), mode);
    }

    void makeHealthy()
    {
        fs::create_directories(paths.vendor);
        fs::create_directories(paths.system);
        makeExecutable(paths.aurora);
    }

    void makeRecovery()
    {
        makeExecutable(paths.auroraRecovery, "#!/bin/sh\nexit 0\n");
    }

    fs::path root() const { return m_root; }
    dm::SystemPaths paths;

private:
    fs::path m_root;
};

} // namespace

TEST(SystemIntegrity, PassesWhenPathsExist)
{
    IntegrityTree tree;
    tree.makeHealthy();
    const dm::SystemCheckResult result = dm::checkSystemIntegrity(tree.paths, true);
    EXPECT_FALSE(result.failed());
    EXPECT_TRUE(result.repairs.empty());
    EXPECT_TRUE(result.unresolved.empty());
}

TEST(SystemIntegrity, RecreatesMissingDirectoriesAndAurora)
{
    IntegrityTree tree;
    tree.makeRecovery();
    const dm::SystemCheckResult result = dm::checkSystemIntegrity(tree.paths, true);

    ASSERT_TRUE(result.failed());
    EXPECT_EQ(result.errors.size(), 3u);
    EXPECT_TRUE(result.unresolved.empty());
    EXPECT_EQ(result.repairs.size(), 3u);

    for (const auto &subdir : {"bin", "etc", "lib", "share", "include", "firmware"})
        EXPECT_TRUE(fs::is_directory(fs::path(tree.paths.vendor) / subdir));
    for (const auto &subdir : {"bin", "etc", "lib", "share", "include", "utils"})
        EXPECT_TRUE(fs::is_directory(fs::path(tree.paths.system) / subdir));
    EXPECT_TRUE(fs::is_regular_file(tree.paths.aurora));
    EXPECT_EQ(::access(tree.paths.aurora.c_str(), X_OK), 0);
}

TEST(SystemIntegrity, MovesInvalidEntriesAsideAndRestoresPermissions)
{
    IntegrityTree tree;
    tree.writeFile(tree.paths.vendor, "not a directory");
    fs::create_directories(tree.paths.system);
    tree.writeFile(tree.paths.aurora, "still a binary", 0644);

    const dm::SystemCheckResult result = dm::checkSystemIntegrity(tree.paths, true);
    ASSERT_TRUE(result.failed());
    EXPECT_TRUE(result.unresolved.empty());
    EXPECT_TRUE(fs::is_directory(tree.paths.vendor));
    EXPECT_TRUE(fs::is_directory(fs::path(tree.paths.vendor) / "bin"));
    EXPECT_EQ(::access(tree.paths.aurora.c_str(), X_OK), 0);

    bool movedAside = false;
    if (fs::is_directory(tree.paths.backupRoot)) {
        for (const auto &entry : fs::directory_iterator(tree.paths.backupRoot)) {
            if (entry.path().filename().string().rfind("vendor.", 0) == 0)
                movedAside = true;
        }
    }
    EXPECT_TRUE(movedAside);
    bool recordedPermission = false;
    for (const std::string &repair : result.repairs) {
        if (repair.find("execute permission") != std::string::npos)
            recordedPermission = true;
    }
    EXPECT_TRUE(recordedPermission);
}

TEST(SystemIntegrity, ReportsUnresolvedWithoutRecoveryCopy)
{
    IntegrityTree tree;
    fs::create_directories(tree.paths.vendor);
    fs::create_directories(tree.paths.system);

    const dm::SystemCheckResult result = dm::checkSystemIntegrity(tree.paths, true);
    ASSERT_TRUE(result.failed());
    EXPECT_EQ(result.errors.size(), 1u);
    EXPECT_EQ(result.unresolved.size(), 1u);
    const std::string report = dm::integrityReport(result);
    EXPECT_NE(report.find("SYSTEM_INTEGRITY_FAILED"), std::string::npos);
    EXPECT_NE(report.find("Unresolved:"), std::string::npos);
    EXPECT_NE(report.find("could not fix"), std::string::npos);
}

TEST(SystemIntegrity, ShowsCrashScreenAndContinuesAfterRepair)
{
    IntegrityTree tree;
    tree.makeRecovery();
    tree.makeExecutable(tree.paths.crashScreen,
                        "#!/bin/sh\nprintf '%s\\n' \"$@\" > " + tree.root().string()
                                + "/screen-args\nexec sleep 30\n");

    const auto started = std::chrono::steady_clock::now();
    const bool ok = dm::runBootIntegrityCheck(tree.paths, 100, 1);
    const auto elapsed = std::chrono::steady_clock::now() - started;

    EXPECT_TRUE(ok);
    EXPECT_GE(elapsed, std::chrono::milliseconds(80));
    EXPECT_TRUE(fs::is_directory(tree.paths.vendor));
    EXPECT_TRUE(fs::is_directory(tree.paths.system));
    EXPECT_EQ(::access(tree.paths.aurora.c_str(), X_OK), 0);

    std::ifstream args((tree.root() / "screen-args").string());
    std::string content((std::istreambuf_iterator<char>(args)), std::istreambuf_iterator<char>());
    EXPECT_NE(content.find("--report"), std::string::npos);
    EXPECT_NE(content.find(tree.paths.reportPath), std::string::npos);
    std::ifstream report(tree.paths.reportPath);
    const std::string reportText((std::istreambuf_iterator<char>(report)),
                                 std::istreambuf_iterator<char>());
    EXPECT_NE(reportText.find("SYSTEM_INTEGRITY_FAILED"), std::string::npos);
    EXPECT_NE(reportText.find("Automatic repair succeeded"), std::string::npos);
}

TEST(SystemIntegrity, ReturnsFailureWhenRepairIsImpossible)
{
    IntegrityTree tree;
    fs::create_directories(tree.paths.vendor);
    fs::create_directories(tree.paths.system);
    tree.makeExecutable(tree.paths.crashScreen,
                        "#!/bin/sh\nprintf '%s\\n' \"$@\" > " + tree.root().string()
                                + "/screen-args\nexec sleep 30\n");

    EXPECT_FALSE(dm::runBootIntegrityCheck(tree.paths, 50, 1));
    EXPECT_TRUE(fs::is_regular_file(tree.paths.reportPath));
    std::ifstream report(tree.paths.reportPath);
    const std::string reportText((std::istreambuf_iterator<char>(report)),
                                 std::istreambuf_iterator<char>());
    EXPECT_NE(reportText.find("Unresolved:"), std::string::npos);
}
