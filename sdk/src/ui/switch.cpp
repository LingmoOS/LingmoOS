// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/color_provider.h"
#include "ui/switch.h"

#include <algorithm>
#include <chrono>

#include "ui/animation.h"
#include "ui/painter.h"

namespace Lingmo::ui {

static constexpr SizeF kIndicator = {38, 20};
static constexpr double kHandle = 16;
static constexpr double kHandleMargin = 2;

static Color mix(Color from, Color to, double t)
{
    const auto channel = [t](uint8_t a, uint8_t b) { return uint8_t(a + (b - a) * t + 0.5); };
    return {channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b), channel(from.a, to.a)};
}

Switch::Switch(std::string text)
    : ToggleControl(std::move(text), kIndicator, 8, Kind::Switch)
{
}

Switch::~Switch() = default;

void Switch::checkedChanged(bool animated)
{
    const double target = isChecked() ? 1 : 0;
    if (!animated || !window()) {
        // A state set from code, such as a page loading its values, snaps.
        m_handle = m_color = target;
        return;
    }
    if (!m_handleAnimation) {
        m_handleAnimation = std::make_unique<Animation>(window());
        m_handleAnimation->setDuration(std::chrono::milliseconds(250));
        m_handleAnimation->setEasing(Animation::Easing::OutSine);
        m_handleAnimation->onUpdate = [this](double value) {
            m_handle = m_handleFrom + ((isChecked() ? 1 : 0) - m_handleFrom) * value;
            requestPaint();
        };
        m_colorAnimation = std::make_unique<Animation>(window());
        m_colorAnimation->setDuration(std::chrono::milliseconds(125));
        m_colorAnimation->setEasing(Animation::Easing::InOutCubic);
        m_colorAnimation->onUpdate = [this](double value) {
            m_color = m_colorFrom + ((isChecked() ? 1 : 0) - m_colorFrom) * value;
            requestPaint();
        };
    }
    m_handleFrom = m_handle;
    m_colorFrom = m_color;
    m_handleAnimation->start();
    m_colorAnimation->start();
}

void Switch::paintIndicator(Painter& painter, const RectF& rect)
{
    const Theme& theme = Theme::current();
    painter.save();
    if (!isEnabled())
        painter.multiplyOpacity(0.5);

    const double radius = rect.height / 2;
    const Color trackColor = mix(color(ColorId::SwitchTrack), color(ColorId::SwitchTrackOn), m_color);
    // Hover brightens the track slightly for a tactile preview.
    Color displayTrack = isHovered()
        ? mix(trackColor, Color{255, 255, 255, trackColor.a}, theme.darkMode ? 0.12 : 0.10)
        : trackColor;
    if (isPressed())
        displayTrack = mix(displayTrack, Color{0, 0, 0, displayTrack.a}, theme.darkMode ? 0.10 : 0.06);

    // Glass draws the track and the bead through the snapped shape the rim uses,
    // so the gradient, the fill and the contour land on the same pixels; one
    // antialiased edge against a snapped one leaves a fringe of its own.
    if (theme.controlStyle == 1) {
        painter.fillRoundedRect(rect, radius, displayTrack, Corners::Circular);
        // The track is a groove, and light falls into it from above: the top
        // inner edge sits in shadow and the bottom edge catches light. A flat
        // fill reads as a decal rather than as something the bead sits in.
        painter.fillRoundedRect(rect, radius,
                                LinearGradient::vertical(rect, Color{0, 0, 0, 10},
                                                         Color{255, 255, 255, 26}),
                                Corners::Circular);
    } else {
        painter.drawSmoothRectangle(rect, radius, displayTrack);
    }

    const double travel = rect.width - kHandle - 2 * kHandleMargin;
    const RectF handle = {rect.x + kHandleMargin + travel * m_handle,
                          rect.y + (rect.height - kHandle) / 2, kHandle, kHandle};

    if (theme.controlStyle == 1) {
        // Liquid Glass: the bead floats in the groove, so its shadow stays
        // outside the bead and inside the track — unclipped it would spill
        // onto the page past the pill's end.
        painter.save();
        painter.clipRoundedRect(rect, radius, Corners::Circular);
        painter.drawOuterShadow(handle, kHandle / 2, 2,
                                Color{0, 0, 0, uint8_t(theme.darkMode ? 60 : 34)}, {0, 1},
                                Corners::Circular);
        painter.restore();
        painter.fillRoundedRect(handle, kHandle / 2, color(ColorId::SwitchHandle), Corners::Circular);
        // A white bead on the pale off-track has no edge of its own; on the
        // accent it does, and a contour there would only thicken the shadow's
        // ring into a grey halo.
        if (m_color < 0.5) {
            painter.strokeRoundedRect(handle.adjusted(0.5, 0.5, -0.5, -0.5), kHandle / 2 - 0.5,
                                      Color{0, 0, 0, 22}, painter.borderWidth(1), Corners::Circular);
        }
    } else {
        painter.drawSmoothRectangle(handle, kHandle / 2, color(ColorId::SwitchHandle));
    }
    painter.restore();
}

} // namespace Lingmo::ui
