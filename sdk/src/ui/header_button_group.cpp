// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/header_button_group.h"

#include "ui/header_button.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "ui/window.h"

namespace Lingmo::ui {

// The vertical divider between neighbouring buttons is inset from the plate's
// top and bottom by this much so it doesn't reach the rounded corners.
static constexpr double kDividerInset = 6;
// How far a segment's own state sits inside it, so the ends keep the plate's
// curve instead of touching it.
static constexpr double kSegmentInset = 2;

HeaderButtonGroup::HeaderButtonGroup(double segment)
    : m_segment(segment)
{
    setMovesWindow(true);
}

HeaderButton* HeaderButtonGroup::addButton(std::string glyph, double glyphSize)
{
    HeaderButton* button = addChild<HeaderButton>(std::string(), m_segment);
    button->setGlyph(std::move(glyph), glyphSize);
    // The plate is the group's; a button that kept its own would draw a bead
    // inside the plate the moment the pointer reached it.
    button->setPlateVisible(false);
    m_buttons.push_back(button);
    return button;
}

HeaderButton* HeaderButtonGroup::addButton(std::unique_ptr<HeaderButton> button)
{
    HeaderButton* raw = button.get();
    addChild(std::move(button));
    raw->setPlateVisible(false);
    m_buttons.push_back(raw);
    return raw;
}

SizeF HeaderButtonGroup::sizeHint() const
{
    int visible = 0;
    for (const HeaderButton* button : m_buttons) {
        if (button->isVisible())
            ++visible;
    }
    return {visible * m_segment, m_segment};
}

void HeaderButtonGroup::layout()
{
    const RectF bounds = localRect();
    const SizeF hint = sizeHint();
    // Distribute the actual width proportionally so buttons stay square if the
    // group is sized differently from its hint.
    const double width = hint.width > 0 ? bounds.width * m_segment / hint.width : 0;
    double x = 0;
    for (HeaderButton* button : m_buttons) {
        if (!button->isVisible())
            continue;
        button->setGeometry({x, 0, width, bounds.height});
        x += width;
    }
}

void HeaderButtonGroup::paint(Painter& painter)
{
    const Window* window = this->window();
    const bool dark = window ? window->headerDarkMode() : Theme::current().darkMode;
    const RectF bounds = localRect();
    const double radius = m_segment / 2;

    // Plate background: the same frosted appearance as a single HeaderButton
    // plate, covering the whole group.
    const double alpha = 0.11;
    if (dark) {
        painter.fillRoundedRect(bounds, radius, Color{255, 255, 255, uint8_t(alpha * 255)});
        painter.strokeRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5,
                                  Color{255, 255, 255, uint8_t(0.22 * 255)}, 1);
    } else {
        painter.fillRoundedRect(bounds, radius, Color{0, 0, 0, uint8_t(0.07 * 255)});
        painter.strokeRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5,
                                  Color{255, 255, 255, uint8_t(0.35 * 255)}, 1);
    }

    // Hairline dividers between visible buttons, under the states so that a
    // held segment reads as one piece rather than two halves of one.
    const Color edge = (dark ? Color{255, 255, 255, 36} : Color{0, 0, 0, 30});
    bool first = true;
    for (const HeaderButton* button : m_buttons) {
        if (!button->isVisible())
            continue;
        if (!first) {
            painter.drawVerticalLine(button->geometry().x,
                                     bounds.y + kDividerInset,
                                     bounds.height - 2 * kDividerInset,
                                     edge);
        }
        first = false;
    }

    // The segment under the pointer and the one held: the group draws these,
    // because each button's own plate is a bead, and a bead per glyph inside
    // one plate reads as a control laid on another control.
    //
    // Their corners are the theme's, not the plate's: a segment as round as the
    // plate is a circle, and a circle in the middle of a pill is the bead again.
    // The ends take the plate's curve from a clip, so the first and last
    // segments follow the caps while the middle one stays a plate.
    painter.save();
    painter.clipRoundedRect(bounds, radius, Corners::Circular);
    const double stateRadius = Theme::current().smallRadius;
    for (const HeaderButton* button : m_buttons) {
        if (!button->isVisible() || !button->isEnabled())
            continue;
        const bool down = button->isDown() || button->isChecked() || button->isHighlightedNow();
        const double hover = button->hoverAmount();
        if (!down && hover <= 0)
            continue;
        const RectF segment = button->geometry();
        const RectF state = segment.adjusted(kSegmentInset, kSegmentInset, -kSegmentInset, -kSegmentInset);
        const double weight = down ? 0.16 : 0.10 * hover;
        painter.fillRoundedRect(state, stateRadius,
                                dark ? Color{255, 255, 255, uint8_t(weight * 255)}
                                     : Color{0, 0, 0, uint8_t(weight * 255)});
    }
    painter.restore();
}

} // namespace Lingmo::ui
