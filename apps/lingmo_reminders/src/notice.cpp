// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "notice.h"

namespace Reminders {

std::vector<Notice> dueNotices(const Store& store, const std::string& day,
                               const std::set<std::string>& announced, int catchUpDays)
{
    std::vector<Notice> notices;
    if (day.empty())
        return notices;

    for (const List& list : store.lists()) {
        for (size_t section = 0; section < list.sections.size(); ++section) {
            const auto& items = list.sections[section].items;
            for (size_t item = 0; item < items.size(); ++item) {
                const Item& data = items[item];
                if (data.done || data.due.empty() || data.due > day)
                    continue;
                const int late = Store::daysBetween(data.due, day);
                if (late > catchUpDays)
                    continue;

                Notice notice;
                notice.listId = list.id;
                notice.listName = list.name;
                notice.title = data.title;
                notice.due = data.due;
                notice.repeat = data.repeat;
                notice.section = int(section);
                notice.item = int(item);
                notice.late = late;
                // A one-off is announced once, on the day it was due, however
                // late the machine hears of it. One that repeats comes round
                // again, so its message belongs to the day it was announced:
                // leaving it untold today would hide it until it was ticked.
                notice.key = list.id + '/' + std::to_string(section) + '/' + std::to_string(item) + '/'
                    + (data.repeat == Repeat::Never ? data.due : day);
                if (announced.contains(notice.key))
                    continue;
                notices.push_back(std::move(notice));
            }
        }
    }
    return notices;
}

} // namespace Reminders
