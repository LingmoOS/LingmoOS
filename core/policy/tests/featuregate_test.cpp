// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo-policy/feature_gate.h"

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unistd.h>
#include <vector>

#include <gtest/gtest.h>

using namespace Lingmo::Policy;

namespace {

class FeatureGateTest : public testing::Test
{
protected:
    void SetUp() override
    {
        std::string pattern =
                (std::filesystem::temp_directory_path() / "lingmo-feature-gate-test-XXXXXX").string();
        char *created = ::mkdtemp(pattern.data());
        ASSERT_NE(created, nullptr);
        m_root = created;
        m_snapshots = m_root / "effective";
        std::filesystem::create_directories(m_snapshots);
        m_config = m_root / "features.conf";
    }

    void TearDown() override
    {
        if (!m_root.empty())
            std::filesystem::remove_all(m_root);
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
    std::filesystem::path m_snapshots;
    std::filesystem::path m_config;
};

TEST_F(FeatureGateTest, LockedPolicyOverridesLocalChoiceAndReportsSource)
{
    write(m_snapshots / "computer.conf", R"([meta]
target = computer
revision = 3

[feature org.lingmo.feature.bluetooth.adapter]
component = bluetooth
name = Bluetooth adapter
description = Allow the Bluetooth adapter
configured = disabled
effective = disabled
locked = true
source = gpo-test
activation = live
available = true
blocked-by =
requires =
enforcers = systemd,rfkill,provider
probe = org.lingmo.Bluetooth.Available

[feature org.lingmo.feature.telemetry.reporting]
component = telemetry
name = Telemetry reporting
description = Anonymous usage reporting
configured = not-configured
effective = enabled
locked = false
source = default
activation = relogin
available = true
blocked-by =
requires =
enforcers = provider
probe =
)");

    FeatureGate gate(false);
    gate.setSnapshotDirectory(m_snapshots.string());
    gate.setTarget("computer");
    gate.setConfigPath(m_config.string());
    gate.registerFeature({"org.lingmo.feature.bluetooth.adapter", "bluetooth", "Bluetooth adapter", "",
                          FeatureScope::Computer, FeatureState::Enabled, FeatureActivation::Live, {}, [] {
                              return true;
                          }});
    gate.registerFeature({"org.lingmo.feature.telemetry.reporting", "telemetry", "Reporting", "",
                          FeatureScope::User, FeatureState::Enabled, FeatureActivation::Relogin, {}, [] {
                              return true;
                          }});

    EXPECT_EQ(gate.state("org.lingmo.feature.bluetooth.adapter"), FeatureState::Disabled);
    EXPECT_FALSE(gate.isEnabled("org.lingmo.feature.bluetooth.adapter"));
    EXPECT_TRUE(gate.isLocked("org.lingmo.feature.bluetooth.adapter"));
    EXPECT_TRUE(gate.isAvailable("org.lingmo.feature.bluetooth.adapter"));
    EXPECT_EQ(gate.source("org.lingmo.feature.bluetooth.adapter"), "gpo-test");
    EXPECT_EQ(gate.activation("org.lingmo.feature.bluetooth.adapter"), FeatureActivation::Live);
    EXPECT_FALSE(gate.setLocalEnabled("org.lingmo.feature.bluetooth.adapter", true));

    // Unlocked feature: local choice overrides the snapshot default and is
    // persisted to the config file.
    EXPECT_TRUE(gate.isEnabled("org.lingmo.feature.telemetry.reporting"));
    EXPECT_FALSE(gate.isLocked("org.lingmo.feature.telemetry.reporting"));
    EXPECT_EQ(gate.source("org.lingmo.feature.telemetry.reporting"), "default");
    EXPECT_EQ(gate.activation("org.lingmo.feature.telemetry.reporting"), FeatureActivation::Relogin);
    EXPECT_TRUE(gate.setLocalEnabled("org.lingmo.feature.telemetry.reporting", false));
    EXPECT_EQ(gate.state("org.lingmo.feature.telemetry.reporting"), FeatureState::Disabled);
    EXPECT_FALSE(gate.isEnabled("org.lingmo.feature.telemetry.reporting"));
    EXPECT_EQ(gate.source("org.lingmo.feature.telemetry.reporting"), "local");

    // A second gate reads the persisted local preference.
    FeatureGate second(false);
    second.setSnapshotDirectory(m_snapshots.string());
    second.setTarget("computer");
    second.setConfigPath(m_config.string());
    second.registerFeature({"org.lingmo.feature.telemetry.reporting", "telemetry", "Reporting", "",
                            FeatureScope::User, FeatureState::Enabled, FeatureActivation::Relogin, {}, [] {
                                return true;
                            }});
    EXPECT_FALSE(second.isEnabled("org.lingmo.feature.telemetry.reporting"));
    EXPECT_EQ(second.source("org.lingmo.feature.telemetry.reporting"), "local");
}

TEST_F(FeatureGateTest, ReloadNotifiesChangedFeaturesAndHonoursSubscriptions)
{
    write(m_snapshots / "computer.conf", R"([feature org.lingmo.feature.bluetooth.adapter]
configured = not-configured
effective = enabled
locked = false
source = default
activation = live
available = true
)");

    FeatureGate gate(false);
    gate.setSnapshotDirectory(m_snapshots.string());
    gate.setTarget("computer");
    gate.setConfigPath(m_config.string());
    gate.registerFeature({"org.lingmo.feature.bluetooth.adapter", "bluetooth", "Bluetooth", "",
                          FeatureScope::Computer, FeatureState::Enabled, FeatureActivation::Live, {}, [] {
                              return true;
                          }});
    EXPECT_TRUE(gate.isEnabled("org.lingmo.feature.bluetooth.adapter"));

    std::vector<std::string> changed;
    {
        Subscription subscription = gate.onChanged([&](const std::string &id) {
            changed.push_back(id);
        });

        write(m_snapshots / "computer.conf", R"([feature org.lingmo.feature.bluetooth.adapter]
configured = disabled
effective = disabled
locked = true
source = gpo-test
activation = reboot
available = true
)");
        gate.reload();
        ASSERT_EQ(changed.size(), 1u);
        EXPECT_EQ(changed[0], "org.lingmo.feature.bluetooth.adapter");
        EXPECT_EQ(gate.state("org.lingmo.feature.bluetooth.adapter"), FeatureState::Disabled);
        EXPECT_TRUE(gate.isLocked("org.lingmo.feature.bluetooth.adapter"));
        EXPECT_EQ(gate.activation("org.lingmo.feature.bluetooth.adapter"), FeatureActivation::Reboot);

        // A reload with unchanged contents does not notify.
        gate.reload();
        EXPECT_EQ(changed.size(), 1u);
    }

    // After the subscription is destroyed no callback runs.
    write(m_snapshots / "computer.conf", R"([feature org.lingmo.feature.bluetooth.adapter]
configured = enabled
effective = enabled
locked = true
source = gpo-other
activation = live
available = true
)");
    gate.reload();
    EXPECT_EQ(changed.size(), 1u);
    EXPECT_TRUE(gate.isEnabled("org.lingmo.feature.bluetooth.adapter"));
}

TEST_F(FeatureGateTest, UnavailableFeaturesAreDisabledAndBlocked)
{
    write(m_snapshots / "computer.conf", R"([feature org.lingmo.feature.bluetooth.printing]
component = bluetooth
name = Printing
configured = not-configured
effective = disabled
locked = false
source = default
activation = relogin
available = false
blocked-by = org.lingmo.feature.bluetooth.adapter
requires = org.lingmo.feature.bluetooth.adapter

[feature org.lingmo.feature.camera.capture]
component = camera
name = Camera
configured = not-configured
effective = enabled
locked = false
source = default
activation = live
available = true
)");

    FeatureGate gate(false);
    gate.setSnapshotDirectory(m_snapshots.string());
    gate.setTarget("computer");
    gate.setConfigPath(m_config.string());
    gate.registerFeature({"org.lingmo.feature.bluetooth.printing", "bluetooth", "Printing", "",
                          FeatureScope::Computer, FeatureState::Enabled, FeatureActivation::Relogin, {}, [] {
                              return true;
                          }});
    gate.registerFeature({"org.lingmo.feature.camera.capture", "camera", "Camera", "",
                          FeatureScope::Computer, FeatureState::Enabled, FeatureActivation::Live, {}, [] {
                              return false;
                          }});
    EXPECT_FALSE(gate.isAvailable("org.lingmo.feature.bluetooth.printing"));
    EXPECT_FALSE(gate.isEnabled("org.lingmo.feature.bluetooth.printing"));
    EXPECT_EQ(gate.blockedBy("org.lingmo.feature.bluetooth.printing"),
              "org.lingmo.feature.bluetooth.adapter");
    EXPECT_FALSE(gate.setLocalEnabled("org.lingmo.feature.bluetooth.printing", true));

    // A false probe makes an otherwise enabled feature unavailable.
    EXPECT_FALSE(gate.isAvailable("org.lingmo.feature.camera.capture"));
    EXPECT_FALSE(gate.isEnabled("org.lingmo.feature.camera.capture"));
    EXPECT_EQ(gate.blockedBy("org.lingmo.feature.camera.capture"), "probe");
}

TEST_F(FeatureGateTest, UsesUserSnapshotAndFallsBackToComputerSnapshot)
{
    write(m_snapshots / "computer.conf", R"([feature org.lingmo.feature.telemetry.reporting]
component = telemetry
name = Reporting
configured = not-configured
effective = enabled
locked = false
source = default
activation = live
available = true
)");
    write(m_snapshots / "user-1000.conf", R"([feature org.lingmo.feature.telemetry.reporting]
component = telemetry
name = Reporting
configured = disabled
effective = disabled
locked = true
source = gpo-user
activation = relogin
available = true
)");

    FeatureGate gate(false);
    gate.setSnapshotDirectory(m_snapshots.string());
    gate.setConfigPath(m_config.string());
    gate.setTarget("user:1000");
    EXPECT_EQ(gate.state("org.lingmo.feature.telemetry.reporting"), FeatureState::Disabled);
    EXPECT_TRUE(gate.isLocked("org.lingmo.feature.telemetry.reporting"));
    EXPECT_EQ(gate.source("org.lingmo.feature.telemetry.reporting"), "gpo-user");

    // No user-1001 snapshot: fall back to the computer snapshot.
    gate.setTarget("user:1001");
    EXPECT_EQ(gate.state("org.lingmo.feature.telemetry.reporting"), FeatureState::Enabled);
    EXPECT_FALSE(gate.isLocked("org.lingmo.feature.telemetry.reporting"));
}


TEST_F(FeatureGateTest, WatchesSnapshotChangesAutomatically)
{
    write(m_snapshots / "computer.conf", R"([feature org.lingmo.feature.bluetooth.adapter]
component = bluetooth
name = Bluetooth adapter
configured = not-configured
effective = enabled
locked = false
source = default
activation = live
available = true
)");

    FeatureGate gate;
    gate.setSnapshotDirectory(m_snapshots.string());
    gate.setTarget("computer");
    gate.setConfigPath(m_config.string());
    gate.registerFeature({"org.lingmo.feature.bluetooth.adapter", "bluetooth", "Bluetooth adapter", "",
                          FeatureScope::Computer, FeatureState::Enabled, FeatureActivation::Live, {}, [] {
                              return true;
                          }});
    ASSERT_TRUE(gate.isEnabled("org.lingmo.feature.bluetooth.adapter"));

    std::mutex mutex;
    std::condition_variable condition;
    std::string changedId;
    Subscription subscription = gate.onChanged([&](const std::string &id) {
        std::lock_guard lock(mutex);
        changedId = id;
        condition.notify_all();
    });

    // Replace the snapshot atomically, as lingmo-policyd does.
    write(m_snapshots / "computer.conf.tmp", R"([feature org.lingmo.feature.bluetooth.adapter]
component = bluetooth
name = Bluetooth adapter
configured = disabled
effective = disabled
locked = true
source = gpo-live
activation = live
available = true
)");
    std::filesystem::rename(m_snapshots / "computer.conf.tmp", m_snapshots / "computer.conf");

    {
        std::unique_lock lock(mutex);
        ASSERT_TRUE(condition.wait_for(lock, std::chrono::seconds(3), [&] {
            return changedId == "org.lingmo.feature.bluetooth.adapter";
        }));
    }
    EXPECT_EQ(gate.state("org.lingmo.feature.bluetooth.adapter"), FeatureState::Disabled);
    EXPECT_TRUE(gate.isLocked("org.lingmo.feature.bluetooth.adapter"));
    EXPECT_EQ(gate.source("org.lingmo.feature.bluetooth.adapter"), "gpo-live");
    EXPECT_FALSE(gate.isEnabled("org.lingmo.feature.bluetooth.adapter"));
}

} // namespace
