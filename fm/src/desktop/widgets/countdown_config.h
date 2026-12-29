// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ui/geometry.h"
#include "ui/view.h"

namespace Lingmo::ui {
class Button;
class DropDownPopup;
class Label;
class Row;
class TextField;
}

namespace fm {

// A date-and-time field for the countdown card's settings dialog: a read-only
// field showing "YYYY-MM-DD HH:MM" that drops a month calendar down from it,
// plus a time (HH:MM) entry beside it. The calendar keeps its state between
// openings.
class DateField : public ui::View
{
public:
    DateField();
    ~DateField() override;

    // Sets the whole value; the date defaults to today and the time to 00:00.
    void setDate(int year, int month, int day);
    void setTime(int hour, int minute);

    int year() const { return m_year; }
    int month() const { return m_month; } // 1..12
    int day() const { return m_day; }
    int hour() const { return m_hour; }
    int minute() const { return m_minute; }

    // "YYYY-MM-DD HH:MM", as the card stores it.
    std::string value() const;
    // Parses "YYYY-MM-DD" or "YYYY-MM-DD HH:MM"; leaves the field unchanged on
    // a bad value and returns false.
    bool setValue(const std::string& text);

    ui::SizeF sizeHint() const override;
    double heightForWidth(double width) const override;
    void layout() override;

private:
    void refreshLabel();
    void openCalendar();
    void setFromToday();

    int m_year = 2026, m_month = 1, m_day = 1, m_hour = 0, m_minute = 0;
    int m_viewYear = 2026, m_viewMonth = 1; // the month the calendar currently shows

    ui::Row* m_row = nullptr;
    ui::Button* m_dateButton = nullptr;   // "YYYY-MM-DD HH:MM", opens the calendar
    ui::TextField* m_timeField = nullptr; // "HH:MM"
    std::unique_ptr<ui::DropDownPopup> m_calendar;
    std::function<void(int, int)> m_showMonth; // rebuild the calendar for a month
};

// A row of preset accent colour swatches for the countdown card: pick one, or
// none (the theme's highlight). Returns the chosen colour as RRGGBB, or an
// empty optional when the theme default is wanted.
class AccentPicker : public ui::View
{
public:
    AccentPicker();
    ~AccentPicker() override;

    void setAccent(const std::optional<ui::Color>& color);
    std::optional<ui::Color> accent() const { return m_selected; }
    // The chosen colour as RRGGBB, or empty when none is selected.
    std::string accentHex() const;

    ui::SizeF sizeHint() const override;
    double heightForWidth(double width) const override;
    void layout() override;

private:
    class Swatch;

    ui::Row* m_row = nullptr;
    std::vector<Swatch*> m_swatches;
    std::optional<ui::Color> m_selected;
};

} // namespace fm
