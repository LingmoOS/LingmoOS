// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktop/widgets/countdown_config.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <functional>

#include "base/i18n.h"
#include "ui/button.h"
#include "ui/drop_down_popup.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/text_field.h"
#include "ui/theme.h"

static const char* tr(const char* text) { return Lingmo::i18n::dtr("lingmo-filemanager", text); }

namespace fm {

namespace {

const char* kMonthNames[12] = {"January", "February", "March",     "April",   "May",      "June",
                               "July",    "August",   "September", "October", "November", "December"};
const char* kWeekdayHeads[7] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};

int daysInMonth(int year, int month)
{
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month != 2)
        return days[month - 1];
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return leap ? 29 : 28;
}

// Monday-first weekday of the first day of the month (0..6).
int firstWeekday(int year, int month)
{
    std::tm tm = {};
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = 1;
    tm.tm_isdst = -1;
    std::mktime(&tm);
    int w = tm.tm_wday; // 0 = Sunday
    return (w + 6) % 7; // 0 = Monday
}

} // namespace

// ── DateField ────────────────────────────────────────────────────────────────

namespace {
// One day in the dropped calendar: highlights today and the chosen day.
class DayCell final : public ui::View
{
public:
    DayCell()
        : m_label(addChild<ui::Label>())
    {
        m_label->setTextAlignment(ui::Label::TextAlignment::Center);
        m_label->setVerticallyCentered(true);
        m_label->setFontSize(12);
    }

    int day = 0;
    bool today = false;
    bool selected = false;
    std::function<void(int)> onClicked;

    void setDay(int value)
    {
        day = value;
        m_label->setText(value > 0 ? std::to_string(value) : std::string());
        requestPaint();
    }

    void setNumberColor(ui::Color color)
    {
        m_label->setColor(ui::ColorRecipe(color));
    }

    ui::SizeF sizeHint() const override { return {28, 28}; }
    void layout() override { m_label->setGeometry(localRect()); }

    void paint(ui::Painter& painter) override
    {
        if (day == 0)
            return;
        const ui::Theme& t = ui::Theme::current();
        const ui::RectF r = localRect();
        if (selected)
            painter.fillRoundedRect(r, 8, t.highlight, ui::Corners::Continuous);
        else if (today)
            painter.fillRoundedRect(r, 8, t.highlight.withAlpha(0.18), ui::Corners::Continuous);
    }
    bool acceptsPointer() const override { return day != 0; }
    void pointerPress(const ui::PointerEvent&) override {}
    void pointerRelease(const ui::PointerEvent& event) override
    {
        if (day != 0 && localRect().contains(event.position) && onClicked)
            onClicked(day);
    }

private:
    ui::Label* m_label;
};
} // namespace

DateField::DateField()
{
    m_row = addChild<ui::Row>();
    m_row->setSpacing(8);

    m_dateButton = m_row->addChild<ui::Button>();
    m_dateButton->setLayoutHints({.fillWidth = true});
    m_dateButton->onClicked = [this] { openCalendar(); };

    m_timeField = m_row->addChild<ui::TextField>();
    m_timeField->setLayoutHints({.preferredWidth = 80});
    m_timeField->setPlaceholder(tr("HH:MM"));

    m_calendar = std::make_unique<ui::DropDownPopup>();

    m_timeField->onEditingFinished = [this] {
        int h = 0, mi = 0;
        char extra = 0;
        if (std::sscanf(m_timeField->text().c_str(), "%d:%d%c", &h, &mi, &extra) == 2 && h >= 0 && h <= 23
            && mi >= 0 && mi <= 59) {
            m_hour = h;
            m_minute = mi;
            refreshLabel();
        } else {
            refreshLabel(); // reset the field to the stored time
        }
    };

    // Build the calendar once; the popup keeps its content between openings.
    auto content = std::make_unique<ui::Column>();
    content->setMargins({8, 8, 8, 8});
    content->setSpacing(6);

    auto* head = content->addChild<ui::Row>();
    head->setSpacing(8);
    auto* prev = head->addChild<ui::Button>(tr("‹"));
    auto* title = head->addChild<ui::Label>();
    title->setTextAlignment(ui::Label::TextAlignment::Center);
    auto* next = head->addChild<ui::Button>(tr("›"));
    title->setLayoutHints({.fillWidth = true});

    auto* week = content->addChild<ui::Grid>(7);
    week->setColumnSpacing(2);
    for (int i = 0; i < 7; ++i) {
        auto* h = week->addChild<ui::Label>(tr(kWeekdayHeads[i]));
        h->setTextAlignment(ui::Label::TextAlignment::Center);
        h->setFontSize(11);
    }

    auto* grid = content->addChild<ui::Grid>(7);
    grid->setColumnSpacing(2);
    grid->setRowSpacing(2);
    std::vector<DayCell*> cells;
    for (int i = 0; i < 42; ++i) {
        auto* cell = grid->addChild<DayCell>();
        cell->setGeometry({0, 0, 28, 28});
        cells.push_back(cell);
    }

    auto rebuild = [this, title, grid, cells](int year, int month) {
        m_viewYear = year;
        m_viewMonth = month;
        title->setText(std::to_string(year) + " " + tr(kMonthNames[month - 1]));
        const int first = firstWeekday(year, month);
        const int count = daysInMonth(year, month);
        std::time_t now = std::time(nullptr);
        std::tm today = {};
        localtime_r(&now, &today);
        const ui::Theme& t = ui::Theme::current();
        for (int i = 0; i < 42; ++i) {
            const int day = i - first + 1;
            DayCell* cell = cells[size_t(i)];
            cell->setDay((day >= 1 && day <= count) ? day : 0);
            cell->today = (day >= 1 && day <= count && year == today.tm_year + 1900 && month == today.tm_mon + 1
                           && day == today.tm_mday);
            cell->selected = (year == m_year && month == m_month && day == m_day);
            // The number's colour: chosen day, today, or ordinary.
            if (cell->day > 0) {
                if (cell->selected)
                    cell->setNumberColor(t.highlightedText);
                else if (cell->today)
                    cell->setNumberColor(t.highlight);
                else
                    cell->setNumberColor(t.text);
            }
        }
        grid->requestLayout();
    };
    m_showMonth = rebuild;

    prev->onClicked = [this, rebuild] {
        rebuild(m_viewYear, m_viewMonth - 1 < 1 ? (--m_viewYear, 12) : m_viewMonth - 1);
    };
    next->onClicked = [this, rebuild] {
        rebuild(m_viewYear, m_viewMonth + 1 > 12 ? (++m_viewYear, 1) : m_viewMonth + 1);
    };
    for (DayCell* cell : cells) {
        cell->onClicked = [this](int day) {
            m_year = m_viewYear;
            m_month = m_viewMonth;
            m_day = day;
            refreshLabel();
            m_calendar->close();
        };
    }
    m_calendar->setContentView(std::move(content));

    setFromToday();
    refreshLabel();
}

DateField::~DateField() = default;

void DateField::setFromToday()
{
    std::time_t now = std::time(nullptr);
    std::tm t = {};
    localtime_r(&now, &t);
    m_year = t.tm_year + 1900;
    m_month = t.tm_mon + 1;
    m_day = t.tm_mday;
    m_hour = 0;
    m_minute = 0;
    m_viewYear = m_year;
    m_viewMonth = m_month;
}

void DateField::setDate(int year, int month, int day)
{
    if (month < 1 || month > 12 || day < 1 || day > daysInMonth(year, month))
        return;
    m_year = year;
    m_month = month;
    m_day = day;
    refreshLabel();
}

void DateField::setTime(int hour, int minute)
{
    m_hour = std::clamp(hour, 0, 23);
    m_minute = std::clamp(minute, 0, 59);
    refreshLabel();
}

std::string DateField::value() const
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d %02d:%02d", m_year, m_month, m_day, m_hour, m_minute);
    return buffer;
}

bool DateField::setValue(const std::string& text)
{
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    char extra = 0;
    const int n = std::sscanf(text.c_str(), "%d-%d-%d %d:%d%c", &y, &mo, &d, &h, &mi, &extra);
    if (n != 3 && n != 5)
        return false;
    if (mo < 1 || mo > 12 || d < 1 || d > daysInMonth(y, mo))
        return false;
    if (n == 5 && (h < 0 || h > 23 || mi < 0 || mi > 59))
        return false;
    m_year = y;
    m_month = mo;
    m_day = d;
    if (n == 5) {
        m_hour = h;
        m_minute = mi;
    }
    m_viewYear = y;
    m_viewMonth = mo;
    refreshLabel();
    return true;
}

void DateField::refreshLabel()
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d %02d:%02d", m_year, m_month, m_day, m_hour, m_minute);
    m_dateButton->setText(buffer);
    char time[16];
    std::snprintf(time, sizeof(time), "%02d:%02d", m_hour, m_minute);
    m_timeField->setText(time);
    requestLayout();
}

void DateField::openCalendar()
{
    // Refresh the calendar to the currently stored month before it opens.
    if (m_showMonth)
        m_showMonth(m_year, m_month);
    m_calendar->popupFor(m_dateButton);
}

ui::SizeF DateField::sizeHint() const
{
    return m_row ? m_row->sizeHint() : ui::SizeF {};
}

double DateField::heightForWidth(double width) const
{
    return m_row ? m_row->heightForWidth(width) : 0;
}

void DateField::layout()
{
    if (m_row)
        m_row->setGeometry(localRect());
}

// ── AccentPicker ─────────────────────────────────────────────────────────────

class AccentPicker::Swatch : public ui::View
{
public:
    ui::Color color;
    bool selected = false;
    std::function<void()> onClicked;

    ui::SizeF sizeHint() const override { return {32, 32}; }
    void paint(ui::Painter& painter) override
    {
        const ui::RectF r = localRect();
        painter.fillRoundedRect(r, 12, color, ui::Corners::Continuous);
        if (selected)
            painter.strokeRoundedRect(r.adjusted(1.5, 1.5, -1.5, -1.5), 12, ui::Theme::current().highlight, 2,
                                      ui::Corners::Continuous);
    }
    bool acceptsPointer() const override { return true; }
    void pointerPress(const ui::PointerEvent&) override {}
    void pointerRelease(const ui::PointerEvent& event) override
    {
        if (localRect().contains(event.position) && onClicked)
            onClicked();
    }
};

AccentPicker::AccentPicker()
{
    m_row = addChild<ui::Row>();
    m_row->setSpacing(10);
    // A small, tasteful palette plus "none" for the theme default.
    static const ui::Color palette[] = {
            ui::Color {166, 94, 46, 255},  // warm amber (the default)
            ui::Color {220, 80, 80, 255},  // red
            ui::Color {80, 160, 220, 255}, // blue
            ui::Color {90, 180, 120, 255}, // green
            ui::Color {190, 140, 220, 255} // violet
    };
    for (const ui::Color c : palette) {
        auto* sw = m_row->addChild<Swatch>();
        sw->color = c;
        sw->setGeometry({0, 0, 32, 32});
        sw->onClicked = [this, sw] {
            if (m_selected && m_selected->argb() == sw->color.argb()) {
                m_selected.reset(); // tap again to clear
            } else {
                m_selected = sw->color;
            }
            for (Swatch* s : m_swatches) {
                s->selected = m_selected && m_selected->argb() == s->color.argb();
                s->requestPaint();
            }
        };
        m_swatches.push_back(sw);
    }
}

AccentPicker::~AccentPicker() = default;

void AccentPicker::setAccent(const std::optional<ui::Color>& color)
{
    m_selected = color;
    for (Swatch* s : m_swatches) {
        s->selected = m_selected && m_selected->argb() == s->color.argb();
        s->requestPaint();
    }
}

std::string AccentPicker::accentHex() const
{
    if (!m_selected)
        return {};
    const uint32_t v = m_selected->argb() & 0xFFFFFF;
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "%06X", v);
    return buffer;
}

ui::SizeF AccentPicker::sizeHint() const
{
    return m_row ? m_row->sizeHint() : ui::SizeF {};
}

double AccentPicker::heightForWidth(double width) const
{
    return m_row ? m_row->heightForWidth(width) : 0;
}

void AccentPicker::layout()
{
    if (m_row)
        m_row->setGeometry(localRect());
}

} // namespace fm
