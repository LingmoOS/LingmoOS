// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/color_provider.h"
#include "ui/segmented_control.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "base/event_loop.h"
#include "ui/animation.h"
#include "ui/application.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/motion.h"
#include "ui/painter.h"
#include "ui/theme.h"

namespace Lingmo::ui {

// 32 high inside a padding of 2, the plate 2 inside its button. A tab bar: a
// tab button high, a medium icon and a small spacing, without padding.
static constexpr double kSegmentedHeight = 32;
static constexpr double kTabHeight = 38;
static constexpr double kSegmentedPadding = 2;
static constexpr double kPlateInset = 2;
static constexpr std::chrono::milliseconds kPressDelay{50};

class SegmentedControl::Segment : public View
{
public:
    Segment(SegmentedControl* control, std::string text)
        : m_control(control)
        , m_label(addChild<Label>(std::move(text)))
    {
        // The label is plain text, coloured rather than faded.
        m_label->setFadesWhenDisabled(false);
        m_label->setTextAlignment(Label::TextAlignment::Center);
        m_label->setVerticallyCentered(true);
    }

    Label* label() const { return m_label; }
    bool acceptsFocus() const override { return true; }

    // How strongly the tint under the pointer has come in.
    double hoverAmount() const { return m_hover; }

    // The tint arrives on the same spring as every other hover in the
    // toolkit, and leaves the same way.
    void animateHover(double target)
    {
        const bool running = m_hoverAnimation && m_hoverAnimation->isRunning();
        if (running && target == m_hoverTo)
            return;
        if (!running && target == m_hover)
            return;
        m_hoverTo = target;
        if (!m_control->window()) {
            m_hover = target;
            m_control->requestPaint();
            return;
        }
        if (!m_hoverAnimation) {
            m_hoverAnimation = std::make_unique<Animation>(m_control->window());
            m_hoverAnimation->setSpring(Motion::state());
            m_hoverAnimation->onUpdate = [this](double value) {
                m_hover = m_hoverFrom + (m_hoverTo - m_hoverFrom) * value;
                m_control->requestPaint();
            };
        }
        m_hoverFrom = m_hover;
        m_hoverAnimation->stop();
        m_hoverAnimation->start();
    }

protected:
    void layout() override { m_label->setGeometry(localRect()); }

    bool keyPress(const KeyEvent& event) override
    {
        if (event.key != key::Space || event.modifiers != NoModifier)
            return false;
        m_control->setPressed(index());
        return true;
    }

    bool keyRelease(const KeyEvent& event) override
    {
        if (event.key != key::Space || m_control->m_pressed != index())
            return false;
        m_control->setPressed(-1);
        m_control->pick(index());
        return true;
    }

    void focusOut() override
    {
        if (m_control->m_pressed == index())
            m_control->setPressed(-1);
    }

private:
    int index() const
    {
        const auto& segments = m_control->m_segments;
        return int(std::find(segments.begin(), segments.end(), this) - segments.begin());
    }

    SegmentedControl* m_control;
    Label* m_label;
    std::unique_ptr<Animation> m_hoverAnimation;
    double m_hover = 0;
    double m_hoverFrom = 0;
    double m_hoverTo = 0;
};

SegmentedControl::SegmentedControl(std::vector<std::string> items, Style style)
    : m_style(style)
    , m_contentHeight(style == Style::Segmented ? kSegmentedHeight : kTabHeight)
{
    setItems(std::move(items));
}

SegmentedControl::~SegmentedControl()
{
    if (m_pressTimer)
        Application::instance()->loop().stopTimer(m_pressTimer);
}

void SegmentedControl::setItems(std::vector<std::string> items)
{
    for (Segment* segment : m_segments)
        takeChild(segment);
    m_segments.clear();
    for (std::string& item : items) {
        Segment* segment = addChild<Segment>(this, std::move(item));
        segment->label()->setFontSize(m_fontSize);
        m_segments.push_back(segment);
    }
    m_current = std::clamp(m_current, 0, std::max(0, int(m_segments.size()) - 1));
    m_pressed = -1;
    // The buttons are new, so the plate has nowhere to travel from.
    if (m_plateAnimation)
        m_plateAnimation->stop();
    m_plateAt = m_current;
    updateColors();
    requestLayout();
}

void SegmentedControl::setCurrentIndex(int index)
{
    if (index < 0 || index >= int(m_segments.size()) || index == m_current)
        return;
    m_current = index;
    animatePlate(double(index));
    updateHover();
    requestPaint();
}

void SegmentedControl::setContentHeight(double height)
{
    if (height == m_contentHeight)
        return;
    m_contentHeight = height;
    requestLayout();
}

void SegmentedControl::setFontSize(double size)
{
    if (size == m_fontSize)
        return;
    m_fontSize = size;
    for (Segment* segment : m_segments)
        segment->label()->setFontSize(size);
    requestLayout();
}

void SegmentedControl::setTrackColor(std::optional<ColorRecipe> color)
{
    m_trackColor = std::move(color);
    requestPaint();
}

double SegmentedControl::padding() const
{
    return m_style == Style::Segmented ? kSegmentedPadding : 0;
}

double SegmentedControl::implicitItemWidth(size_t index) const
{
    return index < m_segments.size() ? m_segments[index]->label()->sizeHint().width : 0;
}

SizeF SegmentedControl::sizeHint() const
{
    // The buttons share the width given equally, so the widest label sets the
    // width every one of them needs; adding the labels up instead would leave
    // the longest one truncated as soon as their widths differ. The label fills
    // its button, so each share carries the text plus its breathing room —
    // without that the labels of two neighbours sit against each other.
    double widest = 0;
    for (size_t i = 0; i < m_segments.size(); ++i)
        widest = std::max(widest, implicitItemWidth(i));
    const double item = widest + 2 * Theme::current().smallSpacing;
    return {item * double(m_segments.size()) + 2 * padding(), m_contentHeight + 2 * padding()};
}

// Buttons without a width of their own get equal shares.
RectF SegmentedControl::itemRect(size_t index) const
{
    return itemRectAt(double(index));
}

RectF SegmentedControl::itemRectAt(double index) const
{
    const RectF inner = localRect().adjusted(padding(), padding(), -padding(), -padding());
    const double width = m_segments.empty() ? 0 : inner.width / double(m_segments.size());
    return {inner.x + width * index, inner.y, width, inner.height};
}

int SegmentedControl::itemAt(PointF point) const
{
    for (size_t i = 0; i < m_segments.size(); ++i) {
        if (itemRect(i).contains(point))
            return int(i);
    }
    return -1;
}

void SegmentedControl::layout()
{
    for (size_t i = 0; i < m_segments.size(); ++i)
        m_segments[i]->setGeometry(itemRect(i));
}

void SegmentedControl::paint(Painter& painter)
{
    const Theme& theme = Theme::current();
    const RectF bounds = localRect();
    const Color plate = color(ColorId::SegmentedControlPlate);
    const double tabRadius = theme.smallRadius + 2;

    if (theme.controlStyle == 1) {
        // Liquid Glass: the tray is a groove and the selected item is a plate
        // inside it, so the two take opposite light — the tray's top inner edge
        // is shaded and its bottom edge lit, the plate's top edge caught by the
        // light and its bottom shaded.
        const Color track = m_trackColor ? m_trackColor->resolve() : color(ColorId::SegmentedControlTrack);
        const bool segmented = m_style == Style::Segmented;
        // How far the plate sits from the tray's edge. A capsule inside a
        // capsule reads at two pixels; a plate inside a rounded rect does not —
        // at two the plate's corner nearly touches the tray's, and the tray's
        // own edge runs between them as a second line.
        const double plateInset = segmented ? kPlateInset : kPlateInset + 2;
        const Corners trayCorners = segmented ? Corners::Circular : themeCorners();
        const double trayRadius = segmented ? bounds.height / 2 : tabRadius;
        painter.drawOuterShadow(bounds, trayRadius, 4,
                                Color{0, 0, 0, uint8_t(theme.darkMode ? 42 : 24)}, {0, 1},
                                trayCorners);
        painter.fillRoundedRect(bounds, trayRadius,
                                segmented ? track : color(ColorId::SegmentedTabBackground),
                                trayCorners);
        painter.fillRoundedRect(bounds, trayRadius,
                                LinearGradient::vertical(bounds, Color{0, 0, 0, 14},
                                                         Color{255, 255, 255, 26}),
                                trayCorners);
        // No rim round the tray. Two lines used to run round it, a dark one and
        // a lit one, and on a bar this wide they framed the whole control and
        // put a second line beside the plate's edge; the fill and its wash
        // already say this is a groove, as they do for a field.

        // Hover: a subtle glow on the item under the pointer if it is not current.
        for (size_t i = 0; i < m_segments.size(); ++i) {
            const double amount = m_segments[i]->hoverAmount();
            if (amount <= 0.001)
                continue;
            const RectF hi = itemRect(i).adjusted(plateInset, plateInset, -plateInset, -plateInset);
            const Color hoverTint = theme.darkMode ? Color{255, 255, 255, 22} : Color{0, 0, 0, 14};
            const Color tint = hoverTint.withAlpha(hoverTint.a / 255.0 * amount);
            if (m_style == Style::Segmented)
                painter.drawSmoothRectangle(hi, hi.height / 2, tint);
            else
                painter.drawRoundedRect(hi, {tabRadius, plateInset, themeCorners()}, tint);
        }
        if (m_current < 0 || m_current >= int(m_segments.size()))
            return;
        const RectF item = itemRectAt(m_plateAt);
        const RectF highlight = item.adjusted(plateInset, plateInset, -plateInset, -plateInset);
        const double plateRadius = segmented ? highlight.height / 2
                                             : std::max(0.0, tabRadius - plateInset);
        const Corners corners = segmented ? Corners::Circular : themeCorners();
        // The plate is translucent, so its shadow goes outside it: underneath
        // it would show through the fill and read as a grey slab. That shadow
        // is now what separates it from the tray, because the dark contour that
        // used to run round the plate was the whole of its edge in light mode —
        // the tray was the page's colour and the shadow was transparent, so the
        // plate read as a white sticker with a grey outline. The edge is light
        // alone now, lit on top.
        painter.drawOuterShadow(highlight, plateRadius,
                                m_style == Style::Segmented ? 2.5 : 3.0,
                                color(m_style == Style::Segmented ? ColorId::SegmentedControlPlateShadow
                                                                 : ColorId::SegmentedTabPlateShadow),
                                {0, 1}, corners);
        painter.fillRoundedRect(highlight, plateRadius, plate, corners);
        const RectF plateRim = highlight.adjusted(0.5, 0.5, -0.5, -0.5);
        // In dark mode the plate is a grey a few levels above the tray, and a
        // bright rim at that contrast is an outline; the light is a hint there.
        const double plateRimAlpha = theme.darkMode ? 0.14 : 0.70;
        painter.strokeLitRim(plateRim.adjusted(0.5, 0.5, -0.5, -0.5),
                             std::max(0.0, plateRadius - 1),
                             Color{255, 255, 255, uint8_t(plateRimAlpha * 255)},
                             Color{255, 255, 255, uint8_t(plateRimAlpha * 0.45 * 255)},
                             painter.borderWidth(1));
    } else {
        if (m_style == Style::Segmented) {
            painter.drawRoundedRect(bounds, {bounds.height / 2},
                                    m_trackColor ? m_trackColor->resolve() : color(ColorId::SegmentedControlTrack));
        } else {
            painter.drawRoundedRect(bounds, {tabRadius, 0, themeCorners()}, color(ColorId::SegmentedTabBackground));
        }
        // Hover: subtle overlay on the item under the pointer.
        for (size_t i = 0; i < m_segments.size(); ++i) {
            const double amount = m_segments[i]->hoverAmount();
            if (amount <= 0.001)
                continue;
            const RectF hi = itemRect(i).adjusted(kPlateInset, kPlateInset, -kPlateInset, -kPlateInset);
            const Color hoverTint = theme.darkMode ? Color{255, 255, 255, 18} : Color{0, 0, 0, 12};
            const Color tint = hoverTint.withAlpha(hoverTint.a / 255.0 * amount);
            if (m_style == Style::Segmented)
                painter.drawSmoothRectangle(hi, hi.height / 2, tint);
            else
                painter.drawRoundedRect(hi, {tabRadius, kPlateInset, themeCorners()}, tint);
        }
        if (m_current < 0 || m_current >= int(m_segments.size()))
            return;
        const RectF item = itemRectAt(m_plateAt);
        if (m_style == Style::Segmented) {
            const RectF highlight = item.adjusted(kPlateInset, kPlateInset, -kPlateInset, -kPlateInset);
            painter.drawShadow(highlight, highlight.height / 2, 1.2, color(ColorId::SegmentedControlPlateShadow), {0, 1});
            painter.drawSmoothRectangle(highlight, highlight.height / 2, plate);
        } else {
            const Color shadow = color(ColorId::SegmentedTabPlateShadow);
            if (shadow.a > 0)
                painter.drawShadow(item.adjusted(kPlateInset, kPlateInset, -kPlateInset, -kPlateInset), theme.smallRadius,
                                   0.9, shadow);
            painter.drawRoundedRect(item.adjusted(kPlateInset, kPlateInset, -kPlateInset, -kPlateInset),
                                    {tabRadius, kPlateInset, themeCorners()}, plate);
        }
    }
}

void SegmentedControl::enabledChanged()
{
    updateColors();
}

void SegmentedControl::updateColors()
{
    for (size_t i = 0; i < m_segments.size(); ++i) {
        // The disabled text colour, half the text colour while pressed.
        Label* label = m_segments[i]->label();
        if (!isEnabled())
            label->setColor(ColorId::DisabledText);
        else if (int(i) == m_pressed && m_pressShown)
            label->setColor(ColorId::SegmentedControlTextPressed);
        else
            label->setColor(std::nullopt);
    }
}

void SegmentedControl::setPressed(int index)
{
    if (index == m_pressed)
        return;
    m_pressed = index;
    // A quick click shows no pressed label; a held press does.
    m_pressShown = false;
    if (m_pressTimer) {
        Application::instance()->loop().stopTimer(m_pressTimer);
        m_pressTimer = 0;
    }
    if (index >= 0) {
        m_pressTimer = Application::instance()->loop().startTimer(kPressDelay, false, [this] {
            m_pressTimer = 0;
            m_pressShown = true;
            updateColors();
        });
    }
    updateColors();
    updateHover();
}

void SegmentedControl::pick(int index)
{
    if (index < 0 || index >= int(m_segments.size()) || index == m_current)
        return;
    m_current = index;
    // The plate is a position, so it travels: a spring, not a cut.
    animatePlate(double(index));
    updateHover();
    requestPaint();
    if (onCurrentChanged)
        onCurrentChanged(index);
}

void SegmentedControl::animatePlate(double to)
{
    const double from = m_plateAt;
    if (!window()) {
        m_plateAt = to;
        return;
    }
    if (!m_plateAnimation) {
        m_plateAnimation = std::make_unique<Animation>(window());
        m_plateAnimation->setSpring(Motion::selection());
    }
    m_plateAnimation->stop();
    m_plateAnimation->onUpdate = [this, from, to](double value) {
        m_plateAt = from + (to - from) * value;
        requestPaint();
    };
    m_plateAnimation->start();
}

void SegmentedControl::updateHover()
{
    for (size_t i = 0; i < m_segments.size(); ++i) {
        // Only a button that is not already current, and not being pressed,
        // lights up: the plate already says where the pointer is.
        const bool lit = int(i) == m_hovered && int(i) != m_current && int(i) != m_pressed;
        m_segments[i]->animateHover(lit ? 1.0 : 0.0);
    }
}

void SegmentedControl::pointerPress(const PointerEvent& event)
{
    if (event.button != MouseButton::Left)
        return;
    const int index = itemAt(event.position);
    if (index >= 0)
        m_segments[size_t(index)]->setFocus(FocusReason::Mouse);
    setPressed(index);
}

void SegmentedControl::pointerRelease(const PointerEvent& event)
{
    const int pressed = m_pressed;
    setPressed(-1);
    if (pressed >= 0 && itemAt(event.position) == pressed)
        pick(pressed);
}

void SegmentedControl::pointerMove(const PointerEvent& event)
{
    const int index = itemAt(event.position);
    if (index == m_hovered)
        return;
    m_hovered = index;
    updateHover();
    requestPaint();
}

void SegmentedControl::pointerEnter()
{
    // Position is not yet known; wait for the first pointerMove.
}

void SegmentedControl::pointerLeave()
{
    if (m_hovered < 0)
        return;
    m_hovered = -1;
    updateHover();
    requestPaint();
}

} // namespace Lingmo::ui
