// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktop/widgets/clockwidget.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <numbers>

#include "base/locale.h"
#include "desktop/widgets/widgetstyle.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/theme.h"

namespace fm {

namespace {

std::string clockText(const base::Locale& locale, const base::DateTime& now)
{
    return locale.toString(now.time, base::Locale::FormatType::Short);
}

std::string dateText(const base::Locale& locale, const base::DateTime& now)
{
    return locale.toString(now.date, "dddd, d MMMM");
}

} // namespace

ClockWidget::ClockWidget(WidgetLayer& layer, WidgetSize size)
    : DesktopWidget(layer, WidgetKind::Clock, size)
{
    setName("clock-widget");

    m_time = addChild<ui::Label>();
    m_time->setTextAlignment(ui::Label::TextAlignment::Left);
    m_time->setVerticallyCentered(true);
    m_time->setElide(ui::Label::Elide::Right);

    m_date = addChild<ui::Label>();
    m_date->setTextAlignment(ui::Label::TextAlignment::Left);
    m_date->setElide(ui::Label::Elide::Right);

    for (int i = 0; i < 12; ++i) {
        ui::Label* numeral = addChild<ui::Label>();
        numeral->setText(std::to_string(i + 1));
        numeral->setTextAlignment(ui::Label::TextAlignment::Center);
        numeral->setVerticallyCentered(true);
        m_numerals[i] = numeral;
    }

    m_timer.setInterval(std::chrono::seconds(1));
    m_timer.setSingleShot(false);
    m_timer.onTimeout = [this] { refresh(); };
    m_timer.start();
    refresh();
}

ClockWidget::~ClockWidget() = default;

void ClockWidget::refresh()
{
    const std::time_t seconds = std::time(nullptr);
    std::tm clock {};
    localtime_r(&seconds, &clock);

    m_secondAngle = clock.tm_sec * 6.0;
    m_minuteAngle = (clock.tm_min + clock.tm_sec / 60.0) * 6.0;
    m_hourAngle = ((clock.tm_hour % 12) + (clock.tm_min + clock.tm_sec / 60.0) / 60.0) * 30.0;
    if (clock.tm_sec != m_lastSecond) {
        m_lastSecond = clock.tm_sec;
        requestPaint();
    }

    const base::DateTime now = base::DateTime::fromSecondsSinceEpoch(seconds);
    const base::Locale& locale = base::Locale::system();
    const std::string time = clockText(locale, now);
    const std::string date = dateText(locale, now);
    if (time != m_lastTime) {
        m_lastTime = time;
        m_time->setText(time);
        requestLayout();
    }
    if (date != m_lastDate) {
        m_lastDate = date;
        m_date->setText(date);
        requestLayout();
    }
}

void ClockWidget::layoutContent()
{
    const ui::RectF content = contentRect();
    const ui::RectF card = localRect();
    if (content.width <= 0 || content.height <= 0)
        return;

    const bool small = size() == WidgetSize::Small;
    const bool large = size() == WidgetSize::Large;
    m_showDigital = !small && !large;

    double faceSize = content.height;
    if (small)
        faceSize = std::min(content.width, content.height);
    else if (large)
        faceSize = std::min(content.width, content.height * 0.72);

    double faceX = content.x;
    double faceY = content.y;
    if (small) {
        faceX = content.x + (content.width - faceSize) / 2;
        faceY = content.y + (content.height - faceSize) / 2;
    } else if (large) {
        faceX = content.x + (content.width - faceSize) / 2;
        faceY = content.y + 4;
    }
    m_face = {faceX, faceY, faceSize, faceSize};

    const ui::Theme& theme = widgetTheme(this);
    const double radius = faceSize / 2;
    const double cx = faceX + radius;
    const double cy = faceY + radius;
    const double box = std::max(20.0, faceSize * 0.18);
    const double numeralSize = faceSize * 0.10;
    for (int i = 0; i < 12; ++i) {
        const double angle = ((i + 1) * 30.0 - 90.0) * std::numbers::pi / 180.0;
        const double nx = cx + std::cos(angle) * radius * 0.72;
        const double ny = cy + std::sin(angle) * radius * 0.72;
        ui::Label* numeral = m_numerals[i];
        numeral->setFontSize(numeralSize);
        numeral->setWeight(400);
        numeral->setColor(ui::ColorRecipe(theme.text));
        numeral->setGeometry({nx - box / 2, ny - box / 2, box, box});
        numeral->setVisible(true);
    }

    m_time->setVisible(m_showDigital);
    m_date->setVisible(!small);

    if (m_showDigital) {
        const double textX = faceX + faceSize + 24;
        const double width = std::max(0.0, card.width - textX - 16);
        m_time->setTextAlignment(ui::Label::TextAlignment::Left);
        m_date->setTextAlignment(ui::Label::TextAlignment::Left);
        m_time->setFontSize(46);
        m_time->setWeight(400);
        m_time->setColor(ui::ColorRecipe(theme.text));
        m_time->setGeometry({textX, content.y + content.height * 0.26, width, 58});
        m_date->setFontSize(13);
        m_date->setWeight(500);
        m_date->setColor(ui::ColorRecipe(widgetstyle::secondary(theme)));
        m_date->setGeometry({textX, content.y + content.height * 0.26 + 62, width, 20});
    } else if (large) {
        m_date->setTextAlignment(ui::Label::TextAlignment::Center);
        m_date->setFontSize(13);
        m_date->setWeight(500);
        m_date->setColor(ui::ColorRecipe(widgetstyle::secondary(theme)));
        m_date->setGeometry({content.x, card.height - 16 - 20, content.width, 20});
    }
}

void ClockWidget::paintContent(ui::Painter& painter)
{
    const ui::RectF card = localRect();
    if (card.width <= 0 || m_face.width <= 0)
        return;
    const ui::Theme& theme = widgetTheme(this);
    const bool dark = theme.darkMode;
    const bool mono = widgetMonochrome(this);

    // A slightly cooler card behind the white face, as the system clock has.
    const ui::Color cardFill = dark ? ui::Color {28, 28, 30, 255} : ui::Color {236, 236, 242, 255};
    painter.fillRoundedRect(card, kWidgetRadius, cardFill, ui::Corners::Continuous);
    painter.strokeRoundedRect(card, kWidgetRadius, theme.text.withAlpha(0.06), 1,
                              ui::Corners::Continuous);

    const ui::Color faceFill = dark ? ui::Color {0, 0, 0, 255} : ui::Color {255, 255, 255, 255};
    painter.drawShadow(m_face, m_face.width / 2, dark ? 10.0 : 7.0,
                       ui::Color {0, 0, 0, uint8_t(dark ? 90 : 30)}, {0, 2});
    painter.fillEllipse(m_face, faceFill);
    ui::Path rim;
    rim.addEllipse(m_face);
    painter.strokePath(rim, theme.text.withAlpha(dark ? 0.12 : 0.06), 1.0);

    const double radius = m_face.width / 2;
    const double cx = m_face.x + radius;
    const double cy = m_face.y + radius;
    const ui::Color ink = mono ? theme.text
                               : (dark ? ui::Color {255, 255, 255, 255}
                                       : ui::Color {22, 22, 24, 255});
    const ui::Color second = mono ? theme.text.withAlpha(0.8) : widgetstyle::systemOrange();

    for (int i = 0; i < 60; ++i) {
        const double angle = i * std::numbers::pi / 30.0;
        const bool hour = i % 5 == 0;
        const double inner = radius * (hour ? 0.80 : 0.87);
        painter.drawLine({cx + std::sin(angle) * inner, cy - std::cos(angle) * inner},
                         {cx + std::sin(angle) * radius * 0.96, cy - std::cos(angle) * radius * 0.96},
                         ink.withAlpha(hour ? 0.62 : 0.28), (hour ? 2.0 : 1.0) * painter.scale());
    }

    const auto hand = [&painter, cx, cy, radius, ink](double degrees, double length, double width,
                                                      ui::Color color) {
        const double angle = (degrees - 90.0) * std::numbers::pi / 180.0;
        painter.drawLine({cx, cy},
                         {cx + std::cos(angle) * radius * length,
                          cy + std::sin(angle) * radius * length},
                         color, width * painter.scale());
    };
    hand(m_hourAngle, 0.45, 4.5, ink);
    hand(m_minuteAngle, 0.68, 3.0, ink);
    hand(m_secondAngle, 0.82, 1.4, second);
    painter.fillEllipse({cx - 4, cy - 4, 8, 8}, second);
    painter.fillEllipse({cx - 1.6, cy - 1.6, 3.2, 3.2}, faceFill);
}

void ClockWidget::retranslateContent()
{
    m_lastTime.clear();
    m_lastDate.clear();
    refresh();
}

} // namespace fm
