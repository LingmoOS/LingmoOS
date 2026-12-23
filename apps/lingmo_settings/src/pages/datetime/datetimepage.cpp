// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <chrono>
#include <cmath>
#include <ctime>
#include <memory>

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/locale.h"
#include "base/timer.h"
#include "lingmo/timedate/time_date.h"
#include "pages/datetime/time.h"
#include "pages/datetime/timezonedialog.h"
#include "pages/datetime/timezonemap.h"
#include "ui/cell_layout.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/hero.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/rowicon.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"

using namespace Lingmo;
using namespace Lingmo::ui;
using Lingmo::i18n::tr;

namespace settings {

namespace {

// An analog clock face showing the real local time. The face, ticks, hands
// and numerals follow the system clock widget (lingmo-filemanager's
// clockwidget.cpp) so the two read as the same clock; the second hand sweeps
// continuously instead of ticking once a second.
class ClockFace : public View
{
public:
    ClockFace()
    {
        for (int i = 0; i < 12; ++i) {
            Label* numeral = addChild<Label>(std::to_string(i + 1));
            numeral->setTextAlignment(Label::TextAlignment::Center);
            numeral->setVerticallyCentered(true);
            m_numerals[i] = numeral;
        }
    }

    // Seconds since local midnight, fractional so the second hand sweeps.
    void setTime(double secondsOfDay)
    {
        if (m_seconds == secondsOfDay)
            return;
        m_seconds = secondsOfDay;
        requestPaint();
    }

    SizeF sizeHint() const override { return {116, 116}; }

protected:
    void layout() override
    {
        const RectF bounds = localRect();
        const double faceSize = std::min(bounds.width, bounds.height) - 16;
        const double radius = faceSize / 2;
        const double cx = bounds.x + bounds.width / 2;
        const double cy = bounds.y + bounds.height / 2;
        const double box = std::max(20.0, faceSize * 0.18);
        const double numeralSize = faceSize * 0.10;
        const Theme& theme = Theme::current();
        for (int i = 0; i < 12; ++i) {
            const double angle = ((i + 1) * 30.0 - 90.0) * M_PI / 180.0;
            const double nx = cx + std::cos(angle) * radius * 0.72;
            const double ny = cy + std::sin(angle) * radius * 0.72;
            Label* numeral = m_numerals[i];
            numeral->setFontSize(numeralSize);
            numeral->setWeight(400);
            numeral->setColor(ColorRecipe(theme.text));
            numeral->setGeometry({nx - box / 2, ny - box / 2, box, box});
        }
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const double faceSize = std::min(bounds.width, bounds.height) - 16;
        const double radius = faceSize / 2;
        const double cx = bounds.x + bounds.width / 2;
        const double cy = bounds.y + bounds.height / 2;
        const RectF face{cx - radius, cy - radius, faceSize, faceSize};
        const bool dark = theme.darkMode;
        const Color faceFill = dark ? Color::rgb(0x000000) : Color::rgb(0xFFFFFF);
        const Color ink = dark ? Color::rgb(0xFFFFFF) : Color::rgb(0x161618);
        const Color second = Color {255, 149, 0, 255}; // the widget's systemOrange

        painter.drawShadow(face, radius, dark ? 10.0 : 7.0,
                           Color {0, 0, 0, uint8_t(dark ? 90 : 30)}, {0, 2});
        painter.fillEllipse(face, faceFill);
        Path rim;
        rim.addEllipse(face);
        painter.strokePath(rim, theme.text.withAlpha(dark ? 0.12 : 0.06), 1.0);

        for (int i = 0; i < 60; ++i) {
            const double angle = i * M_PI / 30.0;
            const bool hour = i % 5 == 0;
            const double inner = radius * (hour ? 0.80 : 0.87);
            painter.drawLine({cx + std::sin(angle) * inner, cy - std::cos(angle) * inner},
                             {cx + std::sin(angle) * radius * 0.96, cy - std::cos(angle) * radius * 0.96},
                             ink.withAlpha(hour ? 0.62 : 0.28), (hour ? 2.0 : 1.0) * painter.scale());
        }

        const double seconds = m_seconds;
        const double secondAngle = std::fmod(seconds, 60.0) * 6.0;
        const double minuteAngle = std::fmod(seconds, 3600.0) / 60.0 * 6.0;
        const double hourAngle = std::fmod(seconds, 43200.0) / 3600.0 * 30.0;
        const auto hand = [&](double degrees, double length, double width, Color color) {
            const double angle = (degrees - 90.0) * M_PI / 180.0;
            painter.drawLine({cx, cy},
                             {cx + std::cos(angle) * radius * length,
                              cy + std::sin(angle) * radius * length},
                             color, width * painter.scale());
        };
        hand(hourAngle, 0.45, 4.5, ink);
        hand(minuteAngle, 0.68, 3.0, ink);
        hand(secondAngle, 0.82, 1.4, second);
        painter.fillEllipse({cx - 4, cy - 4, 8, 8}, second);
        painter.fillEllipse({cx - 1.6, cy - 1.6, 3.2, 3.2}, faceFill);
    }

private:
    double m_seconds = 0;
    Label* m_numerals[12] = {};
};

class DateTimePage : public Page
{
public:
    explicit DateTimePage(SettingsWindow& window)
        : Page(window, tr("Date & Time"))
        , m_time(m_timeDate)
        , m_map(m_timeDate)
    {
        buildHero();

        Section* section = content()->addChild<Section>(tr("Time settings"));
        section->setName("datetime:section");
        Card* card = section->addChild<Card>(Card::Style::List);
        m_autoSync = card->addChild<SwitchRow>(tr("Auto sync"));
        m_autoSync->setLeading<RowIcon>("datetime.svg", accent::blue);
        // Greyed out, with the note below, when no NTP service is installed.
        m_autoSync->setEnabled(m_time.canNtp());
        m_autoSync->onToggled = [this](bool checked) { m_time.setUseNtp(checked); };
        m_twentyFour = card->addChild<SwitchRow>(tr("24-hour time"));
        m_twentyFour->setLeading<RowIcon>("datetime.svg", accent::purple);
        m_twentyFour->onToggled = [this](bool checked) { m_time.setTwentyFour(checked); };
        m_timeZone = card->addChild<NavigationItem>(tr("Time zone"));
        m_timeZone->setLeading<RowIcon>("datetime.svg", accent::green);
        m_timeZone->onClicked = [this] {
            if (m_dialog)
                return;
            m_dialog = std::make_unique<TimeZoneDialog>(settingsWindow(), m_map);
            m_dialog->onClosed = [this] {
                std::shared_ptr<TimeZoneDialog> closing(m_dialog.release());
                base::EventLoop::current()->post([closing] {});
            };
            m_dialog->show();
        };

        Footnote* note = section->addChild<Footnote>(
                tr("Unable to use auto sync. Please ensure your NTP service is installed."));
        note->setVisible(!m_time.canNtp());

        m_subscriptions.push_back(m_time.useNtpChanged.connect([this] { update(); }));
        m_subscriptions.push_back(m_time.twentyFourChanged.connect([this] { update(); }));
        m_subscriptions.push_back(m_map.currentTimeZoneChanged.connect([this] { update(); }));
        // Repaint at roughly 60 fps so the second hand sweeps smoothly.
        m_clockTimer.setInterval(std::chrono::milliseconds(16));
        m_clockTimer.onTimeout = [this] { updateClock(); };
        m_clockTimer.start();
        update();
        updateClock();
    }

private:
    void buildHero()
    {
        m_hero = content()->addChild<HeroCard>();
        m_hero->setName("datetime:hero");

        RowLayout* row = m_hero->addChild<RowLayout>();
        row->setSpacing(metrics::l);
        row->setLayoutHints({.fillWidth = true});

        m_clockFace = row->addChild<ClockFace>();
        m_clockFace->setName("datetime:clock");
        m_clockFace->setLayoutHints({.verticalAlignment = Alignment::Center});

        ColumnLayout* text = row->addChild<ColumnLayout>();
        text->setSpacing(metrics::xs);
        text->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});

        Label* eyebrow = text->addChild<Label>(tr("Local time"));
        eyebrow->setFontSize(metrics::points(9));
        eyebrow->setColor(ColorId::DisabledText);
        eyebrow->setLayoutHints({.fillWidth = true});

        m_timeLabel = text->addChild<Label>();
        m_timeLabel->setName("datetime:time");
        m_timeLabel->setFontSize(metrics::points(20));
        m_timeLabel->setWeight(700);
        m_timeLabel->setLayoutHints({.fillWidth = true});

        m_dateLabel = text->addChild<Label>();
        m_dateLabel->setName("datetime:date");
        m_dateLabel->setFontSize(metrics::points(10));
        m_dateLabel->setColor(ColorId::DisabledText);
        m_dateLabel->setElide(Label::Elide::Right);
        m_dateLabel->setLayoutHints({.fillWidth = true});

        RowLayout* chips = text->addChild<RowLayout>();
        chips->setSpacing(metrics::s);
        chips->setLayoutHints({.fillWidth = true, .margins = {0, metrics::xs, 0, 0}});
        m_zoneChip = chips->addChild<HeroChip>();
        m_zoneChip->setName("datetime:chip-zone");
        m_formatChip = chips->addChild<HeroChip>();
        m_formatChip->setName("datetime:chip-format");
        m_formatChip->setTone(accent::purple);
        m_syncChip = chips->addChild<HeroChip>();
        m_syncChip->setName("datetime:chip-sync");
        m_syncChip->setTone(accent::green);
    }

    void updateClock()
    {
        const auto nowPoint = std::chrono::system_clock::now();
        const std::time_t nowSeconds = std::chrono::system_clock::to_time_t(nowPoint);
        const double fraction = std::chrono::duration<double>(nowPoint.time_since_epoch()).count()
                - static_cast<double>(nowSeconds);
        std::tm local{};
        localtime_r(&nowSeconds, &local);
        m_clockFace->setTime(local.tm_hour * 3600.0 + local.tm_min * 60.0 + local.tm_sec + fraction);
        // The labels only change once a second; skip the formatting in between.
        if (nowSeconds == m_lastSecond)
            return;
        m_lastSecond = nowSeconds;
        const base::DateTime now = base::DateTime::fromSecondsSinceEpoch(nowSeconds);
        const base::Locale& locale = base::Locale::system();
        m_timeLabel->setText(locale.toString(now, m_time.twentyFour() ? "HH:mm" : "h:mm Ap"));
        m_dateLabel->setText(locale.toString(now.date, base::Locale::FormatType::Long));
    }

    void update()
    {
        m_autoSync->setChecked(m_time.useNtp());
        m_twentyFour->setChecked(m_time.twentyFour());
        m_timeZone->setValue(m_map.currentTimeZone());
        m_zoneChip->setText(m_map.currentTimeZone().empty() ? tr("Time zone") : m_map.currentTimeZone());
        m_formatChip->setText(m_time.twentyFour() ? tr("24-hour time") : tr("12-hour time"));
        m_syncChip->setText(m_time.useNtp() ? tr("Auto sync on") : tr("Auto sync off"));
        m_syncChip->setTone(m_time.useNtp() ? accent::green : Theme::current().disabledText.lighter(1.6));
        updateClock();
    }

    timedate::TimeDate m_timeDate;
    TimeSettings m_time;
    TimeZoneMap m_map;
    std::vector<base::Subscription> m_subscriptions;
    HeroCard* m_hero = nullptr;
    ClockFace* m_clockFace = nullptr;
    Label* m_timeLabel = nullptr;
    Label* m_dateLabel = nullptr;
    HeroChip* m_zoneChip = nullptr;
    HeroChip* m_formatChip = nullptr;
    HeroChip* m_syncChip = nullptr;
    base::Timer m_clockTimer;
    std::time_t m_lastSecond = 0;
    SwitchRow* m_autoSync;
    SwitchRow* m_twentyFour;
    NavigationItem* m_timeZone;
    std::unique_ptr<TimeZoneDialog> m_dialog;
};

} // namespace

static const PageRegistration registration("datetime", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<DateTimePage>(window);
});

} // namespace settings
