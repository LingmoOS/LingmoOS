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

// The physical glass of a lifted control surface, the same optics the
// compositor draws for a whole window, parameter for parameter. The backdrop
// is softened, refracted through a rounded superellipse lens, split into red
// and blue by the chroma, tinted, then lit by a normal-driven specular and a
// normal-driven rim — no fixed gradient. Lengths are logical pixels, angles
// degrees; they are scaled to device pixels as the painter draws. The rim is
// on by default, because a control sits inside a window and has no compositor
// outline to give it an edge.
struct GlassSurfaceMaterial
{
    // Reserved for a separate blur pass before refraction; the control layer
    // has none yet, so the 4-tap sampling is the only softening it gets.
    double blurSigma = 1.2;
    double bevel = 14;
    double depth = 16;
    double ior = 1.7;
    double profile = 2.5;
    double displacement = 36;
    double chroma = 0.05;
    double lightAngle = 50;
    // A control's backdrop is far flatter than a window's, so the surface has
    // to carry the light itself: the specular reaches the bevel's slopes, and
    // the sheen, which the compositor leaves off behind a real desktop, is
    // what gives the face its gloss. At zero the glass reads as a flat tint.
    double specularIntensity = 1.3;
    double shininess = 26;
    double sheen = 0.12;
    double ambientOcclusion = 0;
    double ambientOcclusionRadius = 4;
    double saturation = 1;
    double rim = 0.6;
    double tintRed = 1;
    double tintGreen = 1;
    double tintBlue = 1;
    double tintAlpha = 0.12;
};

// A lifted glass surface. What fills it is the frame behind it, refracted and
// lit (see GlassSurfaceMaterial); a shadow outside the shape separates it from
// the page, and the edge is a normal-driven rim with no fixed contour. Where
// the window has no copy of the frame — no offscreen surface, or a platform
// that paints none — it falls back to `fallback` as a solid fill, and that
// path is an approximation rather than the material.
//
// One function for every surface of this kind: a button, a combo box trigger
// and a row that lifts are the same material, and a difference between them
// should be a difference of state, not of drawing code.
void paintGlassSurface(Painter& painter, const RectF& bounds, double radius, Corners corners,
                       const GlassSurfaceState& state, Color fallback);

// A raised solid plate — a selected row, a tab, a segmented plate, a header
// bead. It is filled with `fill` and edged by the same normal-driven rim as
// the glass: the top and bottom catch the light and the sides shade, so no
// edge is a fixed gradient. `rimIntensity` is 0 to 1, the glass's own weight.
void paintLitPlate(Painter& painter, const RectF& bounds, double radius, Corners corners,
                   Color fill, double rimIntensity = 0.5);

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
