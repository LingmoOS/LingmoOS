// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "policystore.h"

#include "base/file.h"
#include "base/strings.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <unistd.h>
#include <vector>

#include <gtest/gtest.h>

using namespace Lingmo::Policy;

namespace {

class PolicyStoreTest : public testing::Test
{
protected:
    void SetUp() override
    {
        std::string pattern =
                (std::filesystem::temp_directory_path() / "lingmo-policy-store-test-XXXXXX").string();
        char *created = ::mkdtemp(pattern.data());
        ASSERT_NE(created, nullptr);
        m_root = created;
        m_paths.configRoot = (m_root / "etc").string();
        m_paths.runtimeRoot = (m_root / "run").string();
        m_paths.dataRoot = (m_root / "data").string();
        m_paths.extraDataRoot = "";
        m_paths.transactionRoot = (m_root / "transactions").string();

        write(m_paths.dataRoot + "/definitions/desktop.conf", R"([definition org.lingmo.policy.desktop.theme]
category = Desktop
type = enum
scope = both
values = classic, liquid
description = Desktop theme

[definition org.lingmo.policy.desktop.locked]
category = Desktop
type = bool
scope = computer
description = Lock the desktop

[definition org.lingmo.policy.user.shell]
category = User
type = string
scope = user
description = User shell
)");
        write(m_paths.dataRoot + "/features/bluetooth.conf", R"([component]
id = bluetooth
name = Bluetooth
provider = org.lingmo.Bluetooth
service = lingmo-bluetoothd.service

[feature adapter]
name = Bluetooth adapter
description = Allow the Bluetooth adapter
scope = computer
default = enabled
activation = live
requires =
probe = org.lingmo.Bluetooth.Available
enforcers = systemd,rfkill,provider

[feature printing]
name = Printing
description = Printing service
scope = computer
default = enabled
activation = relogin
requires = org.lingmo.feature.bluetooth.adapter
enforcers = systemd
)");
        write(m_paths.dataRoot + "/features/telemetry.conf", R"([component]
id = telemetry
name = Telemetry

[feature reporting]
name = Reporting
description = Anonymous usage reporting
scope = user
default = enabled
activation = relogin
enforcers = provider
)");
        m_store = std::make_unique<PolicyStore>(m_paths);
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
    PolicyPaths m_paths;
    std::unique_ptr<PolicyStore> m_store;
};

TEST_F(PolicyStoreTest, LoadsDefinitionsAndFeatureCatalog)
{
    const auto definitions = m_store->definitions();
    ASSERT_TRUE(definitions) << definitions.error.message;
    EXPECT_EQ(definitions.value->size(), 6u);
    EXPECT_EQ(definitions.value->at("org.lingmo.policy.desktop.theme").scope, Scope::Both);
    EXPECT_EQ(definitions.value->at("org.lingmo.policy.desktop.theme").type, ValueType::Enum);
    EXPECT_EQ(definitions.value->at("org.lingmo.policy.desktop.locked").scope, Scope::Computer);
    EXPECT_EQ(definitions.value->at("org.lingmo.policy.user.shell").scope, Scope::User);
    EXPECT_EQ(definitions.value->at("org.lingmo.feature.bluetooth.adapter").values,
              (std::vector<std::string>{"enabled", "disabled"}));

    const auto features = m_store->featureList();
    ASSERT_TRUE(features) << features.error.message;
    ASSERT_EQ(features.value->size(), 3u);
    const FeatureManifest &adapter = features.value->at(0);
    EXPECT_EQ(adapter.id, "org.lingmo.feature.bluetooth.adapter");
    EXPECT_EQ(adapter.component, "bluetooth");
    EXPECT_EQ(adapter.defaultState, "enabled");
    EXPECT_EQ(adapter.activation, Activation::Live);
    EXPECT_EQ(adapter.enforcers, (std::vector<std::string>{"systemd", "rfkill", "provider"}));
    const FeatureManifest &printing = features.value->at(1);
    EXPECT_EQ(printing.requirements, (std::vector<std::string>{"org.lingmo.feature.bluetooth.adapter"}));
    EXPECT_EQ(printing.activation, Activation::Relogin);
    const FeatureManifest &reporting = features.value->at(2);
    EXPECT_EQ(reporting.scope, Scope::User);
}

TEST_F(PolicyStoreTest, RejectsDependencyCyclesAndDuplicates)
{
    const std::string root = (m_root / "cycle").string();
    PolicyPaths paths = m_paths;
    paths.dataRoot = root;
    write(root + "/features/cycle.conf", R"([component]
id = cycle

[feature first]
requires = org.lingmo.feature.cycle.second

[feature second]
requires = org.lingmo.feature.cycle.first
)");
    PolicyStore cycle(paths);
    const auto features = cycle.featureList();
    EXPECT_FALSE(features);
    EXPECT_EQ(features.error.name, "org.lingmo.Policy.Error.InvalidValue");

    write(root + "/features/duplicate.conf", R"([component]
id = cycle

[feature first]
requires =
)");
    PolicyStore duplicate(paths);
    EXPECT_FALSE(duplicate.featureList());
}

TEST_F(PolicyStoreTest, CreatesEditsAndDeletesGpo)
{
    const auto created = m_store->createGpo("Workstation");
    ASSERT_TRUE(created) << created.error.message;
    const std::string id = *created.value;
    EXPECT_TRUE(Lingmo::base::strings::startsWith(id, "gpo-"));

    auto gpo = m_store->getGpo(id);
    ASSERT_TRUE(gpo) << gpo.error.message;
    EXPECT_EQ(gpo.value->name, "Workstation");
    EXPECT_EQ(gpo.value->version, 1u);

    EXPECT_EQ(m_store->setPolicy(id, "computer", "unknown.key", "true").error.name,
              "org.lingmo.Policy.Error.NotFound");
    EXPECT_EQ(m_store->setPolicy(id, "computer", "org.lingmo.policy.desktop.locked", "true").error.name,
              "");
    EXPECT_EQ(m_store->setPolicy(id, "computer", "org.lingmo.policy.desktop.locked", "yes").error.name,
              "org.lingmo.Policy.Error.InvalidValue");
    EXPECT_EQ(m_store->setPolicy(id, "computer", "org.lingmo.policy.desktop.theme", "neon").error.name,
              "org.lingmo.Policy.Error.InvalidValue");
    EXPECT_EQ(m_store->setPolicy(id, "computer", "org.lingmo.policy.user.shell", "/bin/sh").error.name,
              "org.lingmo.Policy.Error.InvalidValue");
    EXPECT_EQ(m_store->setPolicy(id, "user:1000", "org.lingmo.policy.desktop.locked", "true").error.name,
              "org.lingmo.Policy.Error.InvalidValue");
    EXPECT_EQ(m_store->setPolicy(id, "user:1000", "org.lingmo.policy.desktop.theme", "liquid").error.name,
              "");
    EXPECT_EQ(m_store->setPolicy(id, "computer", "org.lingmo.policy.user.shell", "a\nb").error.name,
              "org.lingmo.Policy.Error.InvalidValue");

    gpo = m_store->getGpo(id);
    ASSERT_TRUE(gpo);
    EXPECT_EQ(gpo.value->computerPolicies.at("org.lingmo.policy.desktop.locked"), "true");
    EXPECT_EQ(gpo.value->userPoliciesByUid.at(1000).at("org.lingmo.policy.desktop.theme"), "liquid");
    EXPECT_GT(gpo.value->version, 1u);

    EXPECT_TRUE(m_store->unsetPolicy(id, "computer", "org.lingmo.policy.desktop.locked"));
    gpo = m_store->getGpo(id);
    ASSERT_TRUE(gpo);
    EXPECT_FALSE(gpo.value->computerPolicies.contains("org.lingmo.policy.desktop.locked"));

    EXPECT_TRUE(m_store->setGpoHalfEnabled(id, "user", false));
    gpo = m_store->getGpo(id);
    ASSERT_TRUE(gpo);
    EXPECT_FALSE(gpo.value->userEnabled);
    EXPECT_TRUE(gpo.value->computerEnabled);
    EXPECT_EQ(m_store->setGpoHalfEnabled(id, "bogus", true).error.name,
              "org.lingmo.Policy.Error.InvalidArgs");

    EXPECT_FALSE(m_store->createGpo("  "));
    EXPECT_FALSE(m_store->setPolicy("not-a-gpo", "computer", "org.lingmo.policy.desktop.locked", "true"));

    EXPECT_TRUE(m_store->deleteGpo(id));
    const auto missing = m_store->getGpo(id);
    EXPECT_FALSE(missing);
    EXPECT_EQ(missing.error.name, "org.lingmo.Policy.Error.NotFound");
}

TEST_F(PolicyStoreTest, ResolvesPriorityEnforcedAndConflicts)
{
    const std::string gpoA = *m_store->createGpo("A").value;
    const std::string gpoB = *m_store->createGpo("B").value;
    ASSERT_TRUE(m_store->setPolicy(gpoA, "computer", "org.lingmo.policy.desktop.locked", "true"));

    EXPECT_TRUE(m_store->setAssignments("computer", {{gpoA, false}}));
    auto state = m_store->effective("computer");
    ASSERT_TRUE(state) << state.error.message;
    EXPECT_EQ(state.value->policies.at("org.lingmo.policy.desktop.locked").value, "true");
    EXPECT_EQ(state.value->policies.at("org.lingmo.policy.desktop.locked").source, gpoA);

    EXPECT_TRUE(m_store->setAssignments("computer", {{gpoA, false}, {gpoB, false}}));
    state = m_store->effective("computer");
    EXPECT_EQ(state.value->policies.at("org.lingmo.policy.desktop.locked").source, gpoA);

    ASSERT_TRUE(m_store->setPolicy(gpoB, "computer", "org.lingmo.policy.desktop.locked", "false"));
    state = m_store->effective("computer");
    EXPECT_EQ(state.value->policies.at("org.lingmo.policy.desktop.locked").value, "false");
    EXPECT_EQ(state.value->policies.at("org.lingmo.policy.desktop.locked").source, gpoB);

    // An enforced link beats a later non-enforced link.
    EXPECT_TRUE(m_store->setAssignments("computer", {{gpoA, true}, {gpoB, false}}));
    state = m_store->effective("computer");
    EXPECT_EQ(state.value->policies.at("org.lingmo.policy.desktop.locked").value, "true");
    EXPECT_EQ(state.value->policies.at("org.lingmo.policy.desktop.locked").source, gpoA);
    EXPECT_TRUE(state.value->policies.at("org.lingmo.policy.desktop.locked").enforced);

    // Among enforced links the later link wins.
    EXPECT_TRUE(m_store->setAssignments("computer", {{gpoA, true}, {gpoB, true}}));
    state = m_store->effective("computer");
    EXPECT_EQ(state.value->policies.at("org.lingmo.policy.desktop.locked").value, "false");
    EXPECT_EQ(state.value->policies.at("org.lingmo.policy.desktop.locked").source, gpoB);

    // Computer policy wins over conflicting user policy and is reported.
    ASSERT_TRUE(m_store->setPolicy(gpoA, "computer", "org.lingmo.policy.desktop.theme", "liquid"));
    ASSERT_TRUE(m_store->setPolicy(gpoB, "user", "org.lingmo.policy.desktop.theme", "classic"));
    ASSERT_TRUE(m_store->setAssignments("user:all", {{gpoB, false}}));
    state = m_store->effective("user:1000");
    ASSERT_TRUE(state);
    const auto &theme = state.value->policies.at("org.lingmo.policy.desktop.theme");
    EXPECT_EQ(theme.value, "liquid");
    EXPECT_EQ(theme.scope, "computer");
    EXPECT_TRUE(theme.conflict);
    ASSERT_EQ(state.value->conflicts.size(), 1u);
    EXPECT_EQ(state.value->conflicts[0].key, "org.lingmo.policy.desktop.theme");
    EXPECT_EQ(state.value->conflicts[0].winnerSource, gpoA);
    EXPECT_EQ(state.value->conflicts[0].loserSource, gpoB);
}

TEST_F(PolicyStoreTest, AppliesUserScopedPoliciesBySpecificity)
{
    const std::string all = *m_store->createGpo("AllUsers").value;
    const std::string specific = *m_store->createGpo("User1000").value;
    ASSERT_TRUE(m_store->setPolicy(all, "user", "org.lingmo.policy.user.shell", "/bin/zsh"));
    ASSERT_TRUE(m_store->setPolicy(specific, "user:1000", "org.lingmo.policy.user.shell", "/bin/fish"));
    ASSERT_TRUE(m_store->setAssignments("user:all", {{all, false}}));
    ASSERT_TRUE(m_store->setAssignments("user:1000", {{specific, false}}));

    auto user1000 = m_store->effective("user:1000");
    ASSERT_TRUE(user1000);
    EXPECT_EQ(user1000.value->policies.at("org.lingmo.policy.user.shell").value, "/bin/fish");
    EXPECT_EQ(user1000.value->policies.at("org.lingmo.policy.user.shell").source, specific);

    auto user1001 = m_store->effective("user:1001");
    ASSERT_TRUE(user1001);
    EXPECT_EQ(user1001.value->policies.at("org.lingmo.policy.user.shell").value, "/bin/zsh");
    EXPECT_EQ(user1001.value->policies.at("org.lingmo.policy.user.shell").source, all);

    ASSERT_TRUE(m_store->setGpoHalfEnabled(all, "user", false));
    user1001 = m_store->effective("user:1001");
    ASSERT_TRUE(user1001);
    EXPECT_FALSE(user1001.value->policies.contains("org.lingmo.policy.user.shell"));
}

TEST_F(PolicyStoreTest, FeaturePoliciesAndDependencyDegradation)
{
    const auto features = m_store->featureList();
    ASSERT_TRUE(features);

    auto state = m_store->effective("computer");
    ASSERT_TRUE(state) << state.error.message;
    EffectiveFeature adapter = state.value->features.at("org.lingmo.feature.bluetooth.adapter");
    EXPECT_EQ(adapter.effective, "enabled");
    EXPECT_FALSE(adapter.locked);
    EXPECT_EQ(adapter.source, "default");
    EXPECT_TRUE(adapter.available);
    EXPECT_EQ(adapter.effective, "enabled");
    EXPECT_EQ(adapter.activation, "live");
    EXPECT_EQ(adapter.enforcers, (std::vector<std::string>{"systemd", "rfkill", "provider"}));

    ASSERT_TRUE(m_store->setFeaturePolicy("org.lingmo.feature.bluetooth.adapter", "computer", "disabled"));
    state = m_store->effective("computer");
    ASSERT_TRUE(state);
    adapter = state.value->features.at("org.lingmo.feature.bluetooth.adapter");
    EXPECT_EQ(adapter.effective, "disabled");
    EXPECT_EQ(adapter.configured, "disabled");
    EXPECT_TRUE(adapter.locked);
    EXPECT_EQ(adapter.source, "gpo-local");
    EXPECT_TRUE(adapter.available);
    const auto &printing = state.value->features.at("org.lingmo.feature.bluetooth.printing");
    EXPECT_FALSE(printing.available);
    EXPECT_EQ(printing.blockedBy, "org.lingmo.feature.bluetooth.adapter");
    EXPECT_EQ(printing.effective, "disabled");
    EXPECT_FALSE(printing.locked);

    // gpo-local is created and linked automatically.
    const auto local = m_store->getGpo("gpo-local");
    ASSERT_TRUE(local) << local.error.message;
    EXPECT_EQ(local.value->name, "Local Policy");
    EXPECT_EQ(local.value->computerPolicies.at("org.lingmo.feature.bluetooth.adapter"), "disabled");
    const auto assignments = m_store->getAssignments("computer");
    ASSERT_TRUE(assignments);
    ASSERT_FALSE(assignments.value->empty());
    EXPECT_EQ(assignments.value->back().gpoId, "gpo-local");

    // User-scoped features reject a computer target, and affect all users
    // when configured for the shared user half.
    const auto wrongScope =
            m_store->setFeaturePolicy("org.lingmo.feature.telemetry.reporting", "computer", "disabled");
    EXPECT_FALSE(wrongScope);
    EXPECT_EQ(wrongScope.error.name, "org.lingmo.Policy.Error.InvalidValue");
    const auto unknown =
            m_store->setFeaturePolicy("org.lingmo.feature.unknown", "computer", "disabled");
    EXPECT_EQ(unknown.error.name, "org.lingmo.Policy.Error.NotFound");
    EXPECT_FALSE(m_store->setFeaturePolicy("org.lingmo.feature.telemetry.reporting", "user", "maybe"));

    ASSERT_TRUE(m_store->setFeaturePolicy("org.lingmo.feature.telemetry.reporting", "user:all", "disabled"));
    state = m_store->effective("user:1000");
    ASSERT_TRUE(state);
    const auto &reporting = state.value->features.at("org.lingmo.feature.telemetry.reporting");
    EXPECT_EQ(reporting.effective, "disabled");
    EXPECT_TRUE(reporting.locked);
    EXPECT_EQ(reporting.source, "gpo-local");
    EXPECT_EQ(reporting.activation, "relogin");

    // An enforced GPO overrides the local feature policy.
    const std::string enforced = *m_store->createGpo("Enforced").value;
    ASSERT_TRUE(m_store->setPolicy(enforced, "computer", "org.lingmo.feature.bluetooth.adapter", "enabled"));
    ASSERT_TRUE(m_store->setAssignments("computer", {{"gpo-local", false}, {enforced, true}}));
    state = m_store->effective("computer");
    ASSERT_TRUE(state);
    EXPECT_EQ(state.value->features.at("org.lingmo.feature.bluetooth.adapter").effective, "enabled");
    EXPECT_EQ(state.value->features.at("org.lingmo.feature.bluetooth.adapter").source, enforced);
    EXPECT_TRUE(state.value->features.at("org.lingmo.feature.bluetooth.adapter").locked);
    EXPECT_TRUE(state.value->features.at("org.lingmo.feature.bluetooth.printing").available);

    // Unsetting a feature policy restores the manifest default.
    ASSERT_TRUE(m_store->setFeaturePolicy("org.lingmo.feature.bluetooth.adapter", "computer", "unconfigured"));
    state = m_store->effective("computer");
    ASSERT_TRUE(state);
    EXPECT_EQ(state.value->features.at("org.lingmo.feature.bluetooth.adapter").source, enforced);
    ASSERT_TRUE(m_store->setAssignments("computer", {{"gpo-local", false}}));
    state = m_store->effective("computer");
    ASSERT_TRUE(state);
    const auto &defaulted = state.value->features.at("org.lingmo.feature.bluetooth.adapter");
    EXPECT_EQ(defaulted.effective, "enabled");
    EXPECT_EQ(defaulted.configured, "not-configured");
    EXPECT_FALSE(defaulted.locked);
}

TEST_F(PolicyStoreTest, WritesSnapshotsAndRollsBackTransactions)
{
    const std::string gpo = *m_store->createGpo("Snapshot").value;
    ASSERT_TRUE(m_store->setPolicy(gpo, "computer", "org.lingmo.policy.desktop.locked", "true"));
    ASSERT_TRUE(m_store->setAssignments("computer", {{gpo, false}}));
    ASSERT_TRUE(m_store->setFeaturePolicy("org.lingmo.feature.bluetooth.adapter", "computer", "disabled"));

    const auto snapshot = Lingmo::base::file::read(m_paths.runtimeRoot + "/effective/computer.conf");
    ASSERT_TRUE(snapshot);
    EXPECT_NE(snapshot->find("[policy org.lingmo.policy.desktop.locked]"), std::string::npos);
    EXPECT_NE(snapshot->find("value = true"), std::string::npos);
    EXPECT_NE(snapshot->find("source = " + gpo), std::string::npos);
    EXPECT_NE(snapshot->find("[feature org.lingmo.feature.bluetooth.adapter]"), std::string::npos);
    EXPECT_NE(snapshot->find("effective = disabled"), std::string::npos);
    EXPECT_NE(snapshot->find("locked = true"), std::string::npos);
    EXPECT_NE(snapshot->find("source = gpo-local"), std::string::npos);
    EXPECT_TRUE(std::filesystem::exists(m_paths.runtimeRoot + "/effective/user-all.conf"));

    const auto before = m_store->revision();
    ASSERT_TRUE(before);

    // The last transaction changed the feature policy; rolling it back
    // restores the state before that change.
    const auto rolled = m_store->rollback("latest");
    ASSERT_TRUE(rolled) << rolled.error.message;
    auto state = m_store->effective("computer");
    ASSERT_TRUE(state);
    EXPECT_FALSE(state.value->features.at("org.lingmo.feature.bluetooth.adapter").locked);
    EXPECT_EQ(state.value->policies.at("org.lingmo.policy.desktop.locked").value, "true");

    const auto after = m_store->revision();
    ASSERT_TRUE(after);
    EXPECT_GT(*after.value, *before.value);

    // Invalid transaction identifiers are rejected.
    EXPECT_FALSE(m_store->rollback("../escape"));
    EXPECT_FALSE(m_store->rollback("txn-missing"));

    // Transaction snapshots are pruned to the retention limit.
    for (int i = 0; i < 40; ++i) {
        ASSERT_TRUE(m_store->setPolicy(gpo, "computer", "org.lingmo.policy.desktop.locked",
                                       i % 2 == 0 ? "true" : "false"));
    }
    const auto transactions = m_store->listTransactions();
    ASSERT_TRUE(transactions);
    EXPECT_LE(transactions.value->size(), 32u);
    EXPECT_FALSE(transactions.value->empty());
}

TEST_F(PolicyStoreTest, AssignmentsCanonicalOrderAndValidation)
{
    const std::string a = *m_store->createGpo("A").value;
    const std::string b = *m_store->createGpo("B").value;
    const std::string c = *m_store->createGpo("C").value;
    ASSERT_TRUE(m_store->setAssignments("computer",
                                        {{a, false}, {b, true}, {c, false}}));
    auto assignments = m_store->getAssignments("computer");
    ASSERT_TRUE(assignments);
    ASSERT_EQ(assignments.value->size(), 3u);
    EXPECT_EQ(assignments.value->at(0).gpoId, a);
    EXPECT_FALSE(assignments.value->at(0).enforced);
    EXPECT_EQ(assignments.value->at(1).gpoId, c);
    EXPECT_FALSE(assignments.value->at(1).enforced);
    EXPECT_EQ(assignments.value->at(2).gpoId, b);
    EXPECT_TRUE(assignments.value->at(2).enforced);

    EXPECT_FALSE(m_store->setAssignments("computer", {{a, false}, {a, true}}));
    EXPECT_EQ(m_store->setAssignments("computer", {{"gpo-missing", false}}).error.name,
              "org.lingmo.Policy.Error.NotFound");
    EXPECT_EQ(m_store->setAssignments("bogus", {{a, false}}).error.name,
              "org.lingmo.Policy.Error.InvalidArgs");

    // Deleting a GPO removes it from every assignment list.
    EXPECT_TRUE(m_store->deleteGpo(b));
    assignments = m_store->getAssignments("computer");
    ASSERT_TRUE(assignments);
    ASSERT_EQ(assignments.value->size(), 2u);
    EXPECT_EQ(assignments.value->at(0).gpoId, a);
    EXPECT_EQ(assignments.value->at(1).gpoId, c);
}


TEST(PolicyManifestTest, ServicesManifestsAreValidAndSwitchesResolve)
{
    std::string pattern =
            (std::filesystem::temp_directory_path() / "lingmo-policy-manifest-test-XXXXXX").string();
    char *created = ::mkdtemp(pattern.data());
    ASSERT_NE(created, nullptr);
    const std::filesystem::path root = created;
    PolicyPaths paths;
    paths.configRoot = (root / "etc").string();
    paths.runtimeRoot = (root / "run").string();
    paths.transactionRoot = (root / "transactions").string();
    paths.dataRoot = LINGMO_SERVICES_DIR;
    paths.extraDataRoot = "";

    PolicyStore store(paths);
    const auto features = store.featureList();
    ASSERT_TRUE(features) << features.error.message;
    ASSERT_EQ(features.value->size(), 2u);
    std::set<std::string> ids;
    for (const FeatureManifest &manifest : *features.value) {
        ids.insert(manifest.id);
        EXPECT_EQ(manifest.scope, Scope::Computer);
        EXPECT_EQ(manifest.defaultState, "enabled");
        EXPECT_EQ(manifest.activation, Activation::Live);
    }
    EXPECT_TRUE(ids.contains("org.lingmo.feature.crash.dialogs"));
    EXPECT_TRUE(ids.contains("org.lingmo.feature.updates.automatic"));

    ASSERT_TRUE(store.setFeaturePolicy("org.lingmo.feature.updates.automatic", "computer", "disabled"));
    auto state = store.effective("computer");
    ASSERT_TRUE(state) << state.error.message;
    const EffectiveFeature &updates = state.value->features.at("org.lingmo.feature.updates.automatic");
    EXPECT_EQ(updates.effective, "disabled");
    EXPECT_TRUE(updates.locked);
    EXPECT_EQ(updates.source, "gpo-local");
    EXPECT_EQ(state.value->features.at("org.lingmo.feature.crash.dialogs").effective, "enabled");

    std::filesystem::remove_all(root);
}

} // namespace
