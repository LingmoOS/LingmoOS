// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

#include "reminderstore.h"

namespace Reminders {

// A due date as a word when it is near enough to have one — "Today",
// "Tomorrow", "Yesterday" — and as the day and month, in the session's
// language, otherwise. `day` is the day to read it against, "YYYY-MM-DD".
std::string dueText(const std::string& iso, const std::string& day);

// The same for a reminder: an overdue date reads as how late it is, which is
// what a page should say about a reminder that has been waiting.
std::string dueSummary(const std::string& iso, const std::string& day);

// How a rule is named in a menu: "Never", "Every Day", and so on.
std::string repeatText(Repeat repeat);

} // namespace Reminders
