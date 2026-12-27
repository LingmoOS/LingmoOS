// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktop/widgets/countdownwidget.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <numbers>
#include <string>

#include "base/i18n.h"
#include "base/paths.h"
#include "base/settings.h"
#include "core/config.h"
#include "desktop/widgets/widgetstyle.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/theme.h"

static const char* tr(const char* text) { return Lingmo::i18n::dtr("lingmo-filemanager", text); }

namespace fm {

namespace {

// A short helper to format an integer with at least two digits, so the
// hours/minutes/seconds columns line up while they tick down.
std::string zeroPad(long value)
{
    char buffer[16];
    if (value < 10)
        std::snprintf(buffer, sizeof(buffer), "0%ld", value);
    else
        std::snprintf(buffer, sizeof(buffer), "%ld", value);
    return buffer;
}

} // namespace

CountdownWidget::CountdownWidget(WidgetLayer& layer, WidgetSize size)
    : DesktopWidget(layer, WidgetKind::Countdown, size)
{
    setName("countdown-widget");

    m_eventLabel = addChild<ui::Label>();
    m_eventLabel->setElide(ui::Label::Elide::Right);

    m_daysVal    = addChild<ui::Label>();
    m_hoursVal   = addChild<ui::Label>();
    m_minsVal    = addChild<ui::Label>();
    m_secsVal    = addChild<ui::Label>();
    for (ui::Label* v : {m_daysVal, m_hoursVal, m_minsVal, m_secsVal}) {
        v->setWeight(700);
        v->setColor(ui::ColorRecipe(widgetTheme(this).text));
    }

    m_daysUnit   = addChild<ui::Label>();
    m_hoursUnit  = addChild<ui::Label>();
    m_minsUnit   = addChild<ui::Label>();
    m_secsUnit   = addChild<ui::Label>();
    for (ui::Label* u : {m_daysUnit, m_hoursUnit, m_minsUnit, m_secsUnit}) {
        u->setColor(ui::ColorRecipe(widgetstyle::tertiary(widgetTheme(this))));
    }

    m_expired = addChild<ui::Label>();
    m_expired->setWeight(500);
    m_expired->setColor(ui::ColorRecipe(widgetTheme(this).highlight));

    loadConfig();

    m_timer.setInterval(std::chrono::seconds(1));
    m_timer.setSingleShot(false);
    m_timer.onTimeout = [this] { refresh(); };
    m_timer.start();

    // Set unit labels immediately so the first frame is not blank.
    // retranslateContent() will keep them in sync on language changes.
    m_daysUnit ->setText(tr("days"));
    m_hoursUnit->setText(tr("hours"));
    m_minsUnit ->setText(tr("min"));
    m_secsUnit ->setText(tr("sec"));

    refresh();
}

CountdownWidget::~CountdownWidget()
{
    m_timer.stop();
}

std::string CountdownWidget::settingsFile()
{
    return fm::settingsFile();
}

std::string CountdownWidget::configPrefix() const
{
    const std::string& id = instanceId();
    return id.empty() ? std::string() : "Countdown/" + id + "/";
}

void CountdownWidget::instanceIdChanged()
{
    loadConfig();
    refresh();
}

void CountdownWidget::loadConfig()
{
    const base::Settings settings(settingsFile());
    const std::string prefix = configPrefix();

    // A card saved before per-instance settings had its name and date in the
    // shared keys; fall back to those when the card has no own entry.
    m_eventName = settings.stringValue(prefix + "Name",
                                       settings.stringValue("Countdown/Name", std::string()));
    if (m_eventName.empty())
        m_eventName = tr("Event");
    m_eventLabel->setText(m_eventName);

    // Accent colour, RRGGBB, optional.
    m_accent.reset();
    const std::string accentStr = settings.stringValue(prefix + "Accent", std::string());
    if (accentStr.size() == 6 && std::all_of(accentStr.begin(), accentStr.end(),
                                             [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); })) {
        const uint32_t value = std::stoul(accentStr, nullptr, 16);
        m_accent = ui::Color::rgb(value);
    }

    // Target date and time. "YYYY-MM-DD HH:MM" or "YYYY-MM-DD"; the legacy
    // shared key holds "YYYY-MM-DD" only.
    const std::string targetStr = settings.stringValue(prefix + "Target",
                                                       settings.stringValue("Countdown/TargetDate", std::string()));
    bool parsed = false;
    if (!targetStr.empty()) {
        std::tm tm = {};
        int y = 0, mo = 0, d = 0, h = 0, mi = 0;
        char extra = 0;
        const int n = std::sscanf(targetStr.c_str(), "%d-%d-%d %d:%d%c", &y, &mo, &d, &h, &mi, &extra);
        if (n == 3 || n == 5) {
            tm.tm_year  = y - 1900;
            tm.tm_mon   = mo - 1;
            tm.tm_mday  = d;
            tm.tm_hour  = (n == 5) ? h : 0;
            tm.tm_min   = (n == 5) ? mi : 0;
            tm.tm_sec   = 0;
            tm.tm_isdst = -1;
            const std::time_t t = std::mktime(&tm);
            if (t != std::time_t(-1)) {
                m_targetTime = t;
                parsed = true;
            }
        }
    }

    if (!parsed) {
        // Default: one year ahead from today.
        const std::time_t now = std::time(nullptr);
        std::tm future = {};
        localtime_r(&now, &future);
        future.tm_year  += 1;
        future.tm_isdst  = -1;
        m_targetTime = std::mktime(&future);
    }
}

void CountdownWidget::refresh()
{
    const std::time_t now  = std::time(nullptr);
    const std::time_t diff = m_targetTime - now;

    if (diff <= 0) {
        m_isExpired = true;
        m_expired->setText(tr("Event reached!"));
    } else {
        m_isExpired = false;
        const long days  =  diff / 86400L;
        const long hours = (diff % 86400L) / 3600L;
        const long mins  = (diff % 3600L)  / 60L;
        const long secs  =  diff % 60L;

        m_daysVal ->setText(std::to_string(days));
        m_hoursVal->setText(zeroPad(hours));
        m_minsVal ->setText(zeroPad(mins));
        m_secsVal ->setText(zeroPad(secs));
    }

    requestLayout();
    requestPaint();
}

void CountdownWidget::layoutContent()
{
    // The accent: the card's chosen colour, else the warm default that has
    // always named the event.
    const ui::Color accent = m_accent.value_or(
            widgetTheme(this).darkMode ? ui::Color {240, 170, 110, 255} : ui::Color {166, 94, 46, 255});
    m_expired->setColor(accent);
    const ui::RectF content = contentRect();
    if (content.width <= 0 || content.height <= 0)
        return;

    // Hide everything first by collapsing to zero; each branch then shows what
    // it needs.
    const ui::RectF zero {0, 0, 0, 0};
    for (ui::Label* w : {m_eventLabel, m_daysVal, m_hoursVal, m_minsVal, m_secsVal,
                         m_daysUnit, m_hoursUnit, m_minsUnit, m_secsUnit, m_expired})
        w->setGeometry(zero);

    if (m_isExpired) {
        m_expired->setFontSize(size() == WidgetSize::Small ? 13 : 15);
        const double h = std::max(20.0, m_expired->sizeHint().height);
        m_expired->setGeometry({content.x, content.y + (content.height - h) / 2.0,
                                content.width, h});
        return;
    }

    if (size() == WidgetSize::Small) {
        // Event label at top.
        m_eventLabel->setFontSize(widgetstyle::kCaption);
        m_eventLabel->setWeight(700);
        m_eventLabel->setColor(widgetMonochrome(this) ? widgetTheme(this).text : accent);
        const double evH = std::max(14.0, m_eventLabel->sizeHint().height);
        m_eventLabel->setGeometry({content.x, content.y, content.width, evH});

        // Days value: large and bold, centred between event label and unit.
        m_daysVal->setFontSize(46);
        m_daysVal->setWeight(700);
        m_daysVal->setColor(ui::ColorRecipe(widgetTheme(this).text));
        const double unitH = 14.0;
        const double valH  = std::max(0.0, content.height - evH - 4 - unitH - 2);
        const double valY  = content.y + evH + 4;
        m_daysVal->setGeometry({content.x, valY, content.width, valH});

        // Unit label immediately below the value.
        m_daysUnit->setFontSize(12);
        m_daysUnit->setColor(ui::ColorRecipe(widgetstyle::tertiary(widgetTheme(this))));
        m_daysUnit->setGeometry({content.x, valY + valH + 2, content.width, unitH});

    } else {
        // Medium and Large share the four-column strip layout.
        const double valSize  = (size() == WidgetSize::Large) ? 50.0 : 36.0;
        const double unitSize = 12.0;
        const double unitH    = 15.0;

        double stripY      = content.y;
        double stripHeight = content.height;

        {
            // Name the event at every size rather than presenting anonymous digits.
            m_eventLabel->setFontSize(12);
            m_eventLabel->setWeight(700);
            m_eventLabel->setColor(widgetMonochrome(this) ? widgetTheme(this).text : accent);
            const double evH = std::max(16.0, m_eventLabel->sizeHint().height);
            m_eventLabel->setGeometry({content.x, content.y, content.width, evH});
            stripY      = content.y + evH + 10;
            stripHeight = content.height - evH - 10;
        }

        const double colW = content.width / 4.0;
        ui::Label* vals[]  = {m_daysVal,  m_hoursVal,  m_minsVal,  m_secsVal};
        ui::Label* units[] = {m_daysUnit, m_hoursUnit, m_minsUnit, m_secsUnit};

        for (int i = 0; i < 4; ++i) {
            const double cx = content.x + colW * i;
            vals[i]->setFontSize(valSize);
            vals[i]->setWeight(700);
            vals[i]->setColor(ui::ColorRecipe(widgetTheme(this).text));
            vals[i]->setVerticallyCentered(true);
            vals[i]->setTextAlignment(ui::Label::TextAlignment::Center);
            units[i]->setTextAlignment(ui::Label::TextAlignment::Center);
            units[i]->setColor(ui::ColorRecipe(widgetstyle::tertiary(widgetTheme(this))));
            // Value label occupies the upper portion of the strip.
            const double valH = std::max(0.0, stripHeight - unitH - 4);
            vals[i]->setGeometry({cx, stripY, colW, valH});
            // Unit label sits below it.
            units[i]->setFontSize(unitSize);
            units[i]->setGeometry({cx, stripY + valH + 4, colW, unitH});
        }
    }
}

void CountdownWidget::paintContent(ui::Painter& painter)
{
    if (widgetMonochrome(this))
        return;
    const ui::RectF card = localRect();
    const bool dark = widgetTheme(this).darkMode;
    painter.fillRoundedRect(card, kWidgetRadius,
                            dark ? ui::Color {42, 38, 32, 255} : ui::Color {246, 241, 231, 255},
                            ui::Corners::Continuous);
    painter.strokeRoundedRect(card, kWidgetRadius,
                              dark ? ui::Color {255, 255, 255, 20} : ui::Color {0, 0, 0, 18}, 1,
                              ui::Corners::Continuous);
}

void CountdownWidget::retranslateContent()
{
    m_daysUnit ->setText(tr("days"));
    m_hoursUnit->setText(tr("hours"));
    m_minsUnit ->setText(tr("min"));
    m_secsUnit ->setText(tr("sec"));
    m_expired  ->setText(tr("Event reached!"));
    loadConfig();
    refresh();
}

} // namespace fm
