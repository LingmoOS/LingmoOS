// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/color_provider.h"
#include "ui/header_button.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include "include/core/SkImage.h"

#include "ui/animation.h"
#include "ui/icon_loader.h"
#include "ui/motion.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "ui/window.h"

namespace Lingmo::ui {

// The artwork is drawn on a 24-pixel grid; any other size would be soft.
static constexpr double kArtwork = 24;

HeaderButton::HeaderButton(std::string artwork, double size)
    : m_artwork(std::move(artwork))
    , m_size(size)
{
    setMovesWindow(true);
}

void HeaderButton::setArtwork(std::string artwork)
{
    m_artwork = std::move(artwork);
    requestPaint();
}

void HeaderButton::setGlyph(std::string name, double size)
{
    m_glyph = std::move(name);
    m_glyphSize = size;
    requestPaint();
}

void HeaderButton::setChecked(bool checked)
{
    if (m_checked == checked)
        return;
    m_checked = checked;
    paintState();
}

void HeaderButton::paintState()
{
    requestPaint();
    if (!m_plateVisible && parent())
        parent()->requestPaint();
}

void HeaderButton::setHighlighted(bool highlighted)
{
    if (m_highlighted == highlighted)
        return;
    m_highlighted = highlighted;
    paintState();
}

void HeaderButton::setPlateVisible(bool visible)
{
    if (m_plateVisible == visible)
        return;
    m_plateVisible = visible;
    paintState();
}

void HeaderButton::setPlateAlphas(PlateAlphas light, PlateAlphas dark)
{
    m_light = light;
    m_dark = dark;
    requestPaint();
}

void HeaderButton::setGlyphColor(std::optional<Color> color)
{
    if (color == m_glyphColor)
        return;
    m_glyphColor = color;
    requestPaint();
}

void HeaderButton::paint(Painter& painter)
{
    const Window* window = this->window();
    // The header's mode, which a window may set apart from the theme.
    const bool dark = window ? window->headerDarkMode() : Theme::current().darkMode;
    const Color tint = ColorProvider::forMode(dark).get(ColorId::HeaderButtonTint);
    const Rect box = painter.deviceRect(localRect());
    // The icon at whole logical pixels in the button, then snapped onto the
    // device grid as Icon snaps it.
    const double iconSize = m_glyph.empty() ? kArtwork : m_glyphSize;
    const RectF bounds = localRect();
    const Rect icon = painter.snappedRect({std::round((bounds.width - iconSize) / 2),
                                          std::round((bounds.height - iconSize) / 2), iconSize, iconSize});

    // The plate keeps the icon's parity, so both stay centred on the same pixel.
    const bool pressed = m_pressed || m_checked;
    const double effectiveHover = pressed ? 1.0 : m_hoverAmount;
    if (m_plateVisible && isEnabled() && (pressed || effectiveHover > 0 || m_highlighted)) {
        const PlateAlphas& alphas = dark ? m_dark : m_light;
        const double alpha = pressed ? alphas.pressed : alphas.hovered * effectiveHover;
        const int margin = int(std::lround(m_size * 0.1 * painter.scale()));
        int plate = std::min(box.width, box.height) - 2 * margin;
        if ((plate - icon.width) % 2 != 0)
            plate -= 1;
        const Rect plateRect = {icon.x + (icon.width - plate) / 2, icon.y + (icon.height - plate) / 2, plate, plate};
        if (Theme::current().controlStyle == 1) {
            // Liquid Glass: shadow + glass bead fill + rim pair. The shadow is
            // kept outside the bead: the fill is translucent, and a shadow
            // underneath it shows through as a grey ring.
            const RectF bead{double(plateRect.x), double(plateRect.y),
                             double(plateRect.width), double(plateRect.height)};
            painter.drawOuterShadow(bead, plate / 2.0, 4,
                                    dark ? Color{0, 0, 0, uint8_t(50 * alpha)}
                                         : Color{0, 0, 0, uint8_t(22 * alpha)},
                                    {0, 1.0}, Corners::Circular);
            const Color glassFill = dark
                ? Color{255, 255, 255, uint8_t(alpha * 0.55 * 255)}
                : tint.withAlpha(alpha);
            painter.fillDeviceRoundedRect(plateRect, plate / 2.0, glassFill);
            // 1px edge, lit from above: visible only while the bead is shown.
            const double rimA = dark ? 0.28 : 0.35;
            const RectF rim = bead.adjusted(0.5, 0.5, -0.5, -0.5);
            painter.strokeLitRim(rim, plate / 2.0 - 0.5,
                                 Color{255, 255, 255, uint8_t(rimA * alpha * 255)},
                                 Color{0, 0, 0, uint8_t(0.20 * alpha * 255)}, 1);
        } else {
            painter.fillDeviceRoundedRect(plateRect, plate / 2.0, tint.withAlpha(alpha));
        }
    }

    const std::string artworkName = currentArtwork();
    if (artworkName.empty() && m_glyph.empty())
        return;
    const double opacity = !isEnabled() ? 0.35 : (window && window->isActive()) ? 1.0 : 0.6;
    const int side = icon.width;
    const Color ink = m_glyphColor.value_or(tint);
    sk_sp<SkImage> image = m_glyph.empty()
            ? IconLoader::instance().glyph("window-" + artworkName, side, ink)
            : IconLoader::instance().glyph(m_glyph, side, ink);
    painter.save();
    painter.multiplyOpacity(opacity);
    painter.drawImage(image.get(), icon.x, icon.y);
    painter.restore();
}

void HeaderButton::animateHover(double target)
{
    if (!window()) {
        m_hoverAmount = target;
        return;
    }
    if (!m_hoverAnimation) {
        m_hoverAnimation = std::make_unique<Animation>(window());
        m_hoverAnimation->setSpring(Motion::state());
    }
    const double from = m_hoverAmount;
    m_hoverAnimation->stop();
    m_hoverAnimation->onUpdate = [this, from, target](double v) {
        m_hoverAmount = from + (target - from) * v;
        paintState();
    };
    m_hoverAnimation->start();
}

void HeaderButton::pointerEnter()
{
    m_hovered = true;
    animateHover(1.0);
}

void HeaderButton::pointerLeave()
{
    m_hovered = false;
    animateHover(0.0);
}

void HeaderButton::pointerPress(const PointerEvent& event)
{
    if (event.button != MouseButton::Left)
        return;
    m_pressed = true;
    paintState();
}

void HeaderButton::pointerRelease(const PointerEvent& event)
{
    if (!m_pressed)
        return;
    m_pressed = false;
    paintState();
    if (localRect().contains(event.position) && onClicked)
        onClicked();
}

} // namespace Lingmo::ui
