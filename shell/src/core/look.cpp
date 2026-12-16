// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "core/look.h"

#include "base/file.h"
#include "base/json.h"
#include "base/paths.h"

namespace Lingmo {

namespace {

using base::json::Value;

struct Range
{
    double minimum;
    double maximum;
};

constexpr Range kBlur {0, 8};
constexpr Range kRefraction {0, 100};
constexpr Range kChroma {0, 0.1};
constexpr Range kSaturation {0.5, 2};
constexpr Range kRim {0, 1};
constexpr Range kBevel {2, 40};
constexpr Range kDepth {0, 64};
constexpr Range kProfile {1.5, 6};
constexpr Range kComponent {0, 1};
// Text sits on the panels, the tooltip and the OSD.
constexpr Range kTextTintAlpha {0.3, 1};

std::optional<double> number(const Value &value, Range range)
{
    if (!value.isNumber())
        return std::nullopt;
    const double number = value.toDouble();
    if (!(number >= range.minimum && number <= range.maximum))
        return std::nullopt;
    return number;
}

// A number, or an array of `count` numbers.
template<size_t count>
std::optional<std::array<double, count>> numbers(const Value &value, Range range)
{
    std::array<double, count> result {};
    if (const std::optional<double> single = number(value, range)) {
        result.fill(*single);
        return result;
    }
    if (!value.isArray() || value.size() != count)
        return std::nullopt;
    for (size_t i = 0; i < count; ++i) {
        const std::optional<double> element = number(value[i], range);
        if (!element)
            return std::nullopt;
        result[i] = *element;
    }
    return result;
}

std::optional<TintRamp> tintRamp(const Value &value, Range range)
{
    const std::optional<std::array<double, 3>> ends = numbers<3>(value, range);
    if (!ends)
        return std::nullopt;
    return TintRamp {(*ends)[0], (*ends)[1], (*ends)[2]};
}

std::optional<RimStyle> rimStyle(const Value &value)
{
    if (!value.isString())
        return std::nullopt;
    const std::string name = value.toString();
    if (name == "line")
        return RimStyle::Line;
    if (name == "reflection")
        return RimStyle::Reflection;
    return std::nullopt;
}

std::optional<int> hexDigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return std::nullopt;
}

// "#RRGGBB", "#RRGGBBAA" or [red, green, blue, alpha] from 0 to 1.
std::optional<GlassColor> color(const Value &value, Range alpha)
{
    std::array<double, 4> components {0, 0, 0, 1};
    if (value.isString()) {
        const std::string text = value.toString();
        if ((text.size() != 7 && text.size() != 9) || text[0] != '#')
            return std::nullopt;
        for (size_t i = 0; i * 2 + 1 < text.size(); ++i) {
            const std::optional<int> high = hexDigit(text[i * 2 + 1]);
            const std::optional<int> low = hexDigit(text[i * 2 + 2]);
            if (!high || !low)
                return std::nullopt;
            components[i] = (*high * 16 + *low) / 255.0;
        }
    } else {
        const std::optional<std::array<double, 4>> array =
                value.isArray() ? numbers<4>(value, kComponent) : std::nullopt;
        if (!array)
            return std::nullopt;
        components = *array;
    }
    if (!(components[3] >= alpha.minimum && components[3] <= alpha.maximum))
        return std::nullopt;
    return GlassColor {components[0], components[1], components[2], components[3]};
}

// One color for every end, or one for each of the clear, default and tinted
// ends.
std::optional<std::array<GlassColor, 3>> tintColors(const Value &value)
{
    if (const std::optional<GlassColor> single = color(value, kComponent))
        return std::array<GlassColor, 3> {*single, *single, *single};
    if (!value.isArray() || value.size() != 3)
        return std::nullopt;
    std::array<GlassColor, 3> result;
    for (size_t i = 0; i < 3; ++i) {
        const std::optional<GlassColor> end = color(value[i], kComponent);
        if (!end)
            return std::nullopt;
        result[i] = *end;
    }
    return result;
}

DockMaterial dockMaterial(const Value &role)
{
    DockMaterial material;
    material.blur = tintRamp(role["blur"], kBlur);
    material.refraction = tintRamp(role["refraction"], kRefraction);
    material.chroma = number(role["chroma"], kChroma);
    material.saturation = tintRamp(role["saturation"], kSaturation);
    material.rim = number(role["rim"], kRim);
    material.rimStyle = rimStyle(role["rim_style"]);
    material.bevel = number(role["bevel"], kBevel);
    material.depth = number(role["depth"], kDepth);
    material.profile = number(role["profile"], kProfile);
    material.tintLight = tintColors(role["tint_light"]);
    material.tintDark = tintColors(role["tint_dark"]);
    return material;
}

// `tintAlpha` is the tint's range: text sits on most components' glass.
GlassMaterial componentMaterial(const Value &role, Range tintAlpha = kTextTintAlpha)
{
    GlassMaterial material;
    material.blur = number(role["blur"], kBlur);
    material.refraction = number(role["refraction"], kRefraction);
    material.chroma = number(role["chroma"], kChroma);
    material.saturation = number(role["saturation"], kSaturation);
    material.rim = number(role["rim"], kRim);
    material.rimStyle = rimStyle(role["rim_style"]);
    material.bevel = number(role["bevel"], kBevel);
    material.depth = number(role["depth"], kDepth);
    material.profile = number(role["profile"], kProfile);
    material.tintLight = color(role["tint_light"], tintAlpha);
    material.tintDark = color(role["tint_dark"], tintAlpha);
    return material;
}

constexpr Range kDockRadius {0.1, 0.5};
constexpr Range kRadius {4, 32};
// A live change from no shadow would not show one until the window moves.
constexpr Range kShadow {0.05, 1.5};

constexpr Range kStiffness {1, 100};
constexpr Range kDuration {50, 2000};
constexpr Range kExponent {0.25, 4};
constexpr Range kSwell {-0.2, 0.2};
constexpr Range kRise {-32, 32};

std::optional<PresenceSpring> presenceSpring(const Value &value)
{
    const std::optional<double> stiffness = number(value["stiffness"], kStiffness);
    const std::optional<double> duration = number(value["duration"], kDuration);
    if (!stiffness || !duration)
        return std::nullopt;
    return PresenceSpring {*stiffness, *duration};
}

// Without both springs there is no presence; every other value left out
// follows the spring evenly, in place.
std::optional<PresenceStyle> presence(const Value &value)
{
    const std::optional<PresenceSpring> open = presenceSpring(value["open"]);
    const std::optional<PresenceSpring> close = presenceSpring(value["close"]);
    if (!open || !close)
        return std::nullopt;
    PresenceStyle style;
    style.open = *open;
    style.close = *close;
    style.lens = number(value["lens"], kExponent).value_or(1);
    style.tint = number(value["tint"], kExponent).value_or(1);
    // One exponent for both ways, or one for each of coming and going.
    if (const std::optional<std::array<double, 2>> rim = numbers<2>(value["rim"], kExponent)) {
        style.rimOpen = (*rim)[0];
        style.rimClose = (*rim)[1];
    }
    style.swell = number(value["swell"], kSwell).value_or(0);
    style.rise = number(value["rise"], kRise).value_or(0);
    return style;
}

constexpr Range kFrostSpread {0, 240};
constexpr Range kFrostShade {0, 0.5};

ModulesStyle modulesStyle(const Value &value)
{
    return value.isString() && value.toString() == "separate" ? ModulesStyle::Separate : ModulesStyle::Grouped;
}

DetailsStyle detailsStyle(const Value &value)
{
    return value.isString() && value.toString() == "from_module" ? DetailsStyle::FromModule : DetailsStyle::Slide;
}

KnobStyle knobStyle(const Value &value)
{
    return value.isString() && value.toString() == "lens" ? KnobStyle::Lens : KnobStyle::Solid;
}

PanelAppearance panelAppearance(const Value &value)
{
    return value.isString() && value.toString() == "dark" ? PanelAppearance::Dark : PanelAppearance::Follow;
}

ModuleOnStyle moduleOnStyle(const Value &value)
{
    return value.isString() && value.toString() == "white" ? ModuleOnStyle::White : ModuleOnStyle::Accent;
}

OsdPosition osdPosition(const Value &value)
{
    return value.isString() && value.toString() == "bar_item" ? OsdPosition::BarItem : OsdPosition::Top;
}

FrostStyle frost(const Value &value)
{
    FrostStyle style;
    style.blur = number(value["blur"], kBlur);
    style.spread = number(value["spread"], kFrostSpread);
    style.shade = number(value["shade"], kFrostShade);
    return style;
}

ModuleColors moduleColors(const Value &value)
{
    ModuleColors colors;
    colors.ink = color(value["ink"], kComponent);
    colors.fill = color(value["fill"], kComponent);
    colors.fillPressed = color(value["fill_pressed"], kComponent);
    colors.chevron = color(value["chevron"], kComponent);
    colors.track = color(value["track"], kComponent);
    colors.knob = color(value["knob"], kComponent);
    colors.knobShadow = color(value["knob_shadow"], kComponent);
    colors.onPressed = color(value["on_pressed"], kComponent);
    colors.onGlyph = color(value["on_glyph"], kComponent);
    return colors;
}

// `directory` is the pack's own folder.
ShellStyle shellStyle(const Value &root, const std::string &directory)
{
    const auto component = [&](const Value &value, bool ownsShadow) {
        ComponentStyle style;
        style.material = componentMaterial(value["material"]);
        style.radius = number(value["radius"], kRadius);
        if (ownsShadow)
            style.shadow = number(value["shadow"], kShadow);
        return style;
    };
    ShellStyle style;
    const Value &dock = root["dock"];
    style.dock.material = dockMaterial(dock["material"]);
    style.dock.radius = number(dock["radius"], kDockRadius);
    style.dock.shadow = number(dock["shadow"], kShadow);
    style.dockTooltip = component(root["dock_tooltip"], false);
    style.menubarPanel = component(root["menubar_panel"], false);
    const Value &controlCenter = root["controlcenter"];
    static_cast<ComponentStyle &>(style.controlCenter) = component(controlCenter, false);
    style.controlCenter.modules = modulesStyle(controlCenter["modules"]);
    style.controlCenter.appearance = panelAppearance(controlCenter["appearance"]);
    // White ink on the modules reads whatever the appearance, so their tint
    // may be as clear as the look wants.
    const Range moduleTint = style.controlCenter.appearance == PanelAppearance::Dark ? kComponent : kTextTintAlpha;
    style.controlCenter.module = componentMaterial(controlCenter["module"], moduleTint);
    style.controlCenter.media = componentMaterial(controlCenter["media"], moduleTint);
    style.controlCenter.moduleRadius = number(controlCenter["module_radius"], kRadius);
    style.controlCenter.mediaRadius = number(controlCenter["media_radius"], kRadius);
    style.controlCenter.frost = frost(controlCenter["frost"]);
    style.controlCenter.details = detailsStyle(controlCenter["details"]);
    style.controlCenter.knob = knobStyle(controlCenter["knob"]);
    style.controlCenter.moduleOn = moduleOnStyle(controlCenter["module_on"]);
    style.controlCenter.colorsLight = moduleColors(controlCenter["colors_light"]);
    style.controlCenter.colorsDark = moduleColors(controlCenter["colors_dark"]);
    if (controlCenter["icons"].isString() && controlCenter["icons"].toString() == "pack")
        style.controlCenter.iconsDirectory = directory + "/icons";
    style.controlCenter.presence = presence(controlCenter["presence"]);
    const Value &osd = root["osd"];
    static_cast<ComponentStyle &>(style.osd) = component(osd, true);
    style.osd.presence = presence(osd["presence"]);
    style.osd.position = osdPosition(osd["position"]);
    return style;
}

} // namespace

Look readLook(const std::string &id)
{
    if (id.empty() || id.find("..") != std::string::npos)
        return {};
    return readLookFile(base::paths::dataHome() + "/lingmo/looks/" + id + "/look.json");
}

Look readLookFile(const std::string &path)
{
    Look look;
    const std::optional<std::string> text = base::file::read(path);
    if (!text)
        return look;
    const std::optional<base::json::Value> root = base::json::Value::parse(*text);
    if (!root)
        return look;
    const size_t slash = path.rfind('/');
    look.style = shellStyle(*root, slash == std::string::npos ? std::string(".") : path.substr(0, slash));
    return look;
}

} // namespace Lingmo
