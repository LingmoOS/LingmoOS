// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "noticeservice.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/json.h"
#include "duetext.h"

namespace Reminders {
namespace {

using namespace Lingmo;
using base::dbus::Variant;
using base::dbus::VariantMap;
using base::json::Value;
using I18n::tr;

// A reminder is looked at once a minute.
constexpr int64_t CheckSeconds = 60;
// Nothing is announced before this hour: the day turns at midnight, and a
// message about today's reminders at three in the morning would wake the
// house. What comes due in the night waits for the morning.
constexpr int QuietUntilHour = 8;
// How long a snoozed reminder sleeps.
constexpr int SnoozeMinutes = 10;
// Announced turns older than this are forgotten.
constexpr int KeepDays = 62;

std::string escaped(const std::string& text)
{
    std::string result;
    for (char c : text) {
        switch (c) {
        case '&':
            result += "&amp;";
            break;
        case '<':
            result += "&lt;";
            break;
        case '>':
            result += "&gt;";
            break;
        default:
            result.push_back(c);
        }
    }
    return result;
}

// The body of a notification: when it was due, which list it belongs to, and
// how it comes back.
std::string bodyOf(const Notice& notice, const std::string& day)
{
    std::string body = notice.late > 0 ? dueSummary(notice.due, day) : dueText(notice.due, day);
    if (!notice.listName.empty())
        body += "  ·  " + notice.listName;
    if (notice.repeat != Repeat::Never)
        body += "  ·  " + repeatText(notice.repeat);
    return escaped(body);
}

} // namespace

NoticeService::NoticeService(Store& store, Lingmo::base::EventLoop& loop,
                             std::function<void(const Notice&)> complete)
    : m_store(store)
    , m_loop(loop)
    , m_complete(std::move(complete))
{
    loadAnnounced();
    m_day = Store::today();

    // Without a session bus there is nothing to show a message in; the rest of
    // the class keeps its state either way.
    m_bus = Lingmo::base::dbus::Connection::session(&loop);
    if (!m_bus)
        return;
    m_notifications = Lingmo::base::dbus::Proxy(m_bus, "org.freedesktop.Notifications",
                                                "/org/freedesktop/Notifications",
                                                "org.freedesktop.Notifications");
    m_actionInvoked = m_notifications.onSignal("ActionInvoked", [this](const Lingmo::base::dbus::Message& message) {
        uint32_t id = 0;
        std::string action;
        if (message.read(id, action))
            actionInvoked(id, action);
    });
    m_closed = m_notifications.onSignal("NotificationClosed",
                                        [this](const Lingmo::base::dbus::Message& message) {
        uint32_t id = 0;
        uint32_t reason = 0;
        if (message.read(id, reason))
            m_shown.erase(id);
    });
}

NoticeService::~NoticeService()
{
    // The calls this service started may still carry its own pointers.
    m_pending.clear();
}

void NoticeService::start()
{
    if (m_started)
        return;
    m_started = true;
    check();
    m_loop.startTimer(std::chrono::seconds(CheckSeconds), true, [this] { check(); });
}

std::vector<Notice> NoticeService::due() const
{
    return dueNotices(m_store, Store::today(), m_announced);
}

void NoticeService::check()
{
    if (m_reload)
        m_reload();

    const std::string day = Store::today();
    if (day != m_day) {
        m_day = day;
        pruneAnnounced();
    }

    // The page may have been sorted or emptied since the last look, so what is
    // due is worked out from the store every time rather than kept. The night
    // is left quiet; the minute after the hour passes, they go out.
    const std::time_t now = std::time(nullptr);
    std::tm clock{};
    localtime_r(&now, &clock);
    if (clock.tm_hour >= QuietUntilHour) {
        for (const Notice& notice : due())
            announce(notice);
    }

    for (auto it = m_snoozed.begin(); it != m_snoozed.end();) {
        if (it->first <= now) {
            const Notice notice = it->second;
            it = m_snoozed.erase(it);
            announce(notice);
        } else {
            ++it;
        }
    }
}

void NoticeService::announce(const Notice& notice)
{
    // Without a session bus there is nothing to show it in, and nothing to
    // remember: the reminder has not been told yet.
    if (notice.key.empty() || !m_bus)
        return;

    std::vector<std::string> actions {"default", ""};
    if (m_complete) {
        actions.push_back("complete");
        actions.push_back(tr("Complete"));
    }
    actions.push_back("snooze");
    // TRANSLATORS: a notification button that puts a reminder off for a while.
    actions.push_back(Lingmo::I18n::trn("Snooze {n} Minute", "Snooze {n} Minutes", SnoozeMinutes));

    const VariantMap hints {
        {"urgency", Variant(uint8_t(1))},
        {"desktop-entry", Variant(std::string("lingmo-reminders"))},
        {"category", Variant(std::string("x-lingmo-reminder"))},
    };

    // The reply brings the id the buttons come back with. A reminder counts as
    // told once the service has taken it: until then a look may well come
    // round again, and the message is not lost with a service that is not
    // running yet.
    std::erase_if(m_pending, [](const auto& pending) { return *pending.second; });
    auto done = std::make_shared<bool>(false);
    Lingmo::base::dbus::PendingCall call = m_notifications.callAsync(
        "Notify",
        [this, notice, done](const Lingmo::base::dbus::Reply& reply) {
            *done = true;
            if (reply.isError())
                return;
            m_announced.insert(notice.key);
            saveAnnounced();
            if (const auto id = reply.value<uint32_t>(0); id && *id != 0)
                m_shown[*id] = notice;
        },
        std::string(tr("Reminders")), uint32_t(0), std::string("lingmo-reminders"),
        escaped(notice.title), bodyOf(notice, m_day.empty() ? Store::today() : m_day), actions, hints,
        int32_t(0));
    m_pending.emplace_back(std::move(call), std::move(done));
}

void NoticeService::actionInvoked(uint32_t id, const std::string& action)
{
    const auto it = m_shown.find(id);
    if (it == m_shown.end())
        return;
    const Notice notice = it->second;
    m_shown.erase(it);

    if (action == "snooze") {
        snooze(notice);
        return;
    }
    if (action == "complete" && m_complete) {
        m_complete(notice);
        return;
    }
    if (m_open)
        m_open(notice);
}

void NoticeService::snooze(const Notice& notice)
{
    m_snoozed.emplace_back(std::time(nullptr) + SnoozeMinutes * 60, notice);
}

std::string NoticeService::announcedPath()
{
    return (std::filesystem::path(Store::path()).parent_path() / "announced.json").string();
}

void NoticeService::loadAnnounced()
{
    std::ifstream in(announcedPath(), std::ios::binary);
    if (!in)
        return;
    std::ostringstream text;
    text << in.rdbuf();
    const std::optional<Value> root = Value::parse(text.str());
    if (!root || !root->isArray())
        return;
    for (const Value& entry : root->toArray()) {
        const std::string key = entry.toString();
        if (!key.empty())
            m_announced.insert(key);
    }
    pruneAnnounced();
}

void NoticeService::saveAnnounced() const
{
    const std::filesystem::path file(announcedPath());
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out)
        return;
    Value root = Value::Array {};
    for (const std::string& key : m_announced)
        root.append(key);
    out << root.serialize(true) << '\n';
}

void NoticeService::pruneAnnounced()
{
    // Every key ends in the day it was announced for; the ones long past can
    // never be shown again.
    const std::string oldest = Store::addDays(Store::today(), -KeepDays);
    if (oldest.empty())
        return;
    const size_t before = m_announced.size();
    std::erase_if(m_announced, [&oldest](const std::string& key) {
        if (key.size() < 11)
            return true;
        return key.compare(key.size() - 10, 10, oldest) < 0;
    });
    if (m_announced.size() != before)
        saveAnnounced();
}

} // namespace Reminders
