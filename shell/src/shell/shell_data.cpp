// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/shell_data.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string_view>

#include "ui/theme.h"

namespace Lingmo::Shell {

static std::string &dataDirectory()
{
    static std::string directory = LINGMO_SHELL_DATA_DIR;
    return directory;
}

std::string shellDataFile(std::string_view name)
{
    return dataDirectory() + "/" + std::string(name);
}

void setShellDataDirectoryForTesting(std::string directory)
{
    dataDirectory() = std::move(directory);
}

double taskbarChipHeight(double taskbarHeight)
{
    // The reference shelf's chips take 77 % of the bar.
    return std::round(std::max(0.0, taskbarHeight) * 0.77);
}

ui::Color taskbarChipFill(bool dark)
{
    // A white veil, heavier on the light bar; over the glass it reads as the
    // slightly brighter plate the reference shows.
    return ui::Color {255, 255, 255, 255}.withAlpha(dark ? 0.14 : 0.58);
}

ui::Color taskbarChipInk(bool dark)
{
    return dark ? ui::Color::rgb(0xFFFFFF) : ui::Theme::current().text;
}

ui::Color taskbarChipHover(bool dark)
{
    return dark ? ui::Color {255, 255, 255, 255}.withAlpha(0.10)
                : ui::Color {0, 0, 0, 255}.withAlpha(0.05);
}

float glassFixed(double value)
{
    // wl_fixed_from_double: 24.8 fixed point, rounded.
    return float(std::round(value * 256.0) / 256.0);
}

// A colour component rounded to 16 bits, then back to a double.
static double colorComponent(double value)
{
    return std::round(value * 65535.0) / 65535.0;
}

render::GlassParams fishuiGlass()
{
    render::GlassParams glass;
    glass.enabled = true;
    glass.blurSigma = glassFixed(1.2);
    glass.bevel = glassFixed(14);
    glass.depth = glassFixed(16);
    glass.ior = glassFixed(1.7);
    glass.profile = glassFixed(2.5);
    glass.displacement = glassFixed(36);
    glass.chroma = glassFixed(0.05);
    glass.lightAngle = glassFixed(50);
    glass.specularIntensity = 0;
    glass.shininess = glassFixed(42);
    glass.sheen = 0;
    glass.ambientOcclusion = 0;
    glass.ambientOcclusionRadius = glassFixed(4);
    glass.saturation = glassFixed(1.0);
    glass.rim = 0;
    glass.tintRed = glassFixed(1);
    glass.tintGreen = glassFixed(1);
    glass.tintBlue = glassFixed(1);
    glass.tintAlpha = glassFixed(colorComponent(0.12));
    return glass;
}

render::GlassParams popupGlass(double red, double green, double blue, double alpha)
{
    render::GlassParams glass = fishuiGlass();
    glass.blurSigma = glassFixed(6.0);
    glass.displacement = glassFixed(20.0);
    glass.chroma = glassFixed(0.03);
    glass.saturation = glassFixed(1.2);
    glass.tintRed = glassFixed(colorComponent(red));
    glass.tintGreen = glassFixed(colorComponent(green));
    glass.tintBlue = glassFixed(colorComponent(blue));
    glass.tintAlpha = glassFixed(colorComponent(alpha));
    return glass;
}

namespace {

// The dock's GlassTint slider: 0 is More Clear, 1 More Tinted, 0.5 the
// default. The same curve both of the dock's surfaces use.
constexpr double kPace[] = {0.000, 0.048, 0.116, 0.174, 0.249, 0.314, 0.361,
                            0.398, 0.435, 0.469, 0.500, 0.587, 0.630, 0.666,
                            0.701, 0.739, 0.781, 0.827, 0.879, 0.931, 1.000};

double glassAmount(double tint)
{
    const int last = int(std::size(kPace)) - 1;
    const double x = std::clamp(tint, 0.0, 1.0) * last;
    const int i = std::min(int(std::floor(x)), last - 1);
    return kPace[i] + (x - i) * (kPace[i + 1] - kPace[i]);
}

// A monotone cubic through the More Clear, default and More Tinted values.
double glassBlend(double amount, double clearValue, double defaultValue, double tintedValue)
{
    const double d0 = 2.0 * (defaultValue - clearValue);
    const double d1 = 2.0 * (tintedValue - defaultValue);
    const double middle = d0 * d1 > 0 ? 2.0 * d0 * d1 / (d0 + d1) : 0.0;
    const bool upper = amount > 0.5;
    const double t = upper ? 2.0 * amount - 1.0 : 2.0 * amount;
    const double y0 = upper ? defaultValue : clearValue;
    const double y1 = upper ? tintedValue : defaultValue;
    const double m0 = 0.5 * (upper ? middle : d0);
    const double m1 = 0.5 * (upper ? d1 : middle);
    const double t2 = t * t;
    const double t3 = t2 * t;
    return (2.0 * t3 - 3.0 * t2 + 1.0) * y0 + (t3 - 2.0 * t2 + t) * m0
            + (3.0 * t2 - 2.0 * t3) * y1 + (t3 - t2) * m1;
}

// A glass component rounded to 16 bits.
double glassComponent(double value)
{
    return glassFixed(std::round(std::clamp(value, 0.0, 1.0) * 65535.0) / 65535.0);
}

} // namespace

render::GlassParams dockGlass(double tint, bool dark)
{
    const double amount = glassAmount(tint);
    const auto blend = [amount](double clear, double middle, double tinted) {
        return glassBlend(amount, clear, middle, tinted);
    };
    render::GlassParams glass = fishuiGlass();
    glass.blurSigma = glassFixed(blend(0.6, 1.0, 8.0));
    glass.displacement = glassFixed(blend(36.0, 36.0, 0.0));
    // A colour split along the lip reads as a rainbow fringe next to the rim.
    glass.chroma = 0;
    glass.saturation = glassFixed(blend(1.4, 1.3, 1.0));
    glass.rim = glassFixed(1.0);
    // A grey tint as premultiplied value and alpha, blended apart.
    const double alpha = dark ? blend(0.12, 0.29, 0.50) : blend(0.16, 0.25, 0.53);
    const double value = (dark ? blend(0.046, 0.110, 0.190) : blend(0.060, 0.150, 0.530)) / alpha;
    glass.tintRed = glass.tintGreen = glass.tintBlue = glassComponent(value);
    glass.tintAlpha = glassComponent(alpha);
    return glass;
}

render::GlassParams taskbarGlass(double blur, double tint, bool dark)
{
    const double amount = glassAmount(tint);
    const auto blend = [amount](double clear, double middle, double tinted) {
        return glassBlend(amount, clear, middle, tinted);
    };
    render::GlassParams glass = fishuiGlass();
    // The glass blur kernel is 30 device pixels wide; a larger sigma truncates.
    glass.blurSigma = glassFixed(6.0 + 20.0 * std::clamp(blur, 0.0, 1.0));
    glass.displacement = glassFixed(0);
    glass.chroma = 0;
    glass.saturation = glassFixed(blend(1.4, 1.3, 1.0));
    glass.rim = glassFixed(1.0);
    const double alpha = dark ? blend(0.12, 0.29, 0.50) : blend(0.16, 0.25, 0.53);
    const double value = (dark ? blend(0.046, 0.110, 0.190) : blend(0.060, 0.150, 0.530)) / alpha;
    glass.tintRed = glass.tintGreen = glass.tintBlue = glassComponent(value);
    glass.tintAlpha = glassComponent(alpha);
    return glass;
}

} // namespace Lingmo::Shell
