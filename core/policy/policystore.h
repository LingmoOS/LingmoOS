// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Lingmo::Policy {

struct Error
{
    std::string name;
    std::string message;
};

template<typename T>
struct Result
{
    std::optional<T> value;
    Error error;

    explicit operator bool() const { return value.has_value(); }
};

struct PolicyPaths
{
    std::string configRoot = "/etc/lingmo/policy";
    std::string runtimeRoot = "/run/lingmo-policy";
    std::string dataRoot = "/vendor/share/lingmo/policy";
    // Distribution or third-party definitions and feature manifests. Empty
    // disables the second search root, which is useful for tests.
    std::string extraDataRoot = "/usr/share/lingmo/policy";
    std::string transactionRoot = "/var/lib/lingmo-policy/transactions";
};

enum class ValueType {
    Bool,
    Enum,
    Int,
    String,
    StringList,
    Path,
};

enum class Scope {
    Computer,
    User,
    Both,
};

struct PolicyDefinition
{
    std::string id;
    std::string category;
    ValueType type = ValueType::String;
    Scope scope = Scope::Both;
    std::vector<std::string> values;
    std::optional<int64_t> minimum;
    std::optional<int64_t> maximum;
    std::optional<std::string> defaultValue;
    std::string description;
};

enum class Activation {
    Live,
    Relogin,
    Reboot,
};

struct FeatureManifest
{
    std::string id;
    std::string component;
    std::string componentName;
    std::string provider;
    std::string service;
    std::string name;
    std::string description;
    Scope scope = Scope::Computer;
    std::string defaultState = "enabled";
    Activation activation = Activation::Live;
    std::vector<std::string> requirements;
    std::string probe;
    std::vector<std::string> enforcers;
};

struct Gpo
{
    std::string id;
    std::string name;
    bool enabled = true;
    bool computerEnabled = true;
    bool userEnabled = true;
    uint64_t version = 1;
    std::map<std::string, std::string> computerPolicies;
    std::map<std::string, std::string> userPolicies;
    std::map<uint32_t, std::map<std::string, std::string>> userPoliciesByUid;
};

struct Assignment
{
    std::string gpoId;
    bool enforced = false;
};

struct EffectiveValue
{
    std::string value;
    std::string source = "default";
    std::string scope;
    bool enforced = false;
    bool locked = true;
    bool conflict = false;
};

struct EffectiveFeature
{
    std::string id;
    std::string component;
    std::string name;
    std::string description;
    std::string configured = "not-configured";
    std::string effective = "enabled";
    bool locked = false;
    std::string source = "default";
    std::string activation = "live";
    bool available = true;
    std::string blockedBy;
    std::vector<std::string> requirements;
    std::vector<std::string> enforcers;
    std::string probe;
};

struct Conflict
{
    std::string key;
    std::string winnerValue;
    std::string winnerSource;
    std::string loserValue;
    std::string loserSource;
};

struct EffectiveState
{
    std::string target;
    uint64_t revision = 0;
    std::map<std::string, EffectiveValue> policies;
    std::map<std::string, EffectiveFeature> features;
    std::vector<Conflict> conflicts;
};

class PolicyStore
{
public:
    explicit PolicyStore(PolicyPaths paths);

    const PolicyPaths &paths() const { return m_paths; }

    // Catalog: definitions plus feature manifests compiled into definitions.
    Result<std::map<std::string, PolicyDefinition>> definitions() const;
    Result<std::vector<FeatureManifest>> featureList() const;

    // GPOs
    Result<std::vector<Gpo>> listGpos() const;
    Result<Gpo> getGpo(const std::string &id) const;
    Result<std::string> createGpo(const std::string &name);
    Result<bool> deleteGpo(const std::string &id);
    Result<bool> setGpoEnabled(const std::string &id, bool enabled);
    Result<bool> setGpoHalfEnabled(const std::string &id, const std::string &half, bool enabled);

    // Policies. target is "computer", "user" (all users), or "user:<uid>".
    Result<bool> setPolicy(const std::string &gpoId, const std::string &target,
                           const std::string &key, const std::string &value);
    Result<bool> unsetPolicy(const std::string &gpoId, const std::string &target,
                             const std::string &key);

    // Assignments. target is "computer", "user:all" (alias "user"), or "user:<uid>".
    Result<std::vector<Assignment>> getAssignments(const std::string &target) const;
    Result<bool> setAssignments(const std::string &target, const std::vector<Assignment> &assignments);

    // Feature policy convenience: uses the built-in gpo-local policy.
    Result<bool> setFeaturePolicy(const std::string &featureId, const std::string &target,
                                  const std::string &state);

    // Effective state for "computer", "user:all", or "user:<uid>".
    Result<EffectiveState> effective(const std::string &target) const;
    Result<uint64_t> refresh();
    Result<uint64_t> revision() const;

    // Transactions
    Result<std::vector<std::string>> listTransactions() const;
    Result<bool> rollback(const std::string &transactionId);

private:
    template<typename T>
    Result<T> transactional(const std::function<Result<T>()> &operation);

    Result<std::string> beginTransaction();
    Result<bool> restoreTransaction(const std::string &transactionId);
    void pruneTransactions();
    Result<bool> writeSnapshot(const EffectiveState &state);

    PolicyPaths m_paths;
};

} // namespace Lingmo::Policy
