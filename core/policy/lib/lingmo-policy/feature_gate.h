// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// Public client API for system components controlled by Lingmo group policy.
// Components register the features they own, check isEnabled() at every entry
// point and subscribe to onChanged() to react to policy updates.
namespace Lingmo::Policy {

enum class FeatureState {
    NotConfigured,
    Enabled,
    Disabled,
};

enum class FeatureScope {
    Computer,
    User,
    Both,
};

enum class FeatureActivation {
    Live,
    Relogin,
    Reboot,
};

struct FeatureDescriptor
{
    // Stable full feature id, e.g. org.lingmo.feature.bluetooth.adapter.
    std::string id;
    std::string component;
    std::string name;
    std::string description;
    FeatureScope scope = FeatureScope::Computer;
    FeatureState defaultState = FeatureState::Enabled;
    FeatureActivation activation = FeatureActivation::Live;
    std::vector<std::string> requirements;
    // Reports whether hardware and runtime dependencies are present.
    std::function<bool()> probe;
};

class FeatureGate;

// RAII handle for a change subscription; cancels on destruction.
class Subscription
{
public:
    Subscription() = default;
    ~Subscription();
    Subscription(const Subscription &) = delete;
    Subscription &operator=(const Subscription &) = delete;
    Subscription(Subscription &&other) noexcept;
    Subscription &operator=(Subscription &&other) noexcept;

    void cancel();

private:
    friend class FeatureGate;
    Subscription(FeatureGate *gate, uint64_t id) : m_gate(gate), m_id(id) {}
    FeatureGate *m_gate = nullptr;
    uint64_t m_id = 0;
};

class FeatureGate
{
public:
    // autoReload watches the snapshot directory and reloads when the
    // effective snapshot is replaced. Tests or single-threaded hosts that
    // call reload() themselves can pass false.
    explicit FeatureGate(bool autoReload = true);
    ~FeatureGate();
    FeatureGate(const FeatureGate &) = delete;
    FeatureGate &operator=(const FeatureGate &) = delete;

    // Process-wide gate reading the effective snapshot for the current
    // user (or the computer snapshot for root).
    static FeatureGate &instance();

    // Tests and embedded hosts can point the gate at another snapshot
    // directory, target ("computer", "user:all" or "user:<uid>") and local
    // preference file.
    void setSnapshotDirectory(const std::string &directory);
    void setTarget(const std::string &target);
    void setConfigPath(const std::string &path);
    // Enables or stops the snapshot directory watcher.
    void setAutoReload(bool enabled);

    void registerFeature(FeatureDescriptor descriptor);

    // Policy/local resolved state. state() ignores availability; isEnabled()
    // is false when the feature is policy-disabled, local-disabled,
    // unavailable or blocked by a disabled dependency.
    FeatureState state(const std::string &id) const;
    bool isEnabled(const std::string &id) const;
    bool isLocked(const std::string &id) const;
    bool isAvailable(const std::string &id) const;
    // Local user choice. Refused while a policy locks the feature or when it
    // is unavailable.
    bool setLocalEnabled(const std::string &id, bool enabled);
    // "gpo-..." when managed by policy, "local" for a local choice, else
    // "default".
    std::string source(const std::string &id) const;
    FeatureActivation activation(const std::string &id) const;
    std::string blockedBy(const std::string &id) const;

    // Re-read the effective snapshot; callbacks run for features whose
    // resolved state, lock or availability changed. With autoReload enabled
    // this runs on the watcher thread, so UI callbacks should marshal to
    // their event loop (for example with EventLoop::handle().post()).
    void reload();

    Subscription onChanged(std::function<void(const std::string &id)> callback);

private:
    friend class Subscription;
    void unsubscribe(uint64_t id);
    void startWatcher();
    void stopWatcher();
    void watchLoop();

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace Lingmo::Policy
