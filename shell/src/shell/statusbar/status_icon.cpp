// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/statusbar/status_icon.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "shell/shell_data.h"
#include "shell/statusbar/battery.h"
#include "ui/painter.h"
#include "ui/cell_layout.h"
#include "ui/theme.h"
#include "ui/window.h"

#include <chrono>

namespace Lingmo::Shell {

static double windowScale(const ui::View *view)
{
    const ui::Window *window = view->window();
    return window ? window->scale() : 1;
}

// The dot after the icon: six pixels, with the icon's device-pixel parity so
// both centre on the same line, centred in a slot as tall as the icon
// without rounding to whole points.
class StatusIcon::Indicator final : public ui::View
{
public:
    explicit Indicator(BarContext *bar)
        : m_bar(bar)
    {
    }

    void setColor(ui::Color color)
    {
        m_color = color;
        requestPaint();
    }

    double size() const
    {
        const double ratio = windowScale(this);
        double pixels = std::round(6 * ratio);
        if (std::fmod(std::round(m_bar->iconSize() * ratio) - pixels, 2.0) != 0)
            pixels += 1;
        return pixels / ratio;
    }

protected:
    void paint(ui::Painter &painter) override
    {
        const double side = size();
        const ui::RectF bounds = localRect();
        const ui::RectF dot {(bounds.width - side) / 2, (bounds.height - side) / 2, side, side};
        painter.drawRoundedRect(dot, {side / 2, 0, ui::Corners::Circular}, m_color);
    }

private:
    BarContext *m_bar;
    ui::Color m_color;
};

StatusIcon::StatusIcon(BarContext *bar)
    : BarItem(bar)
{
    setInsets(bar->highlightGap() / 2, bar->highlightGap() / 2);
    m_metricScale = bar->scale();
    m_iconWidth = bar->iconSize();
    m_content = addChild<ui::RowLayout>();
    m_content->setSpacing(bar->smallSpacing());
    m_icon = m_content->addChild<BarIcon>();
    m_indicator = m_content->addChild<Indicator>(bar);
    m_indicator->setVisible(false);
    m_text = m_content->addChild<BarLabel>();
    m_text->setVisible(false);
    updateContent();
    updateLook();
}

void StatusIcon::setIconName(std::string name)
{
    if (name == m_iconName && m_glyph.empty())
        return;
    m_iconName = std::move(name);
    m_glyph.clear();
    updateIcon();
}

void StatusIcon::setGlyph(std::string name)
{
    if (name == m_glyph)
        return;
    m_glyph = std::move(name);
    updateIcon();
}

void StatusIcon::setIconWidth(double width)
{
    m_iconWidth = width;
    updateContent();
}

void StatusIcon::setLabel(std::string label)
{
    if (label == m_label)
        return;
    m_label = std::move(label);
    m_text->setText(m_label);
    updateContent();
}

void StatusIcon::setIndicatorColor(std::optional<ui::Color> color)
{
    if (color && color->a == 0)
        color.reset();
    if (color == m_indicatorColor)
        return;
    m_indicatorColor = color;
    if (color)
        m_indicator->setColor(*color);
    updateContent();
}

void StatusIcon::showBattery(const Battery &battery, bool percentage)
{
    setVisible(battery.isAvailable());
    std::string icon = battery.iconSource();
    if (icon.ends_with(".svg"))
        icon.resize(icon.size() - 4);
    setIconName(icon);
    setLabel(percentage ? std::to_string(battery.chargePercent()) + "%" : std::string());
}

void StatusIcon::showNetwork(const StatusBarIndicators::Network &network)
{
    setVisible(network.wirelessHwEnabled);
    if(!network.wirelessEnabled || network.hotspotActive) {
        setGlyph(!network.wirelessEnabled?"network-wireless-disabled":"network-wireless-hotspot");
        return;
    }
    auto name=network.wirelessName.empty()?std::string("network-wireless-connected-00"):network.wirelessIcon;
    if(name=="network-wireless-connected-33")name="network-wireless-connected-25";
    if(name=="network-wireless-connected-66")name="network-wireless-connected-75";
    setIconName(name);
}

void StatusIcon::updateContent()
{
    m_text->setVisible(!m_label.empty());
    m_indicator->setVisible(m_indicatorColor.has_value());
    setGlyphWidth(!m_label.empty() || m_indicatorColor ? 0 : m_iconWidth);
    const double iconSize = bar()->iconSize();
    ui::LayoutHints icon;
    icon.preferredWidth = m_iconWidth;
    icon.preferredHeight = iconSize;
    m_icon->setLayoutHints(icon);
    ui::LayoutHints dot;
    dot.preferredWidth = m_indicator->size();
    dot.preferredHeight = iconSize;
    m_indicator->setLayoutHints(dot);
    requestLayout();
    if (onPreferredWidthChanged)
        onPreferredWidthChanged();
}

void StatusIcon::updateIcon()
{
    if (!m_glyph.empty()) {
        m_icon->setGlyph(m_glyph);
    } else {
        const char *variant = m_localLight ? "statusbar/dark/" : "statusbar/light/";
        m_icon->setSource(m_iconName.empty() ? std::string() : shellDataFile(variant + m_iconName + ".svg"));
    }
}

void StatusIcon::updateLook()
{
    const auto origin=mapToWindow({0,0});
    const bool light = bar()->lightContentsAt({origin.x,origin.y,geometry().width,geometry().height});
    m_localLight=light;
    const auto ink=light?ui::Color::rgb(0xFFFFFF):ui::Color{0,0,0,217};
    m_icon->setColor(ink);
    m_icon->setDropShadow(light);
    m_text->setTextColor(ink);
    m_text->setDropShadow(light);
    updateIcon();
    barChanged();
}

double StatusIcon::preferredWidth() const
{
    return bar()->itemGap() + m_content->horizontalExtent().preferred + bar()->smallSpacing() * 2;
}

void StatusIcon::layout()
{
    // The taskbar's scale may have changed since the constructor.
    setInsetsForScale(BarContext::kHighlightGap / 2, BarContext::kHighlightGap / 2);
    if (m_metricScale != bar()->scale()) {
        m_metricScale = bar()->scale();
        m_content->setSpacing(bar()->smallSpacing());
    }
    // The dot's size follows the scale.
    ui::LayoutHints dot = m_indicator->layoutHints();
    if (dot.preferredWidth != m_indicator->size()) {
        dot.preferredWidth = m_indicator->size();
        m_indicator->setLayoutHints(dot);
    }
    const ui::SizeF size {m_content->horizontalExtent().preferred, m_content->verticalExtent(-1).preferred};
    m_content->setGeometry(centred(size));
    const auto origin=mapToWindow({0,0});
    if(m_localLight!=bar()->lightContentsAt({origin.x,origin.y,geometry().width,geometry().height}))updateLook();
}

ClockItem::ClockItem(BarContext *bar)
    : BarItem(bar)
{
    setName("clock");
    // The efficient-mode shelf shows date and time as two rounded pills side by
    // side; both sit in the same clock item, which shrinks its outer insets so
    // the pills read as two separate elements.
    setInsets(BarContext::kHighlightGap / 2, BarContext::kHighlightGap / 2);
    m_label = addChild<BarLabel>();
    m_date = addChild<BarLabel>();
    m_date->setVisible(false);
    updateLook();
}

void ClockItem::setText(const std::string &text)
{
    if (text == m_label->text())
        return;
    const double width = m_label->sizeHint().width;
    m_label->setText(text);
    requestLayout();
    if (m_label->sizeHint().width != width && onPreferredWidthChanged)
        onPreferredWidthChanged();
}

void ClockItem::setDate(const std::string &text)
{
    if (m_date->text() == text) return;
    m_date->setText(text); m_date->setVisible(!text.empty());
    requestLayout();
    if (onPreferredWidthChanged) onPreferredWidthChanged();
}

void ClockItem::setRecording(bool recording)
{
    if (recording == m_recording)
        return;
    m_recording = recording;
    if (!recording) {
        if (m_recordingAnimation)
            m_recordingAnimation->stop();
        m_recordingPulse = 0;
        updateLook();
        return;
    }

    m_label->setTextColor(ui::Color::rgb(0xFFFFFF));
    m_label->setDropShadow(false);
    if (ui::Window *surface = window()) {
        m_recordingAnimation = std::make_unique<ui::Animation>(surface);
        // A loop has no end to settle at, so it keeps a duration and a curve;
        // the toolkit's only two durations are indeterminate() and spin().
        m_recordingAnimation->setDuration(std::chrono::milliseconds(1400));
        m_recordingAnimation->setEasing(ui::Animation::Easing::InOutQuad);
        m_recordingAnimation->setLoops(ui::Animation::Infinite);
        m_recordingAnimation->setAlternating(true);
        m_recordingAnimation->onUpdate = [this](double value) {
            m_recordingPulse = value;
            requestPaint();
        };
        m_recordingAnimation->start();
    }
    requestPaint();
}

double ClockItem::preferredWidth() const
{
    const double pillPad = 8;       // horizontal padding inside each pill
    const double pillGap = bar()->smallSpacing(); // gap between date and time pills
    const double itemGap = bar()->itemGap() / 2;
    const double labelPad = bar()->smallSpacing(); // vertical padding
    // Edge margin is only needed on the rightmost tray item; when there are
    // two pills we are not the rightmost tray element, skip it.
    double content = labelPad;
    if (m_date->isVisible())
        content += pillPad + m_date->sizeHint().width + pillPad + pillGap;
    content += pillPad + m_label->sizeHint().width + pillPad + labelPad;
    return itemGap + content;
}

void ClockItem::updateLook()
{
    m_date->setTextColor(bar()->textColor());
    m_date->setDropShadow(bar()->lightContents());
    m_label->setTextColor(m_recording ? ui::Color::rgb(0xFFFFFF) : bar()->textColor());
    m_label->setDropShadow(!m_recording && bar()->lightContents());
    barChanged();
}

void ClockItem::layout()
{
    setInsetsForScale(BarContext::kHighlightGap / 2, BarContext::kHighlightGap / 2);
    const double pillPad = 8;
    const double pillGap = bar()->smallSpacing();
    if (m_date->isVisible()) {
        // Efficient-mode shelf: date and time as two rounded pills side by side.
        const double dateW = pillPad + m_date->sizeHint().width + pillPad;
        const double timeW = pillPad + m_label->sizeHint().width + pillPad;
        const double contentW = dateW + pillGap + timeW;
        const double left = (geometry().width - contentW) / 2;
        const double top = 4;
        m_date->setGeometry({left + pillPad, (geometry().height - m_date->sizeHint().height) / 2,
                              m_date->sizeHint().width, m_date->sizeHint().height});
        m_label->setGeometry({left + dateW + pillGap + pillPad,
                              (geometry().height - m_label->sizeHint().height) / 2,
                              m_label->sizeHint().width, m_label->sizeHint().height});
    } else {
        // Top bar: single centred label.
        m_label->setGeometry(centred(m_label->sizeHint()));
    }
}

void ClockItem::paint(ui::Painter &painter)
{
    // The efficient-mode shelf draws date and time as two separate pill-shaped
    // plates, like the ChromeOS shelf does. Each pill wraps its label with a
    // faint translucent fill so it reads as a distinct element.
    if (m_date->isVisible() && !m_recording) {
        const double pillPad = 8;
        const double pillGap = bar()->smallSpacing();
        const double height = geometry().height - 8;
        const double dateW = pillPad + m_date->sizeHint().width + pillPad;
        const double timeW = pillPad + m_label->sizeHint().width + pillPad;
        const double contentW = dateW + pillGap + timeW;
        const double left = (geometry().width - contentW) / 2;
        const double top = 4;
        // Faint translucent pill fill, matching the tray's hover plate style.
        const double alpha = bar()->lightContents() ? 0.10 : 0.14;
        const ui::Color ink = ui::Theme::current().text;
        const ui::Color plateFill = ink.withAlpha(alpha);
        // Date pill.
        ui::RectF pill {left, top, dateW, height};
        painter.drawRoundedRect(pill, {height / 2, 0, ui::Corners::Circular}, plateFill);
        // Time pill.
        pill.x = left + dateW + pillGap;
        pill.width = timeW;
        painter.drawRoundedRect(pill, {height / 2, 0, ui::Corners::Circular}, plateFill);
    }
    if (m_recording) {
        const ui::RectF text = centred(m_label->sizeHint());
        const ui::RectF capsule {text.x - 8, 4, text.width + 16, geometry().height - 8};
        const ui::Color red = ui::Color::rgb(0xE53935);
        const ui::Color darkRed = ui::Color::rgb(0x8B0000);
        const auto channel = [this](uint8_t from, uint8_t to) {
            return uint8_t(std::lround(from + (to - from) * m_recordingPulse));
        };
        const ui::Color color {channel(red.r, darkRed.r), channel(red.g, darkRed.g),
                               channel(red.b, darkRed.b), 255};
        painter.drawRoundedRect(capsule, {capsule.height / 2, 0, ui::Corners::Circular}, color);
    }
    BarItem::paint(painter);
}

RecordingItem::RecordingItem(BarContext *bar)
    : BarItem(bar)
{
    setName("recording");
    setInsets(bar->highlightGap() / 2, bar->highlightGap() / 2);
    m_icon = addChild<BarIcon>();
    m_icon->setSource(shellDataFile("statusbar/recording-stop.svg"), true);
    m_label = addChild<BarLabel>();
    m_label->setWeight(500);
    updateLook();
    setVisible(false);
}

void RecordingItem::setRecording(bool recording)
{
    if (recording == m_recording)
        return;
    m_recording = recording;
    setVisible(recording);
    if (!recording) {
        if (m_pulse)
            m_pulse->stop();
        m_pulseValue = 0;
        if (onPreferredWidthChanged)
            onPreferredWidthChanged();
        requestPaint();
        return;
    }
    setElapsed(0);
    if (ui::Window *surface = window()) {
        m_pulse = std::make_unique<ui::Animation>(surface);
        // A loop, as above: a curve, not a spring.
        m_pulse->setDuration(std::chrono::milliseconds(1400));
        m_pulse->setEasing(ui::Animation::Easing::InOutQuad);
        m_pulse->setLoops(ui::Animation::Infinite);
        m_pulse->setAlternating(true);
        m_pulse->onUpdate = [this](double value) {
            m_pulseValue = value;
            requestPaint();
        };
        m_pulse->start();
    }
    if (onPreferredWidthChanged)
        onPreferredWidthChanged();
    requestPaint();
}

void RecordingItem::setElapsed(int seconds)
{
    seconds = std::max(0, seconds);
    char text[16];
    if (seconds >= 3600)
        std::snprintf(text, sizeof(text), "%d:%02d:%02d", seconds / 3600, (seconds / 60) % 60, seconds % 60);
    else
        std::snprintf(text, sizeof(text), "%02d:%02d", seconds / 60, seconds % 60);
    if (m_label->text() == text)
        return;
    const double before = m_label->sizeHint().width;
    m_label->setText(text);
    requestLayout();
    if (m_label->sizeHint().width != before && onPreferredWidthChanged)
        onPreferredWidthChanged();
}

double RecordingItem::preferredWidth() const
{
    return bar()->itemGap() / 2 + bar()->iconSize() + bar()->smallSpacing()
            + m_label->sizeHint().width + bar()->edgeMargin();
}

void RecordingItem::updateLook()
{
    // On the red plate the content is always white, as in the clock's capsule.
    const ui::Color white = ui::Color::rgb(0xFFFFFF);
    m_icon->setColor(white);
    m_icon->setDropShadow(false);
    m_label->setTextColor(white);
    m_label->setDropShadow(false);
    barChanged();
}

void RecordingItem::layout()
{
    setInsetsForScale(BarContext::kHighlightGap / 2, BarContext::kHighlightGap / 2);
    const double iconSize = bar()->iconSize();
    const ui::RectF icon {0, 0, iconSize, iconSize};
    const ui::SizeF text = m_label->sizeHint();
    const double content = icon.width + bar()->smallSpacing() + text.width;
    const double start = std::lround((geometry().width - content) / 2);
    m_icon->setGeometry({start, (geometry().height - icon.height) / 2, icon.width, icon.height});
    m_label->setGeometry({start + icon.width + bar()->smallSpacing(),
                          (geometry().height - text.height) / 2, text.width, text.height});
}

void RecordingItem::paint(ui::Painter &painter)
{
    if (m_recording) {
        const ui::RectF capsule {2, 4, geometry().width - 4, geometry().height - 8};
        const ui::Color red = ui::Color::rgb(0xE53935);
        const ui::Color darkRed = ui::Color::rgb(0x8B0000);
        const auto channel = [this](uint8_t from, uint8_t to) {
            return uint8_t(std::lround(from + (to - from) * m_pulseValue));
        };
        const ui::Color color {channel(red.r, darkRed.r), channel(red.g, darkRed.g),
                               channel(red.b, darkRed.b), 255};
        painter.drawRoundedRect(capsule, {capsule.height / 2, 0, ui::Corners::Circular}, color);
    }
    BarItem::paint(painter);
}

StopItem::StopItem(BarContext *bar)
    : BarItem(bar)
{
    setInsets(bar->highlightGap() / 2, bar->highlightGap() / 2);
    setGlyphWidth(bar->iconSize());
    m_icon = addChild<BarIcon>();
    m_icon->setSource(shellDataFile("statusbar/recording-stop.svg"), true);
    updateLook();
}

void StopItem::updateLook()
{
    m_icon->setColor(bar()->textColor());
    m_icon->setDropShadow(bar()->lightContents());
    barChanged();
}

void StopItem::layout()
{
    setInsetsForScale(BarContext::kHighlightGap / 2, BarContext::kHighlightGap / 2);
    const double size = bar()->iconSize();
    setGlyphWidth(size);
    m_icon->setGeometry(centred({size, size}));
}

} // namespace Lingmo::Shell
