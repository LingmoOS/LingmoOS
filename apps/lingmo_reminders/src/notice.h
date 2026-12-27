// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <set>
#include <string>
#include <vector>

#include "reminderstore.h"

namespace Reminders {

// A reminder worth announcing on a day: its date has come and nobody has been
// told about this turn of it yet.
struct Notice {
    std::string listId;
    std::string listName;
    std::string title;
    std::string due;
    Repeat repeat = Repeat::Never;
    int section = 0;
    int item = 0;
    // Whole days since the date, 0 for one that is due today.
    int late = 0;
    // Names the turn being announced, so a restart or a second look at the
    // same day does not repeat the message.
    std::string key;
};

// The announcements `day` calls for, in list order, less the ones whose key is
// already in `announced`. A reminder missed by up to `catchUpDays` is still
// worth telling about, as after a night with the machine off; an older one has
// stopped being news.
std::vector<Notice> dueNotices(const Store& store, const std::string& day,
                               const std::set<std::string>& announced, int catchUpDays = 31);

} // namespace Reminders
