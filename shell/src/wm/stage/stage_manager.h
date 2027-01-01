// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
#pragma once

#include <cstdint>
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "base/geometry.h"
#include "base/file_watcher.h"
#include "base/signal.h"
#include "base/settings.h"
#include "base/timer.h"
#include "wm/activation.h"
#include "wm/desks/desks_controller.h"
#include "wm/window_observer.h"

namespace Lingmo::WM {

class WindowManager;

// Session-local identities, never pointers or vector indices. Groups do not
// create or activate Desks. A family belongs to one group on one logical output.
class StageManager final : public WindowObserver, public DesksObserver,
                           public ActivationObserver
{
public:
    using Id = uint64_t;
    struct Group {
        Id id = 0;
        uint32_t desk = 0;
        std::string output;
        std::vector<uint64_t> windows;
        uint64_t lastActive = 0;
        uint64_t lastUsed = 0;
        uint64_t contentRevision = 1;
    };
    struct Snapshot {
        bool enabled = false;
        bool blocked = false;
        uint64_t revision = 0;
        uint32_t desk = 0;
        std::vector<Group> groups;
        std::map<std::string, Id> active;
        // Logical output id (Group::output) to the shell's wl_output name;
        // empty for a compositor without a display manager.
        std::map<std::string, std::string> outputNames;
    };

    explicit StageManager(WindowManager *manager);
    ~StageManager() override;

    bool enabled() const { return m_enabled; }
    bool preferenceEnabled() const
    {
        return m_settings.boolValue("StageManager/Enabled", false);
    }
    bool changingVisibility() const { return m_updating; }
    void setEnabled(bool enabled);
    void setSessionBlocked(bool blocked);
    Snapshot snapshot() const;
    Id groupFor(const Window *window) const;
    // A copy: observers may issue commands or destroy their subscription.
    base::Signal<Snapshot> changed;

    bool switchTo(Id group, bool focus = true);
    // Join one family to an existing group; never restores a minimized window.
    bool moveWindow(uint64_t window, Id group);
    // Makes one family a separate group. Used for drag-out and the shortcut.
    bool separateWindow(uint64_t window);
    bool cycle(bool forward);

    // WM hooks run before public addition/removal notifications and activation.
    void onWindowAdded(Window *window);
    void onWindowRemoving(Window *window);
    void prepareActivation(Window *window);
    void membershipChanged(Window *window);
    void beginOutputChange();
    void outputsChanged();

    void onWindowActivated(Window *gained, Window *lost) override;
    void onWindowBoundsChanged(Window *window, const base::Rect &) override;
    void onWindowDragStateChanged(Window *window, bool dragged) override;
    void onWindowTransientParentChanged(Window *window, Window *) override;
    void onWindowStateTypeChanged(Window *window, WindowStateType) override;
    void onWindowTitleChanged(Window *) override;
    void onWindowContentChanged(Window *window) override;
    void onWindowDeskChanged(Window *) override;
    void onDeskActivationChanged(const Desk *, const Desk *) override;
    void onDeskRemoved(const Desk *) override;

private:
    struct Output {
        std::string id;
        base::Rect bounds;
        // Physical persistent identities survive logical mirror reconstruction.
        std::vector<std::string> physical;
        std::string name;
    };
    struct Home {
        std::string output;
        std::vector<std::string> physical;
        std::map<uint64_t, base::Rect> bounds;
    };
    struct Pending {
        enum class Kind { None, Switch, Activate, Move, Separate, Cycle };
        Kind kind = Kind::None;
        Id group = 0;
        uint64_t window = 0;
        bool flag = true;
    };

    // Every entry point runs under an Operation. Re-entrant callbacks see
    // m_operationDepth > 0 and record their intent instead of mutating state;
    // the outermost Operation flushes that intent once its call stack unwinds.
    class Operation {
    public:
        explicit Operation(StageManager *manager)
            : m_manager(manager)
            , m_nested(manager->m_operationDepth > 0)
        {
            ++m_manager->m_operationDepth;
        }
        ~Operation();
        Operation(const Operation &) = delete;
        Operation &operator=(const Operation &) = delete;
        bool nested() const { return m_nested; }

    private:
        StageManager *m_manager;
        bool m_nested;
    };

    Window *root(Window *window) const;
    bool eligible(const Window *window) const;
    std::vector<Output> outputs() const;
    std::string outputFor(const Window *window) const;
    Group *find(Id id);
    const Group *find(Id id) const;
    Id makeGroup(Window *root, const std::string &output);
    void adopt(Window *window);
    void prune();
    void reconcile(Window *preferred = nullptr, bool focus = false);
    void publish();
    void reloadPreferences();
    bool performSwitch(Id target, bool focus);
    void performActivate(Id target, uint64_t window);
    bool performMove(uint64_t window, Id target);
    bool performSeparate(uint64_t window);
    bool performCycle(bool forward);
    void applyEnabled(bool enabled);
    void doOutputsChanged();
    void apply(const Pending &pending);
    void flush();
    void rehome(Window *window);
    void rehomeWindow(Window *window);
    void refreshMembership();
    void beginTransition(Id target, Window *preferred, bool focus);
    void tickTransition();
    void finishTransition();
    Window *candidate(const Group &group) const;
    std::map<std::string, Id> &active();

    WindowManager *m_manager;
    base::Settings m_settings;
    base::FileWatch m_settingsWatch;
    bool m_enabled = false;
    bool m_blocked = false;
    bool m_updating = false;
    bool m_outputChanging = false;
    bool m_flushing = false;
    bool m_destroying = false;
    bool m_structuralDirty = false;
    bool m_outputsPending = false;
    bool m_publishPending = false;
    int m_operationDepth = 0;
    Pending m_pending;
    std::optional<bool> m_pendingEnabled;
    std::vector<uint64_t> m_rehome;
    uint64_t m_revision = 0;
    Id m_nextId = 1;
    uint64_t m_clock = 0;
    std::vector<Group> m_groups;
    std::map<uint32_t, std::map<std::string, Id>> m_active;
    std::map<Id, Home> m_homes;
    std::vector<Output> m_outputs;

    struct Motion {
        uint64_t window = 0;
        base::Point fromOffset;
        base::Point toOffset;
        double fromScale = 1;
        double toScale = 1;
        float fromOpacity = 1;
        float toOpacity = 1;
        bool outgoing = false;
    };
    base::Timer m_transitionTimer;
    std::chrono::steady_clock::time_point m_transitionStarted;
    std::vector<Motion> m_transition;
    uint64_t m_transitionPreferred = 0;
    bool m_transitionFocus = true;
    bool m_transitionActive = false;
};

} // namespace Lingmo::WM
