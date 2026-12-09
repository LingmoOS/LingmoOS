// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/statusbar/shelf_tray.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "shell/shell_data.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/theme.h"

namespace Lingmo::Shell {

namespace {

// The reference shelf measured against its own height: the chips take 77 % of
// the bar, the gaps 10 %, the padding inside a chip 30 %, and the text 30 %.
constexpr double kChipGapRatio = 0.10;
constexpr double kChipPaddingRatio = 0.30;
constexpr double kFontRatio = 0.30;
constexpr double kBadgeRatio = 0.46;
constexpr double kInnerGapRatio = 0.18;
constexpr double kTriangleWidthRatio = 0.30;
constexpr double kTriangleHeightRatio = 0.26;
constexpr double kBatteryWidthRatio = 0.17;
constexpr double kBatteryHeightRatio = 0.29;
constexpr double kEdgeMarginRatio = 0.15;

} // namespace

ShelfTray::ShelfTray(BarContext *bar)
    : BarItem(bar)
{
    setName("shelf-tray");
    setInsets(0, 0);

    m_layoutGlyph = addChild<ui::ThemeIcon>(std::string(), 16);
    m_layoutGlyph->setVisible(false);
    m_layout = addChild<ui::Label>();
    m_countLabel = addChild<ui::Label>();
    m_dateLabel = addChild<ui::Label>();
    m_timeLabel = addChild<ui::Label>();
    for (ui::Label *label : {m_layout, m_countLabel, m_dateLabel, m_timeLabel}) {
        label->setElide(ui::Label::Elide::None);
        label->setWeight(600);
        label->setVisible(false);
    }
    m_timeLabel->setVisible(true);
    m_battery = addChild<BarIcon>();
    m_battery->setDropShadow(false);
    m_battery->setVisible(false);

    updateLook();
}

void ShelfTray::setLayoutIcon(std::string iconName)
{
    if (iconName == m_layoutIcon)
        return;
    m_layoutIcon = std::move(iconName);
    if (!m_layoutIcon.empty())
        m_layoutGlyph->setIconName(m_layoutIcon);
    m_layoutGlyph->setVisible(!m_layoutIcon.empty());
    m_layout->setVisible(m_layoutIcon.empty() && !m_layoutCode.empty());
    requestLayout();
    if (onPreferredWidthChanged)
        onPreferredWidthChanged();
}

void ShelfTray::setLayoutCode(std::string code)
{
    if (code == m_layoutCode)
        return;
    m_layoutCode = std::move(code);
    m_layout->setText(m_layoutCode);
    m_layout->setVisible(m_layoutIcon.empty() && !m_layoutCode.empty());
    requestLayout();
    if (onPreferredWidthChanged)
        onPreferredWidthChanged();
}

void ShelfTray::setDate(std::string text)
{
    if (text == m_dateText)
        return;
    m_dateText = std::move(text);
    m_dateLabel->setText(m_dateText);
    m_dateLabel->setVisible(!m_dateText.empty());
    requestLayout();
    if (onPreferredWidthChanged)
        onPreferredWidthChanged();
}

void ShelfTray::setTime(std::string text)
{
    if (text == m_timeText)
        return;
    m_timeText = std::move(text);
    m_timeLabel->setText(m_timeText);
    requestLayout();
    if (onPreferredWidthChanged)
        onPreferredWidthChanged();
}

void ShelfTray::setNotificationCount(int count)
{
    count = std::clamp(count, 0, 999);
    if (count == m_count)
        return;
    m_count = count;
    m_countLabel->setText(count > 99 ? "99+" : std::to_string(count));
    m_countLabel->setVisible(count > 0);
    requestLayout();
    if (onPreferredWidthChanged)
        onPreferredWidthChanged();
}

void ShelfTray::setBattery(std::string file, bool present)
{
    if (file == m_batteryFile && present == m_batteryPresent)
        return;
    m_batteryFile = std::move(file);
    m_batteryPresent = present;
    if (m_batteryPresent && !m_batteryFile.empty())
        m_battery->setSource(m_batteryFile, true);
    m_battery->setVisible(m_batteryPresent && !m_batteryFile.empty());
    requestLayout();
    if (onPreferredWidthChanged)
        onPreferredWidthChanged();
}

void ShelfTray::updateLook()
{
    const bool dark = bar()->lightContents();
    const ui::Color ink = taskbarChipInk(dark);
    for (ui::Label *label : {m_layout, m_dateLabel, m_timeLabel})
        label->setColor(ink);
    // fcitx5's icons are symbolic outlines: tinted, they read on either bar.
    m_layoutGlyph->setColor(ink);
    m_countLabel->setColor(dark ? ui::Theme::current().text : ui::Color::rgb(0xFFFFFF));
    m_battery->setColor(ink);
    applyFonts();
    requestPaint();
}

double ShelfTray::unit() const
{
    return bar() ? bar()->taskbarHeight() : BarContext::kTaskbarHeight;
}

double ShelfTray::chipHeight() const
{
    return taskbarChipHeight(unit());
}

double ShelfTray::chipGap() const
{
    return std::round(unit() * kChipGapRatio);
}

double ShelfTray::chipPadding() const
{
    return std::round(unit() * kChipPaddingRatio);
}

double ShelfTray::fontSize() const
{
    return std::round(unit() * kFontRatio);
}

double ShelfTray::badgeSize() const
{
    return std::round(chipHeight() * kBadgeRatio);
}

double ShelfTray::innerGap() const
{
    return std::round(unit() * kInnerGapRatio);
}

double ShelfTray::triangleWidth() const
{
    return std::round(unit() * kTriangleWidthRatio);
}

double ShelfTray::triangleHeight() const
{
    return std::round(unit() * kTriangleHeightRatio);
}

double ShelfTray::batteryWidth() const
{
    return std::round(unit() * kBatteryWidthRatio);
}

double ShelfTray::batteryHeight() const
{
    return std::round(unit() * kBatteryHeightRatio);
}

double ShelfTray::countWidth() const
{
    return m_count > 0 ? std::round(chipHeight() * 1.12) : 0;
}

double ShelfTray::dateWidth() const
{
    return chipPadding() * 2 + m_dateLabel->sizeHint().width;
}

double ShelfTray::timeWidth() const
{
    double width = chipPadding() + m_timeLabel->sizeHint().width + innerGap() + triangleWidth();
    if (m_batteryPresent && !m_batteryFile.empty())
        width += innerGap() + batteryWidth();
    return width + chipPadding();
}

double ShelfTray::edgeMargin() const
{
    return std::round(unit() * kEdgeMarginRatio);
}

double ShelfTray::contentWidth() const
{
    double width = chipHeight() + chipGap();
    if (m_count > 0)
        width += countWidth() + chipGap();
    return width + dateWidth() + chipGap() + timeWidth();
}

double ShelfTray::preferredWidth() const
{
    return contentWidth() + edgeMargin();
}

void ShelfTray::applyFonts()
{
    const int pixels = int(std::lround(fontSize()));
    if (pixels == m_fontPx)
        return;
    m_fontPx = pixels;
    for (ui::Label *label : {m_layout, m_dateLabel, m_timeLabel})
        label->setFontSize(pixels);
    m_countLabel->setFontSize(std::max(10, int(std::lround(pixels * 0.88))));
}

void ShelfTray::layout()
{
    applyFonts();
    const double height = chipHeight();
    const double gap = chipGap();
    const double top = std::round((geometry().height - height) / 2);
    double x = std::max(0.0, geometry().width - contentWidth());

    m_layoutRect = {x, top, height, height};
    x += height + gap;
    if (m_count > 0) {
        m_countRect = {x, top, countWidth(), height};
        x += countWidth() + gap;
    } else {
        m_countRect = {};
    }
    m_dateRect = {x, top, dateWidth(), height};
    x += dateWidth() + gap;
    m_timeRect = {x, top, timeWidth(), height};

    const double glyph = std::round(height * 0.56);
    m_layoutGlyph->setSize(glyph);
    m_layoutGlyph->setGeometry({m_layoutRect.x + (height - glyph) / 2,
                                m_layoutRect.y + (height - glyph) / 2, glyph, glyph});

    const auto centre = [](ui::Label *label, const ui::RectF &rect) {
        const ui::SizeF size = label->sizeHint();
        label->setGeometry({rect.x + (rect.width - size.width) / 2,
                            rect.y + (rect.height - size.height) / 2, size.width, size.height});
    };
    centre(m_layout, m_layoutRect);
    const double badge = badgeSize();
    m_badgeRect = {m_countRect.x + (m_countRect.width - badge) / 2,
                   m_countRect.y + (height - badge) / 2, badge, badge};
    centre(m_countLabel, m_badgeRect);
    centre(m_dateLabel, m_dateRect);

    // The time chip reads left to right: the time, the drop-down arrow, the
    // battery, with the chip's padding at either end.
    const ui::SizeF time = m_timeLabel->sizeHint();
    double timeX = m_timeRect.x + chipPadding();
    m_timeLabel->setGeometry({timeX, m_timeRect.y + (height - time.height) / 2, time.width, time.height});
    timeX += time.width + innerGap();
    m_triangleRect = {timeX, m_timeRect.y + (height - triangleHeight()) / 2, triangleWidth(), triangleHeight()};
    timeX += triangleWidth();
    const bool battery = m_batteryPresent && !m_batteryFile.empty();
    if (battery) {
        timeX += innerGap();
        m_batteryRect = {timeX, m_timeRect.y + (height - batteryHeight()) / 2, batteryWidth(), batteryHeight()};
        m_battery->setGeometry(m_batteryRect);
    } else {
        m_batteryRect = {};
        m_battery->setGeometry({});
    }
    m_battery->setVisible(battery);
    m_layoutGlyph->setVisible(!m_layoutIcon.empty());
    m_layout->setVisible(m_layoutIcon.empty() && !m_layoutCode.empty());
    m_dateLabel->setVisible(!m_dateText.empty());
    m_countLabel->setVisible(m_count > 0);
}

void ShelfTray::paint(ui::Painter &painter)
{
    // White text on the dark taskbar, dark text on the light one.
    const bool dark = bar()->lightContents();
    const ui::Color chip = taskbarChipFill(dark);
    const ui::Color ink = taskbarChipInk(dark);
    const ui::Color hover = taskbarChipHover(dark);

    const double height = chipHeight();
    const double roundRadius = height / 2;
    const double softRadius = std::round(height * 0.26);
    const auto plate = [&](const ui::RectF &rect, double radius) {
        if (rect.width <= 0)
            return;
        painter.drawRoundedRect(rect, {radius, 0, ui::Corners::Circular}, chip);
        if (m_hoverChip && chipRect(*m_hoverChip) == rect)
            painter.drawRoundedRect(rect, {radius, 0, ui::Corners::Circular}, hover);
    };

    plate(m_layoutRect, roundRadius);
    if (m_count > 0)
        plate(m_countRect, roundRadius);
    plate(m_dateRect, softRadius);
    plate(m_timeRect, softRadius);

    if (m_count > 0 && m_badgeRect.width > 0) {
        painter.drawRoundedRect(m_badgeRect, {m_badgeRect.width / 2, 0, ui::Corners::Circular},
                                dark ? ui::Color::rgb(0xFFFFFF) : ui::Theme::current().text);
    }
    if (m_triangleRect.width > 0) {
        ui::Path arrow;
        arrow.addPolygon({{m_triangleRect.x, m_triangleRect.y},
                          {m_triangleRect.x + m_triangleRect.width, m_triangleRect.y},
                          {m_triangleRect.x + m_triangleRect.width / 2,
                           m_triangleRect.y + m_triangleRect.height}});
        painter.fillPath(arrow, ink);
    }
}

ui::RectF ShelfTray::chipRect(Chip chip) const
{
    switch (chip) {
    case Chip::Layout:
        return m_layoutRect;
    case Chip::Count:
        return m_countRect;
    case Chip::Date:
        return m_dateRect;
    case Chip::Time:
        return m_timeRect;
    }
    return {};
}

std::optional<ShelfTray::Chip> ShelfTray::chipAt(const ui::PointF &position) const
{
    if (m_layoutRect.contains(position))
        return Chip::Layout;
    if (m_count > 0 && m_countRect.contains(position))
        return Chip::Count;
    if (m_dateRect.contains(position))
        return Chip::Date;
    if (m_timeRect.contains(position))
        return Chip::Time;
    return std::nullopt;
}

void ShelfTray::pointerMove(const ui::PointerEvent &event)
{
    const std::optional<Chip> chip = chipAt(event.position);
    if (chip == m_hoverChip)
        return;
    m_hoverChip = chip;
    requestPaint();
}

void ShelfTray::pointerLeave()
{
    if (!m_hoverChip)
        return;
    m_hoverChip.reset();
    requestPaint();
}

void ShelfTray::pointerPress(const ui::PointerEvent &event)
{
    m_pressedChip = chipAt(event.position);
}

void ShelfTray::pointerRelease(const ui::PointerEvent &event)
{
    const std::optional<Chip> chip = chipAt(event.position);
    const bool click = m_pressedChip && chip == m_pressedChip;
    m_pressedChip.reset();
    if (click && onChipClicked)
        onChipClicked(*chip);
}

} // namespace Lingmo::Shell
