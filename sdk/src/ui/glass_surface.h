// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>

#include "ui/geometry.h"
#include "ui/painter.h"

namespace Lingmo::ui {

// How a glass surface is being touched, which is all the material needs to
// know about the control: the rest of a control's state is its own.
struct GlassSurfaceState
{
    bool enabled = true;
    bool pressed = false;
    // 0 at rest, 1 fully hovered.
    double hover = 0;
    // An accent edge in place of the light one, for a surface that has the
    // keyboard or an open popup. Drawn instead of the edge, not over it.
    std::optional<Color> accent;
};

// A lifted glass surface. What fills it is the frame behind it, blurred
// (Painter::drawBackdrop), under a tint faint enough that text on top stays
// legible; a shadow outside the shape separates it from the page, and the edge
// is light with a direction and no contour. Where the window has no copy of
// the frame — no offscreen surface, or a platform that paints none — it falls
// back to `fallback` as a solid fill, and that path is an approximation rather
// than the material.
//
// One function for every surface of this kind: a button, a combo box trigger
// and a row that lifts are the same material, and a difference between them
// should be a difference of state, not of drawing code.
void paintGlassSurface(Painter& painter, const RectF& bounds, double radius, Corners corners,
                       const GlassSurfaceState& state, Color fallback);

// A field: the other family, and the opposite of the one above. Its fill is
// flat — no directional light, no outline — because a field is not a groove
// the eye looks into; it is a place on the page where text goes. A bevel on a
// box this wide (a 40px row, thirteen hundred across) reads as a trench. The
// only edge it ever has is the accent ring outside it while it holds the
// keyboard, and that ring is what makes the focus visible, so the two fields
// draw it here rather than each in its own way.
void paintGlassWell(Painter& painter, const RectF& bounds, double radius, Corners corners,
                    Color fill, bool focused);

} // namespace Lingmo::ui
