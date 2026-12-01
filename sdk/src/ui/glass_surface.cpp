// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/glass_surface.h"

#include <algorithm>
#include <cmath>

#include "ui/color_provider.h"
#include "ui/painter.h"
#include "ui/theme.h"

namespace Lingmo::ui {

namespace {

Color mix(Color from, Color to, double amount)
{
    const double t = std::clamp(amount, 0.0, 1.0);
    return {uint8_t(std::lround(from.r + (to.r - from.r) * t)),
            uint8_t(std::lround(from.g + (to.g - from.g) * t)),
            uint8_t(std::lround(from.b + (to.b - from.b) * t)),
            uint8_t(std::lround(from.a + (to.a - from.a) * t))};
}

// The veil over the backdrop. It is not the surface colour — the surface is
// what is behind it. This only has to hold the text off the content: light
// mode darkens by ten levels, dark mode lightens by fourteen.
Color veil(const Theme& theme, const GlassSurfaceState& state)
{
    Color tint = theme.darkMode ? Color{255, 255, 255, 14} : Color{0, 0, 0, 10};
    if (state.pressed)
        tint = theme.darkMode ? Color{255, 255, 255, 6} : Color{0, 0, 0, 26};
    else if (state.hover > 0)
        tint = mix(tint, theme.darkMode ? Color{255, 255, 255, 22} : Color{0, 0, 0, 4},
                   state.hover);
    if (!state.enabled)
        tint = tint.withAlpha(tint.a / 255.0 * 0.5);
    return tint;
}

} // namespace

void paintGlassSurface(Painter& painter, const RectF& bounds, double radius, Corners corners,
                       const GlassSurfaceState& state, Color fallback)
{
    const Theme& theme = Theme::current();
    const Color tint = veil(theme, state);

    // The shadow stays outside the shape: the surface is translucent, and a
    // shadow under it would show through as a grey body.
    if (state.enabled)
        painter.drawOuterShadow(bounds, radius, 8,
                                Color{0, 0, 0, uint8_t(theme.darkMode ? 70 : 22)}, {0, 2});

    if (painter.backdrop()) {
        // The blur the system gives regular glass: shapes behind stay shapes,
        // words stop being words. Much more and the plate turns into a flat
        // wash, which is what it was before it had a backdrop.
        painter.drawBackdrop(bounds, radius, 12, corners, tint);
    } else {
        if (!state.enabled)
            fallback = fallback.withAlpha(fallback.a / 255.0 * 0.28);
        painter.fillRoundedRect(bounds, radius, fallback, corners);
        painter.fillRoundedRect(bounds, radius, tint, corners);
    }

    const RectF rim = bounds.adjusted(0.5, 0.5, -0.5, -0.5);
    if (state.accent) {
        // Focus or an open popup: the accent is the edge, and the light would
        // only double it.
        painter.strokeRoundedRect(rim, std::max(0.0, radius - 0.5), *state.accent,
                                  painter.borderWidth(1), corners);
        return;
    }

    // The edge is light, not a frame: a bright band hugging the border from
    // inside, strongest along the top, and nothing else. A second, darker line
    // a couple of pixels in was tried as the glass's thickness, and it is the
    // reason a pop-up button read as a field with a white outline: two parallel
    // lines a hair apart are a border, however faint either one is. The shadow
    // outside is what separates the surface from the page; the surface itself
    // ends at the light.
    const double rimAlpha = state.enabled ? (state.pressed ? 0.30 : (state.hover > 0 ? 0.62 : 0.50))
                                          : 0.20;
    // White on a dark fill is already contrast: the same band that is ten levels
    // over a pale surface is a hundred over a near-black one, and reads as a
    // grey border drawn round the control. The dark theme's edge therefore
    // carries a third of the light, which is the weight the segmented plate and
    // the tab bar already use.
    const double rimScale = theme.darkMode ? 0.32 : 1.0;
    // The light has a direction, so the rim cannot close. The top carries it;
    // the bottom gets the other end of the same light — a shade. Lighting the
    // bottom as well drew a white line under the plate, and because the drop
    // shadow darkens the pixel just below it, that line was the *most* visible
    // part of the edge on a pale page: the plate read as a bevel, lit from both
    // sides, rather than as something lit from above. A dark hairline is not the
    // all-round contour this material must not have — it is one side of a
    // directional edge, and it is what gives the plate a bottom.
    // The dark theme keeps a dim white there instead: over a near-black fill a
    // shade has nothing to darken.
    const Color bottom = theme.darkMode
        ? Color{255, 255, 255, uint8_t(rimAlpha * rimScale * 0.45 * 255)}
        : Color{0, 0, 0, uint8_t(rimAlpha * rimScale * 0.07 * 255)};
    painter.strokeLitRim(bounds.adjusted(0.75, 0.75, -0.75, -0.75),
                         std::max(0.0, radius - 0.75),
                         Color{255, 255, 255, uint8_t(rimAlpha * rimScale * 255)},
                         bottom, 1.5);
}

void paintGlassWell(Painter& painter, const RectF& bounds, double radius, Corners corners,
                    Color fill, bool focused)
{
    const Theme& theme = Theme::current();
    // The shadow, only on focus: at rest a field is part of the page, and a
    // shadow would say it is a plate lying on top of it.
    if (focused)
        painter.drawOuterShadow(bounds, radius, 6,
                                Color{0, 0, 0, uint8_t(theme.darkMode ? 50 : 22)}, {0, 1}, corners);
    painter.fillRoundedRect(bounds, radius, fill, corners);
    if (focused) {
        painter.drawRoundedRect(bounds.adjusted(-2, -2, 2, 2), {radius, -2, corners},
                                Color{0, 0, 0, 0}, 2, color(ColorId::TextFieldFocusRing));
    }
}

} // namespace Lingmo::ui
