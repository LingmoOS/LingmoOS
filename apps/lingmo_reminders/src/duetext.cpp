// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "duetext.h"

#include <cstdlib>
#include <regex>

#include "base/i18n.h"
#include "base/locale.h"

namespace Reminders {
namespace {

using namespace Lingmo;
using I18n::format;
using I18n::tr;

bool parseIso(const std::string& iso, base::CalendarDate& out)
{
    if (iso.size() != 10 || iso[4] != '-' || iso[7] != '-')
        return false;
    out.year = std::atoi(iso.substr(0, 4).c_str());
    out.month = std::atoi(iso.substr(5, 2).c_str());
    out.day = std::atoi(iso.substr(8, 2).c_str());
    return out.isValid();
}

std::string trimmed(std::string text)
{
    // The separators a pattern leaves behind, and the characters Chinese,
    // Japanese and Korean write after a year.
    static const std::string kPunctuation = " ,，、./-年년";
    const size_t begin = text.find_first_not_of(kPunctuation);
    if (begin == std::string::npos)
        return {};
    const size_t end = text.find_last_not_of(kPunctuation);
    return text.substr(begin, end - begin + 1);
}

// The locale's long date with the weekday and the year taken out, as the
// calendar does it: a page full of this year's dates need not say the year on
// each of them, and the row already sits under the day it belongs to. The
// characters Chinese, Japanese and Korean write around the year and the day go
// with their numbers.
std::string dayFormat(const std::string& format)
{
    // The weekday is the day letter four times over, the day of the month at
    // most twice; the year is the year letter.
    return trimmed(std::regex_replace(format, std::regex("[,\\s]*(?:y+|d{3,}|E+)[.]?"), ""));
}

} // namespace

std::string dueText(const std::string& iso, const std::string& day)
{
    if (iso.empty())
        return {};
    const int offset = Store::daysBetween(day, iso);
    if (offset == 0)
        return tr("Today");
    if (offset == 1)
        return tr("Tomorrow");
    if (offset == -1)
        return tr("Yesterday");

    base::CalendarDate date;
    if (!parseIso(iso, date))
        return iso;
    const base::Locale& locale = base::Locale::system();
    base::CalendarDate reference;
    if (parseIso(day, reference) && reference.year != date.year) {
        // Another year is another thing to say: the locale's short date keeps
        // it and stays narrow enough for the row.
        return locale.toString(date, base::Locale::FormatType::Short);
    }
    const std::string format = dayFormat(locale.dateFormat(base::Locale::FormatType::Long));
    // A locale whose pattern is nothing but the year and the weekday would
    // leave nothing to show; its short date always has the day in it.
    if (format.empty())
        return locale.toString(date, base::Locale::FormatType::Short);
    return locale.toString(date, format);
}

std::string dueSummary(const std::string& iso, const std::string& day)
{
    if (iso.empty())
        return {};
    const int offset = Store::daysBetween(day, iso);
    if (offset >= 0)
        return dueText(iso, day);
    const int late = -offset;
    // TRANSLATORS: how long a reminder has been waiting, such as "3 days late".
    return format(I18n::trn("{n} day late", "{n} days late", late), {{"n", std::to_string(late)}});
}

std::string repeatText(Repeat repeat)
{
    switch (repeat) {
    case Repeat::Daily:
        return tr("Every Day");
    case Repeat::Weekdays:
        return tr("Every Weekday");
    case Repeat::Weekly:
        return tr("Every Week");
    case Repeat::Monthly:
        return tr("Every Month");
    case Repeat::Yearly:
        return tr("Every Year");
    case Repeat::Never:
        break;
    }
    return tr("Never");
}

} // namespace Reminders
