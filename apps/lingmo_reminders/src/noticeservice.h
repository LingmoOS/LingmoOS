// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "notice.h"
#include "reminderstore.h"

namespace Lingmo::base {
class EventLoop;
}

namespace Reminders {

// The reminders whose day has come, told to the session's notification service:
// a message in the corner of the screen, kept until it is acted on, with a
// Complete and a Snooze button.
//
// Reminders go off whether or not the window is open, so the app runs this in
// two places: inside the window while it is the only copy of the app, and in
// the background copy that the session starts at login.
class NoticeService
{
public:
    // `complete` ticks a reminder off from its own notification. Without one
    // the notification offers no Complete button, which is the background
    // copy's case: the window is what writes the reminders.
    NoticeService(Store& store, Lingmo::base::EventLoop& loop,
                  std::function<void(const Notice&)> complete = {});
    ~NoticeService();

    NoticeService(const NoticeService&) = delete;
    NoticeService& operator=(const NoticeService&) = delete;

    // The page writes the store whenever something changes, so a copy that
    // lives on its own reads it again before every look.
    void setReload(std::function<void()> reload) { m_reload = std::move(reload); }
    // A notification clicked, or one opened from its button.
    void setOpen(std::function<void(const Notice&)> open) { m_open = std::move(open); }

    // Announces what is due now, then looks again once a minute.
    void start();
    // Looks once: what start() does on the minute.
    void check();

    // The reminders due today nobody has been told about yet.
    std::vector<Notice> due() const;

    // Where the announced turns are remembered, beside the reminders: a copy of
    // the app that starts again does not tell the same day twice.
    static std::string announcedPath();

private:
    void announce(const Notice& notice);
    void actionInvoked(uint32_t id, const std::string& action);
    void snooze(const Notice& notice);
    void loadAnnounced();
    void saveAnnounced() const;
    // Forgets the turns of more than two months ago, which nothing can sound.
    void pruneAnnounced();

    Store& m_store;
    Lingmo::base::EventLoop& m_loop;
    std::function<void(const Notice&)> m_complete;
    std::function<void(const Notice&)> m_open;
    std::function<void()> m_reload;

    Lingmo::base::dbus::Connection* m_bus = nullptr;
    Lingmo::base::dbus::Proxy m_notifications;
    Lingmo::base::dbus::Match m_actionInvoked;
    Lingmo::base::dbus::Match m_closed;
    // The calls still on their way; dropping one would drop its reply.
    std::vector<std::pair<Lingmo::base::dbus::PendingCall, std::shared_ptr<bool>>> m_pending;
    // The notifications on screen, by the id the service gave them.
    std::map<uint32_t, Notice> m_shown;
    // Reminders sent back to sleep, and when to wake them.
    std::vector<std::pair<std::time_t, Notice>> m_snoozed;

    std::set<std::string> m_announced;
    std::string m_day;
    bool m_started = false;
};

} // namespace Reminders
