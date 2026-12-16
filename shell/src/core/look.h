// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef LINGMO_CORE_LOOK_H_
#define LINGMO_CORE_LOOK_H_

#include <array>
#include <optional>
#include <string>

namespace Lingmo {

// A value at the clear, default and tinted ends of the dock's glass tint.
struct TintRamp
{
    double clear = 0;
    double middle = 0;
    double tinted = 0;

    bool operator==(const TintRamp &) const = default;
};

// Straight, each component from 0 to 1.
struct GlassColor
{
    double red = 0;
    double green = 0;
    double blue = 0;
    double alpha = 0;

    bool operator==(const GlassColor &) const = default;
};

// What the glass's lit edge shows.
enum class RimStyle {
    Line,
    // What lies past the far edge, across the glass.
    Reflection,
};

// The dock's glass: its values follow the dock's glass tint setting.
struct DockMaterial
{
    std::optional<TintRamp> blur;
    std::optional<TintRamp> refraction;
    std::optional<double> chroma;
    std::optional<TintRamp> saturation;
    std::optional<double> rim;
    std::optional<RimStyle> rimStyle;
    std::optional<double> bevel;
    // Unset, it follows the bevel.
    std::optional<double> depth;
    // The lip's superellipse exponent: lower rolls off softer.
    std::optional<double> profile;
    // Blended premultiplied from end to end.
    std::optional<std::array<GlassColor, 3>> tintLight;
    std::optional<std::array<GlassColor, 3>> tintDark;

    bool operator==(const DockMaterial &) const = default;
};

struct GlassMaterial
{
    std::optional<double> blur;
    std::optional<double> refraction;
    std::optional<double> chroma;
    std::optional<double> saturation;
    std::optional<double> rim;
    std::optional<RimStyle> rimStyle;
    std::optional<double> bevel;
    // Unset, it follows the bevel.
    std::optional<double> depth;
    // The lip's superellipse exponent: lower rolls off softer.
    std::optional<double> profile;
    std::optional<GlassColor> tintLight;
    std::optional<GlassColor> tintDark;

    bool operator==(const GlassMaterial &) const = default;
};

// One way of a presence: a critically damped spring left to run for a time,
// which it ends arrived.
struct PresenceSpring
{
    // Its angular frequency, per second.
    double stiffness = 0;
    // Milliseconds.
    double duration = 0;

    bool operator==(const PresenceSpring &) const = default;
};

// How a component's glass comes and goes. The blur behind it switches at
// once; the rest follows the spring.
struct PresenceStyle
{
    PresenceSpring open;
    PresenceSpring close;
    // Exponents over how far the spring has gone: 1 follows it evenly, a
    // higher one comes later and goes sooner.
    double lens = 1;
    double tint = 1;
    double rimOpen = 1;
    double rimClose = 1;
    // The content is this much larger while the glass is not there yet;
    // negative, smaller.
    double swell = 0;
    // Logical pixels the content sits above its place meanwhile; negative,
    // below.
    double rise = 0;

    bool operator==(const PresenceStyle &) const = default;
};

// How the Control Center draws its modules.
enum class ModulesStyle {
    // Tiles on one panel of glass.
    Grouped,
    // Each its own glass, over a frost where the look gives one.
    Separate,
};

// How a Control Center module's detail page comes in.
enum class DetailsStyle {
    // It slides in from the side as the modules slide out.
    Slide,
    // It grows out of its module's place as the other modules fade out.
    FromModule,
};

// A Control Center slider's knob while it is held.
enum class KnobStyle {
    Solid,
    // Lifted into a clear lens over its track.
    Lens,
};

// The palette the Control Center wears.
enum class PanelAppearance {
    // The appearance's: light or dark with it.
    Follow,
    // The dark one whatever the appearance, its ink white.
    Dark,
};

// How the Control Center lights what is switched on: a module's disc, a
// page's chosen row and a level's fill.
enum class ModuleOnStyle {
    // In the accent, its glyph white.
    Accent,
    // In white, its glyph in the accent; a module that is all disc takes a
    // dark glyph.
    White,
};

// The frost behind separate modules: what lies behind them blurred, fading
// out around them.
struct FrostStyle
{
    // Its own blur; unset, the modules'.
    std::optional<double> blur;
    // Logical pixels it reaches past the modules; unset, there is no frost.
    std::optional<double> spread;
    // How much it darkens what lies behind it, from 0 to 1.
    std::optional<double> shade;

    bool operator==(const FrostStyle &) const = default;
};

// The Control Center's own colours for one appearance: its separate modules'
// ink, the flat fill of their discs, the chevron they show under the pointer,
// their sliders' line and knob, and what `module_on` "white" lights. An unset
// one is the palette's.
struct ModuleColors
{
    std::optional<GlassColor> ink;
    std::optional<GlassColor> fill;
    std::optional<GlassColor> fillPressed;
    std::optional<GlassColor> chevron;
    // A slider's line where it is not filled, its knob and the knob's shadow.
    std::optional<GlassColor> track;
    std::optional<GlassColor> knob;
    std::optional<GlassColor> knobShadow;
    // A white disc while pressed, and the glyph on a module that is all
    // white disc.
    std::optional<GlassColor> onPressed;
    std::optional<GlassColor> onGlyph;

    bool operator==(const ModuleColors &) const = default;
};

struct DockStyle
{
    DockMaterial material;
    // The floating dock's corner radius as a fraction of its thickness.
    std::optional<double> radius;
    std::optional<double> shadow;

    bool operator==(const DockStyle &) const = default;
};

struct ComponentStyle
{
    GlassMaterial material;
    // Logical pixels.
    std::optional<double> radius;
    // Only for a component that owns its shadow.
    std::optional<double> shadow;
    // Only for the Control Center and the OSD; unset, they show and hide at
    // once.
    std::optional<PresenceStyle> presence;

    bool operator==(const ComponentStyle &) const = default;
};

struct ControlCenterStyle : ComponentStyle
{
    ModulesStyle modules = ModulesStyle::Grouped;
    // A separate module's glass, over the Control Center's own material.
    GlassMaterial module;
    // The media module's glass, over a separate module's: it is the largest,
    // and a larger piece of glass may take a wider lens.
    GlassMaterial media;
    // Logical pixels, for the separate modules that are neither pills nor
    // circles: unset, the Control Center's own radius.
    std::optional<double> moduleRadius;
    // The media module's; unset, the other modules'.
    std::optional<double> mediaRadius;
    FrostStyle frost;
    DetailsStyle details = DetailsStyle::Slide;
    KnobStyle knob = KnobStyle::Solid;
    PanelAppearance appearance = PanelAppearance::Follow;
    ModuleOnStyle moduleOn = ModuleOnStyle::Accent;
    // Over the palette, under the light and the dark appearance; kept dark,
    // the Control Center wears the dark ones.
    ModuleColors colorsLight;
    ModuleColors colorsDark;
    // The pack's folder of artwork for the modules, where the look brings
    // its own: each icon found there stands in for the built-in one. Empty,
    // all are built in.
    std::string iconsDirectory;

    bool operator==(const ControlCenterStyle &) const = default;
};

// Where the OSD shows a level.
enum class OsdPosition {
    // At the top of the screen, centred under the bar.
    Top,
    // Hung under the bar's item the level belongs to, as a slider module of
    // the Control Center's.
    BarItem,
};

struct OsdStyle : ComponentStyle
{
    OsdPosition position = OsdPosition::Top;

    bool operator==(const OsdStyle &) const = default;
};

// The compositor-drawn shell components' styles; an unset value keeps the
// built-in one.
struct ShellStyle
{
    DockStyle dock;
    ComponentStyle dockTooltip;
    ComponentStyle menubarPanel;
    ControlCenterStyle controlCenter;
    OsdStyle osd;

    bool operator==(const ShellStyle &) const = default;
};

// What the active look pack chose; an absent, unknown or out of range value
// keeps the built-in look.
struct Look
{
    ShellStyle style;

    bool operator==(const Look &) const = default;
};

// id is "<owner>/<repo>" as the Appearance service gives it; empty is the
// built-in look.
Look readLook(const std::string &id);

Look readLookFile(const std::string &path);

} // namespace Lingmo

#endif // LINGMO_CORE_LOOK_H_
