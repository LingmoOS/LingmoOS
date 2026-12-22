// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo-policy/feature_gate.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>
#include <utility>

#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>

namespace Lingmo::Policy {

namespace {

namespace fs = std::filesystem;

std::string trim(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' ||
                             text.front() == '\n'))
        text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' ||
                             text.back() == '\n'))
        text.remove_suffix(1);
    return std::string(text);
}

bool parseBool(std::string_view text, bool &out)
{
    if (text == "true") {
        out = true;
        return true;
    }
    if (text == "false") {
        out = false;
        return true;
    }
    return false;
}

struct SnapshotFeature
{
    bool locked = false;
    std::string effective = "enabled";
    std::string source = "default";
    std::string activation;
    bool available = true;
    std::string blockedBy;
};

struct Registered
{
    FeatureDescriptor descriptor;
    bool probed = true;
};

struct Resolved
{
    FeatureState state = FeatureState::NotConfigured;
    bool locked = false;
    bool available = true;
    std::string source = "default";
    std::string blockedBy;
    FeatureActivation activation = FeatureActivation::Live;
};

struct State
{
    mutable std::mutex mutex;
    std::string snapshotDirectory = "/run/lingmo-policy/effective";
    std::string target;
    std::string configPath;
    std::map<std::string, SnapshotFeature> snapshot;
    std::map<std::string, Registered> registered;
    std::map<std::string, bool> local;
    std::vector<std::pair<uint64_t, std::function<void(const std::string &)>>> callbacks;
    uint64_t nextCallback = 1;
    std::mutex watcherMutex;
    std::thread watcher;
    std::atomic<bool> watcherStop{false};
    bool autoReload = true;
};

std::string resolvedTarget(const std::string &configured)
{
    if (!configured.empty()) {
        if (configured == "user")
            return "user:all";
        return configured;
    }
    if (::geteuid() == 0)
        return "computer";
    return "user:" + std::to_string(::geteuid());
}

std::string snapshotPath(const std::string &directory, const std::string &target)
{
    const fs::path base(directory);
    if (target == "computer")
        return (base / "computer.conf").string();
    if (target == "user:all") {
        const fs::path all = base / "user-all.conf";
        if (fs::exists(all))
            return all.string();
        return (base / "computer.conf").string();
    }
    if (target.rfind("user:", 0) == 0) {
        const fs::path user = base / ("user-" + target.substr(5) + ".conf");
        if (fs::exists(user))
            return user.string();
        const fs::path all = base / "user-all.conf";
        if (fs::exists(all))
            return all.string();
        return (base / "computer.conf").string();
    }
    return (base / "computer.conf").string();
}

std::map<std::string, SnapshotFeature> loadSnapshotLocked(const State &impl)
{
    std::map<std::string, SnapshotFeature> result;
    std::ifstream input(snapshotPath(impl.snapshotDirectory, resolvedTarget(impl.target)));
    if (!input)
        return result;
    std::string line;
    std::string section;
    std::map<std::string, std::string> properties;
    auto flush = [&] {
        constexpr std::string_view prefix = "feature ";
        if (section.rfind(prefix, 0) != 0)
            return;
        const std::string id = trim(std::string_view(section).substr(prefix.size()));
        if (id.empty())
            return;
        SnapshotFeature feature;
        if (properties.contains("locked"))
            parseBool(properties.at("locked"), feature.locked);
        if (properties.contains("effective"))
            feature.effective = properties.at("effective");
        if (properties.contains("source"))
            feature.source = properties.at("source");
        if (properties.contains("activation"))
            feature.activation = properties.at("activation");
        if (properties.contains("available"))
            parseBool(properties.at("available"), feature.available);
        if (properties.contains("blocked-by"))
            feature.blockedBy = properties.at("blocked-by");
        result[id] = std::move(feature);
    };
    while (std::getline(input, line)) {
        const std::string stripped = trim(line);
        if (stripped.empty() || stripped[0] == '#' || stripped[0] == ';')
            continue;
        if (stripped.front() == '[' && stripped.back() == ']') {
            flush();
            section = trim(std::string_view(stripped).substr(1, stripped.size() - 2));
            properties.clear();
            continue;
        }
        const auto equals = stripped.find('=');
        if (equals == std::string::npos || section.empty())
            continue;
        properties[trim(std::string_view(stripped).substr(0, equals))] =
                trim(std::string_view(stripped).substr(equals + 1));
    }
    flush();
    return result;
}

void loadLocalLocked(State &impl)
{
    impl.local.clear();
    if (impl.configPath.empty())
        return;
    std::ifstream input(impl.configPath);
    if (!input)
        return;
    std::string line;
    bool inFeatures = false;
    while (std::getline(input, line)) {
        const std::string stripped = trim(line);
        if (stripped.empty() || stripped[0] == '#' || stripped[0] == ';')
            continue;
        if (stripped.front() == '[' && stripped.back() == ']') {
            inFeatures = trim(std::string_view(stripped).substr(1, stripped.size() - 2)) == "features";
            continue;
        }
        if (!inFeatures)
            continue;
        const auto equals = stripped.find('=');
        if (equals == std::string::npos)
            continue;
        const std::string key = trim(std::string_view(stripped).substr(0, equals));
        bool enabled = false;
        if (key.empty() || !parseBool(trim(std::string_view(stripped).substr(equals + 1)), enabled))
            continue;
        impl.local[key] = enabled;
    }
}

void saveLocalLocked(const State &impl)
{
    if (impl.configPath.empty())
        return;
    std::error_code error;
    const fs::path path(impl.configPath);
    fs::create_directories(path.parent_path(), error);
    std::ostringstream output;
    output << "[features]\n";
    for (const auto &[id, enabled] : impl.local)
        output << id << " = " << (enabled ? "true" : "false") << "\n";
    const std::string temporary = impl.configPath + ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file)
            return;
        file << output.str();
        if (!file)
            return;
    }
    fs::rename(temporary, impl.configPath, error);
    if (error)
        fs::remove(temporary, error);
}

Resolved resolveLocked(const State &impl, const std::string &id)
{
    Resolved resolved;
    const auto registered = impl.registered.find(id);
    const auto snapshot = impl.snapshot.find(id);
    if (snapshot != impl.snapshot.end()) {
        resolved.available = snapshot->second.available;
        resolved.blockedBy = snapshot->second.blockedBy;
        resolved.source = snapshot->second.source;
        if (!snapshot->second.activation.empty()) {
            if (snapshot->second.activation == "relogin")
                resolved.activation = FeatureActivation::Relogin;
            else if (snapshot->second.activation == "reboot")
                resolved.activation = FeatureActivation::Reboot;
        }
    }
    if (registered != impl.registered.end()) {
        if (snapshot == impl.snapshot.end()) {
            resolved.activation = registered->second.descriptor.activation;
            resolved.available = registered->second.probed;
            if (!resolved.available)
                resolved.blockedBy = "probe";
        } else {
            resolved.available = resolved.available && registered->second.probed;
            if (!resolved.available && resolved.blockedBy.empty())
                resolved.blockedBy = "probe";
        }
    }
    if (snapshot != impl.snapshot.end()) {
        const SnapshotFeature &entry = snapshot->second;
        if (entry.locked) {
            resolved.locked = true;
            resolved.state = entry.effective == "enabled" ? FeatureState::Enabled : FeatureState::Disabled;
        } else {
            resolved.state = entry.effective == "enabled" ? FeatureState::Enabled : FeatureState::Disabled;
            if (const auto local = impl.local.find(id); local != impl.local.end()) {
                resolved.state = local->second ? FeatureState::Enabled : FeatureState::Disabled;
                resolved.source = "local";
            }
        }
    } else {
        if (const auto local = impl.local.find(id); local != impl.local.end()) {
            resolved.state = local->second ? FeatureState::Enabled : FeatureState::Disabled;
            resolved.source = "local";
        } else if (registered != impl.registered.end()) {
            resolved.state = registered->second.descriptor.defaultState;
        }
    }
    return resolved;
}

std::set<std::string> knownIdsLocked(const State &impl)
{
    std::set<std::string> ids;
    for (const auto &[id, entry] : impl.snapshot)
        ids.insert(id);
    for (const auto &[id, entry] : impl.registered)
        ids.insert(id);
    return ids;
}

} // namespace

struct FeatureGate::Impl
{
    State data;
};

Subscription::~Subscription()
{
    cancel();
}

Subscription::Subscription(Subscription &&other) noexcept
    : m_gate(other.m_gate)
    , m_id(other.m_id)
{
    other.m_gate = nullptr;
    other.m_id = 0;
}

Subscription &Subscription::operator=(Subscription &&other) noexcept
{
    if (this != &other) {
        cancel();
        m_gate = other.m_gate;
        m_id = other.m_id;
        other.m_gate = nullptr;
        other.m_id = 0;
    }
    return *this;
}

void Subscription::cancel()
{
    if (m_gate) {
        m_gate->unsubscribe(m_id);
        m_gate = nullptr;
        m_id = 0;
    }
}

FeatureGate::FeatureGate(bool autoReload)
    : m_impl(std::make_unique<Impl>())
{
    m_impl->data.autoReload = autoReload;
    const char *xdg = std::getenv("XDG_CONFIG_HOME");
    const char *home = std::getenv("HOME");
    std::string base;
    if (xdg && *xdg)
        base = xdg;
    else if (home && *home)
        base = std::string(home) + "/.config";
    if (!base.empty())
        m_impl->data.configPath = base + "/lingmo/policy/features.conf";
    std::lock_guard lock(m_impl->data.mutex);
    loadLocalLocked(m_impl->data);
    m_impl->data.snapshot = loadSnapshotLocked(m_impl->data);
    if (autoReload)
        startWatcher();
}

FeatureGate::~FeatureGate()
{
    stopWatcher();
}

void FeatureGate::setAutoReload(bool enabled)
{
    {
        std::lock_guard lock(m_impl->data.watcherMutex);
        m_impl->data.autoReload = enabled;
    }
    if (enabled)
        startWatcher();
    else
        stopWatcher();
}

void FeatureGate::startWatcher()
{
    std::lock_guard lock(m_impl->data.watcherMutex);
    if (!m_impl->data.autoReload || m_impl->data.watcher.joinable())
        return;
    m_impl->data.watcherStop.store(false);
    m_impl->data.watcher = std::thread([this] { watchLoop(); });
}

void FeatureGate::stopWatcher()
{
    std::thread thread;
    {
        std::lock_guard lock(m_impl->data.watcherMutex);
        m_impl->data.watcherStop.store(true);
        thread = std::move(m_impl->data.watcher);
    }
    if (thread.joinable())
        thread.join();
}

void FeatureGate::watchLoop()
{
    int fd = ::inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    int wd = -1;
    std::string watchedDirectory;
    const uint32_t mask = IN_MOVED_TO | IN_CLOSE_WRITE | IN_CREATE | IN_ATTRIB |
                          IN_DELETE_SELF | IN_MOVE_SELF;
    while (!m_impl->data.watcherStop.load()) {
        std::string directory;
        {
            std::lock_guard lock(m_impl->data.mutex);
            directory = m_impl->data.snapshotDirectory;
        }
        if (directory != watchedDirectory || wd < 0) {
            if (wd >= 0 && fd >= 0) {
                ::inotify_rm_watch(fd, wd);
                wd = -1;
            }
            if (fd < 0)
                fd = ::inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
            watchedDirectory = directory;
            if (fd >= 0)
                wd = ::inotify_add_watch(fd, watchedDirectory.c_str(), mask);
            // Resynchronise any change made between the last load and the
            // watch becoming active.
            if (wd >= 0 && !m_impl->data.watcherStop.load())
                reload();
        }
        if (fd < 0) {
            ::poll(nullptr, 0, 200);
            continue;
        }
        struct pollfd descriptor
        {
            fd, POLLIN, 0
        };
        const int ready = ::poll(&descriptor, 1, 200);
        if (m_impl->data.watcherStop.load())
            break;
        if (ready > 0 && (descriptor.revents & POLLIN)) {
            bool relevant = false;
            bool watchLost = false;
            alignas(inotify_event) char buffer[4096];
            while (true) {
                const ssize_t count = ::read(fd, buffer, sizeof(buffer));
                if (count <= 0)
                    break;
                for (ssize_t offset = 0; offset < count;) {
                    const auto *event = reinterpret_cast<const inotify_event *>(buffer + offset);
                    if (event->mask & IN_IGNORED)
                        watchLost = true;
                    if (event->len > 0) {
                        const std::string name(event->name);
                        const bool snapshot = name == "computer.conf" || name == "user-all.conf" ||
                                (name.rfind("user-", 0) == 0 && name.size() > 5 &&
                                 name.compare(name.size() - 5, 5, ".conf") == 0);
                        if (snapshot)
                            relevant = true;
                    } else {
                        relevant = true;
                    }
                    offset += ssize_t(sizeof(inotify_event) + event->len);
                }
            }
            if (watchLost) {
                wd = -1;
                watchedDirectory.clear();
            }
            if (relevant && !m_impl->data.watcherStop.load())
                reload();
        } else if (ready > 0 && (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            if (wd >= 0)
                ::inotify_rm_watch(fd, wd);
            ::close(fd);
            fd = -1;
            wd = -1;
            watchedDirectory.clear();
        }
    }
    if (wd >= 0 && fd >= 0)
        ::inotify_rm_watch(fd, wd);
    if (fd >= 0)
        ::close(fd);
}

FeatureGate &FeatureGate::instance()
{
    static FeatureGate gate;
    return gate;
}

void FeatureGate::setSnapshotDirectory(const std::string &directory)
{
    {
        std::lock_guard lock(m_impl->data.mutex);
        m_impl->data.snapshotDirectory = directory;
    }
    reload();
}

void FeatureGate::setTarget(const std::string &target)
{
    {
        std::lock_guard lock(m_impl->data.mutex);
        m_impl->data.target = target;
    }
    reload();
}

void FeatureGate::setConfigPath(const std::string &path)
{
    std::lock_guard lock(m_impl->data.mutex);
    m_impl->data.configPath = path;
    loadLocalLocked(m_impl->data);
}

void FeatureGate::registerFeature(FeatureDescriptor descriptor)
{
    const std::string id = descriptor.id;
    const bool probed = !descriptor.probe || descriptor.probe();
    std::lock_guard lock(m_impl->data.mutex);
    m_impl->data.registered[id] = Registered{std::move(descriptor), probed};
}

FeatureState FeatureGate::state(const std::string &id) const
{
    std::lock_guard lock(m_impl->data.mutex);
    return resolveLocked(m_impl->data, id).state;
}

bool FeatureGate::isEnabled(const std::string &id) const
{
    std::lock_guard lock(m_impl->data.mutex);
    const Resolved resolved = resolveLocked(m_impl->data, id);
    return resolved.state == FeatureState::Enabled && resolved.available;
}

bool FeatureGate::isLocked(const std::string &id) const
{
    std::lock_guard lock(m_impl->data.mutex);
    return resolveLocked(m_impl->data, id).locked;
}

bool FeatureGate::isAvailable(const std::string &id) const
{
    std::lock_guard lock(m_impl->data.mutex);
    return resolveLocked(m_impl->data, id).available;
}

bool FeatureGate::setLocalEnabled(const std::string &id, bool enabled)
{
    std::vector<std::function<void(const std::string &)>> callbacks;
    {
        std::lock_guard lock(m_impl->data.mutex);
        const bool known = m_impl->data.registered.contains(id) || m_impl->data.snapshot.contains(id);
        if (!known)
            return false;
        const Resolved before = resolveLocked(m_impl->data, id);
        if (before.locked || !before.available)
            return false;
        m_impl->data.local[id] = enabled;
        saveLocalLocked(m_impl->data);
        const Resolved after = resolveLocked(m_impl->data, id);
        if (before.state != after.state) {
            for (const auto &[token, callback] : m_impl->data.callbacks)
                callbacks.push_back(callback);
        }
    }
    for (const auto &callback : callbacks)
        callback(id);
    return true;
}

std::string FeatureGate::source(const std::string &id) const
{
    std::lock_guard lock(m_impl->data.mutex);
    return resolveLocked(m_impl->data, id).source;
}

FeatureActivation FeatureGate::activation(const std::string &id) const
{
    std::lock_guard lock(m_impl->data.mutex);
    return resolveLocked(m_impl->data, id).activation;
}

std::string FeatureGate::blockedBy(const std::string &id) const
{
    std::lock_guard lock(m_impl->data.mutex);
    return resolveLocked(m_impl->data, id).blockedBy;
}

void FeatureGate::reload()
{
    std::vector<std::string> changed;
    std::vector<std::function<void(const std::string &)>> callbacks;
    {
        std::lock_guard lock(m_impl->data.mutex);
        const std::set<std::string> ids = knownIdsLocked(m_impl->data);
        std::map<std::string, Resolved> before;
        for (const std::string &id : ids)
            before[id] = resolveLocked(m_impl->data, id);
        m_impl->data.snapshot = loadSnapshotLocked(m_impl->data);
        const std::set<std::string> afterIds = knownIdsLocked(m_impl->data);
        std::set<std::string> all = ids;
        all.insert(afterIds.begin(), afterIds.end());
        for (const std::string &id : all) {
            const Resolved oldState = before.contains(id) ? before.at(id) : Resolved{};
            const Resolved newState = resolveLocked(m_impl->data, id);
            if (oldState.state != newState.state || oldState.locked != newState.locked ||
                oldState.available != newState.available)
                changed.push_back(id);
        }
        if (!changed.empty()) {
            for (const auto &[token, callback] : m_impl->data.callbacks)
                callbacks.push_back(callback);
        }
    }
    for (const std::string &id : changed) {
        for (const auto &callback : callbacks)
            callback(id);
    }
}

Subscription FeatureGate::onChanged(std::function<void(const std::string &id)> callback)
{
    std::lock_guard lock(m_impl->data.mutex);
    const uint64_t id = m_impl->data.nextCallback++;
    m_impl->data.callbacks.emplace_back(id, std::move(callback));
    return Subscription(this, id);
}

void FeatureGate::unsubscribe(uint64_t id)
{
    std::lock_guard lock(m_impl->data.mutex);
    auto &callbacks = m_impl->data.callbacks;
    callbacks.erase(std::remove_if(callbacks.begin(), callbacks.end(),
                                   [id](const auto &entry) { return entry.first == id; }),
                    callbacks.end());
}

} // namespace Lingmo::Policy
