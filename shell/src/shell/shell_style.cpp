// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/shell_style.h"

#include <algorithm>
#include <cmath>

#include "shell/shell_data.h"

namespace Lingmo::Shell {

static ShellStyle s_style;
static uint64_t s_generation = 0;
static bool s_reduceTransparency = false;

static const ComponentStyle &componentStyle(ShellComponent component)
{
    switch (component) {
    case ShellComponent::DockTooltip:
        return s_style.dockTooltip;
    case ShellComponent::MenubarPanel:
        return s_style.menubarPanel;
    case ShellComponent::ControlCenter:
        return s_style.controlCenter;
    case ShellComponent::Osd:
        return s_style.osd;
    }
    return s_style.controlCenter;
}

// Rounded to 16 bits, then wl_fixed, as popupGlass() does.
static float colorComponent(double value)
{
    return glassFixed(std::round(std::clamp(value, 0.0, 1.0) * 65535.0) / 65535.0);
}

const ShellStyle &shellStyle()
{
    return s_style;
}

void setShellStyle(const ShellStyle &style)
{
    s_style = style;
    ++s_generation;
}

uint64_t shellStyleGeneration()
{
    return s_generation;
}

void setReduceTransparency(bool reduce)
{
    s_reduceTransparency = reduce;
}

bool reduceTransparency()
{
    return s_reduceTransparency;
}

static render::GlassParams withMaterial(const GlassMaterial &material, const render::GlassParams &builtIn, bool dark)
{
    if (material == GlassMaterial {} || s_reduceTransparency)
        return builtIn;
    render::GlassParams glass = builtIn;
    if (material.blur)
        glass.blurSigma = glassFixed(*material.blur);
    if (material.refraction)
        glass.displacement = glassFixed(*material.refraction);
    if (material.chroma)
        glass.chroma = glassFixed(*material.chroma);
    if (material.saturation)
        glass.saturation = glassFixed(*material.saturation);
    if (material.rim)
        glass.rim = glassFixed(*material.rim);
    // The renderer draws the line rim only; a pack's rim_style is kept in the
    // model for the reflection rim a later renderer adds.
    if (material.bevel) {
        // The built-in lens keeps its depth a seventh past its bevel.
        glass.bevel = glassFixed(*material.bevel);
        glass.depth = glassFixed(*material.bevel * 16.0 / 14.0);
    }
    if (material.depth)
        glass.depth = glassFixed(*material.depth);
    if (material.profile)
        glass.profile = glassFixed(*material.profile);
    if (const std::optional<GlassColor> &tint = dark ? material.tintDark : material.tintLight) {
        glass.tintRed = colorComponent(tint->red);
        glass.tintGreen = colorComponent(tint->green);
        glass.tintBlue = colorComponent(tint->blue);
        glass.tintAlpha = colorComponent(tint->alpha);
    }
    return glass;
}

render::GlassParams componentGlass(ShellComponent component, const render::GlassParams &builtIn, bool dark)
{
    return withMaterial(componentStyle(component).material, builtIn, dark);
}

render::GlassParams moduleGlass(const render::GlassParams &builtIn, bool dark)
{
    return withMaterial(s_style.controlCenter.module, componentGlass(ShellComponent::ControlCenter, builtIn, dark),
                        dark);
}

render::GlassParams mediaGlass(const render::GlassParams &builtIn, bool dark)
{
    return withMaterial(s_style.controlCenter.media, moduleGlass(builtIn, dark), dark);
}

double componentRadius(ShellComponent component, double builtIn)
{
    // Whole pixels, as the window's blur takes them, so insets keep in step.
    if (const std::optional<double> radius = componentStyle(component).radius)
        return std::round(*radius);
    return builtIn;
}

} // namespace Lingmo::Shell
