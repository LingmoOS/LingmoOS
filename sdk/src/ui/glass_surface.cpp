// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/glass_surface.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkM44.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"
#include "include/core/SkTileMode.h"
#include "include/effects/SkRuntimeEffect.h"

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

// The tint over the refracted backdrop. It is not the surface colour — the
// surface is what is behind it. This only has to hold the text off the
// content: light mode darkens by ten levels, dark mode lightens by fourteen.
// The same tint feeds the shader's uTint, mixed under the highlights the way
// the compositor requires.
Color veil(const Theme& theme, const GlassSurfaceState& state)
{
    Color tint = theme.darkMode ? Color{255, 255, 255, 30} : Color{0, 0, 0, 34};
    if (state.pressed)
        tint = theme.darkMode ? Color{255, 255, 255, 6} : Color{0, 0, 0, 26};
    else if (state.hover > 0)
        tint = mix(tint, theme.darkMode ? Color{255, 255, 255, 22} : Color{0, 0, 0, 4},
                   state.hover);
    if (!state.enabled)
        tint = tint.withAlpha(tint.a / 255.0 * 0.5);
    return tint;
}

// The physical glass of a control, the same optics the compositor's
// glass_fragment_shader draws for a whole window, sampled against this window's
// own backdrop (Window::Backdrop). A superellipse surface is refracted through
// an IOR, split into red and blue by the chroma, tinted, then lit by a
// normal-driven specular, sheen and rim. The edge is the rim's own normals —
// the top and bottom catch the light, the sides shade — never a fixed gradient.
// Unlike the compositor, which blurs its backdrop in a pass before this one,
// the control layer has no separate blur pass; the 4-tap sampling widens over
// the lip to keep the refraction from aliasing, and that is its only softening.
//
// `p` is the output pixel, relative to the surface's top-left, in device
// pixels. The source is the whole-window backdrop image, in its own pixels.
static const char* const kGlassShader = R"(
uniform shader source;
uniform float2 uOrigin;
uniform float2 uSize;
uniform float2 uBackdropSize;
// The colour a glass surface reads where the window leaves its pixels
// transparent: the compositor's glass is not in the backdrop image, so there
// is nothing behind the control to refract.
uniform float3 uSurface;
uniform float uRadius;
uniform float uBevel;
uniform float uDepth;
uniform float uEta;
uniform float uProfile;
uniform float uDisplacement;
uniform float uChroma;
uniform float3 uLight;
uniform float3 uSpecular;
uniform float2 uAmbient;
uniform float uSaturation;
uniform float2 uRim;
uniform float4 uTint;
uniform float uContinuous;

float2 cornerExtent(float2 radius, float2 halfSize) {
    // One limit for both axes: clamping each separately lets a short surface
    // take a wider corner than its height, and the shape warps at the corners.
    float limit = min(halfSize.x, halfSize.y);
    float r = clamp(radius.x * (uContinuous < 0.5 ? 1.0 : 1.5), 0.0, limit);
    return float2(r);
}

float2 cornerNormal(float2 q, float2 r) {
    if (uContinuous < 0.5) return normalize(q / r);
    return normalize(q * q / r);
}

float roundedDistance(float2 p, float4 bounds, float2 radius) {
    float2 halfSize = bounds.zw * 0.5;
    float2 r = cornerExtent(radius, halfSize);
    float2 edge = abs(p - bounds.xy - halfSize) - halfSize;
    float2 d = edge + r;
    if (min(r.x, r.y) <= 0.0 || min(d.x, d.y) <= 0.0) return max(edge.x, edge.y);
    float2 q = d / r;
    if (uContinuous < 0.5) {
        float l = length(q);
        return (l - 1.0) * l / length(q / r);
    }
    float l = pow(dot(q * q, q), 1.0 / 3.0);
    return (l - 1.0) * l * l / length(q * q / r);
}

float roundRect(float2 p, float2 halfSize, float r) {
    return roundedDistance(p, float4(-halfSize, halfSize * 2.0), float2(r));
}

float height(float sd, float band) {
    float t = clamp(-sd / band, 0.0, 1.0);
    float n = max(uProfile, 1.01);
    return pow(max(1.0 - pow(1.0 - t, n), 0.0), 1.0 / n) * uDepth;
}

float2 outwardAt(float2 p, float2 halfSize, float r) {
    float2 radius = cornerExtent(float2(r), halfSize);
    float2 edge = abs(p) - halfSize;
    float2 q = edge + radius;
    if (min(radius.x, radius.y) <= 0.0 || min(q.x, q.y) <= 0.0)
        return edge.x > edge.y ? float2(sign(p.x), 0.0) : float2(0.0, sign(p.y));
    return sign(p) * cornerNormal(q / radius, radius);
}

float3 normalAt(float2 p, float2 halfSize, float r, float band) {
    float2 outward = outwardAt(p, halfSize, r);
    float slope = height(roundRect(p + outward, halfSize, r), band)
                - height(roundRect(p, halfSize, r), band);
    float limit = uDepth / max(band * 0.7, 1.0);
    return normalize(float3(-outward * clamp(slope, -limit, limit), 1.0));
}

float2 insideLens(float2 p, float2 halfSize, float r) {
    float sd = roundRect(p, halfSize, r);
    return sd > 0.0 ? p - outwardAt(p, halfSize, r) * (sd + 0.5) : p;
}

float2 lensOffset(float2 p, float2 halfSize, float r, float band) {
    p = insideLens(p, halfSize, r);
    float3 ray = refract(float3(0.0, 0.0, -1.0), normalAt(p, halfSize, r, band), uEta);
    if (length(ray) < 0.0001) return float2(0.0);
    return ray.xy / max(-ray.z, 0.45) * uDisplacement;
}

float3 src(float2 px) {
    float2 uv = clamp(px, float2(1.2), uBackdropSize - 1.2) / uBackdropSize;
    float4 s = source.eval(uv * uBackdropSize);
    // The backdrop is premultiplied, so reading its rgb straight darkens every
    // pixel the window did not paint. A translucent window leaves its body
    // transparent on purpose and shows the compositor's glass there, which this
    // image does not contain: at alpha zero the control would be drawn black.
    // Unpremultiply what is there, and stand in the window surface where there
    // is nothing.
    float3 straight = s.rgb / max(s.a, 0.004);
    return mix(uSurface, straight, smoothstep(0.0, 0.008, s.a));
}

float3 refractedAt(float2 c, float2 off, float2 halfSize, float r, float band, float2 texel) {
    float2 bend = lensOffset(c + off, halfSize, r, band);
    float reach = min(uSize.x, uSize.y) * 0.35;
    if (length(bend) > reach) bend = normalize(bend) * reach;
    float2 samplePx = uOrigin + halfSize + c + off * texel;
    float3 color;
    color.r = src(samplePx + bend * (1.0 + uChroma)).r;
    color.g = src(samplePx + bend).g;
    color.b = src(samplePx + bend * (1.0 - uChroma)).b;
    return color;
}

half4 main(float2 p) {
    float2 halfSize = uSize * 0.5;
    // p is the canvas position; the surface-local point is measured from the
    // quad's own origin, which is why uOrigin is subtracted here as well as in
    // the sampling below.
    float2 c = p - uOrigin - halfSize;
    float r = clamp(uRadius, 0.0, min(halfSize.x, halfSize.y));
    float sd = roundRect(c, halfSize, r);
    float band = clamp(uBevel > 0.0 ? uBevel : r, 1.0, min(halfSize.x, halfSize.y));

    float2 texel = float2(mix(0.75, 2.5, clamp(1.0 + sd / band, 0.0, 1.0)));
    float3 refracted = 0.25 * (
        refractedAt(c, float2(0.375, -0.125), halfSize, r, band, texel) +
        refractedAt(c, float2(0.125, 0.375), halfSize, r, band, texel) +
        refractedAt(c, float2(-0.375, 0.125), halfSize, r, band, texel) +
        refractedAt(c, float2(-0.125, -0.375), halfSize, r, band, texel));

    float luma = dot(refracted, float3(0.2126, 0.7152, 0.0722));
    refracted = max(mix(float3(luma), refracted, uSaturation), 0.0);
    float3 color = mix(refracted, uTint.rgb, uTint.a);

    float occluded = 1.0 - smoothstep(0.0, max(uAmbient.y, 0.001), -sd);
    color *= 1.0 - occluded * uAmbient.x;

    float3 normal = normalAt(insideLens(c, halfSize, r), halfSize, r, band);
    float3 reflected = reflect(-uLight, normal);
    float specular = pow(max(reflected.z, 0.0), max(uSpecular.y, 1.0)) * uSpecular.x;
    float sheen = pow(max(dot(normal, uLight), 0.0), 1.65) * uSpecular.z;
    float3 lit = float3(specular + sheen);
    color = color + lit - color * lit;
    float peak = max(color.r, max(color.g, color.b));
    if (peak > 1.0) color /= peak;

    if (uRim.x > 0.0) {
        float2 outward = outwardAt(insideLens(c, halfSize, r), halfSize, r);
        float litEdge = abs(outward.y) * mix(1.0, 0.35, 0.5 + 0.5 * outward.y);
        float inset = -sd;
        float litWidth = max(0.75 * uRim.y, 1.0);
        float shadeWidth = max(0.5 * uRim.y, 1.0);
        float litStart = shadeWidth;
        float hairline = clamp(min(inset + 0.5, litStart + litWidth) - max(inset - 0.5, litStart), 0.0, 1.0);
        float glow = exp(-max(inset - litStart - litWidth, 0.0) / (1.7 * uRim.y))
                   * clamp(inset + 0.5 - litStart, 0.0, 1.0);
        float headroom = 1.0 - smoothstep(0.88, 1.0, dot(color, float3(0.2126, 0.7152, 0.0722)));
        color += uRim.x * litEdge * headroom * 0.075 * glow;
        color = 1.0 - (1.0 - color) * (1.0 - uRim.x * litEdge * 0.43 * hairline);
        float shade = (0.3 + 0.7 * outward.x * outward.x) * (1.0 - smoothstep(shadeWidth - 0.5, shadeWidth + 0.5, inset));
        color = mix(color, color * (1.0 - 0.1 * uRim.x) - 0.05 * uRim.x, shade);
        color = clamp(color, 0.0, 1.0);
    }

    // The clip and this distance agree only to within a pixel, so the shader
    // carries the edge itself: its own coverage antialiases the rounding and
    // no sliver of the quad is left unpainted at a corner.
    float coverage = clamp(0.5 - sd, 0.0, 1.0);
    return half4(color * coverage, coverage);
}
)";

// The edge of a raised solid plate, the same normal-driven rim the glass uses,
// without the refraction: a fill colour and the light along the normals — top
// and bottom lit, sides shading. No fixed gradient.
static const char* const kPlateShader = R"(
uniform float2 uSize;
uniform float2 uOrigin;
uniform float uRadius;
uniform float uContinuous;
uniform float2 uRim;
uniform float4 uFill;

float2 cornerExtent(float2 radius, float2 halfSize) {
    // One limit for both axes: clamping each separately lets a short surface
    // take a wider corner than its height, and the shape warps at the corners.
    float limit = min(halfSize.x, halfSize.y);
    float r = clamp(radius.x * (uContinuous < 0.5 ? 1.0 : 1.5), 0.0, limit);
    return float2(r);
}

float2 cornerNormal(float2 q, float2 r) {
    if (uContinuous < 0.5) return normalize(q / r);
    return normalize(q * q / r);
}

float roundedDistance(float2 p, float4 bounds, float2 radius) {
    float2 halfSize = bounds.zw * 0.5;
    float2 r = cornerExtent(radius, halfSize);
    float2 edge = abs(p - bounds.xy - halfSize) - halfSize;
    float2 d = edge + r;
    if (min(r.x, r.y) <= 0.0 || min(d.x, d.y) <= 0.0) return max(edge.x, edge.y);
    float2 q = d / r;
    if (uContinuous < 0.5) {
        float l = length(q);
        return (l - 1.0) * l / length(q / r);
    }
    float l = pow(dot(q * q, q), 1.0 / 3.0);
    return (l - 1.0) * l * l / length(q * q / r);
}

float roundRect(float2 p, float2 halfSize, float r) {
    return roundedDistance(p, float4(-halfSize, halfSize * 2.0), float2(r));
}

float2 outwardAt(float2 p, float2 halfSize, float r) {
    float2 radius = cornerExtent(float2(r), halfSize);
    float2 edge = abs(p) - halfSize;
    float2 q = edge + radius;
    if (min(radius.x, radius.y) <= 0.0 || min(q.x, q.y) <= 0.0)
        return edge.x > edge.y ? float2(sign(p.x), 0.0) : float2(0.0, sign(p.y));
    return sign(p) * cornerNormal(q / radius, radius);
}

float2 insideLens(float2 p, float2 halfSize, float r) {
    float sd = roundRect(p, halfSize, r);
    return sd > 0.0 ? p - outwardAt(p, halfSize, r) * (sd + 0.5) : p;
}

half4 main(float2 p) {
    float2 halfSize = uSize * 0.5;
    float2 c = p - uOrigin - halfSize;
    float r = clamp(uRadius, 0.0, min(halfSize.x, halfSize.y));
    float sd = roundRect(c, halfSize, r);
    float3 color = uFill.rgb;
    if (uRim.x > 0.0) {
        float2 outward = outwardAt(insideLens(c, halfSize, r), halfSize, r);
        float litEdge = abs(outward.y) * mix(1.0, 0.35, 0.5 + 0.5 * outward.y);
        float inset = -sd;
        float litWidth = max(0.75 * uRim.y, 1.0);
        float shadeWidth = max(0.5 * uRim.y, 1.0);
        float litStart = shadeWidth;
        float hairline = clamp(min(inset + 0.5, litStart + litWidth) - max(inset - 0.5, litStart), 0.0, 1.0);
        float glow = exp(-max(inset - litStart - litWidth, 0.0) / (1.7 * uRim.y))
                   * clamp(inset + 0.5 - litStart, 0.0, 1.0);
        float headroom = 1.0 - smoothstep(0.88, 1.0, dot(color, float3(0.2126, 0.7152, 0.0722)));
        color += uRim.x * litEdge * headroom * 0.075 * glow;
        color = 1.0 - (1.0 - color) * (1.0 - uRim.x * litEdge * 0.43 * hairline);
        float shade = (0.3 + 0.7 * outward.x * outward.x) * (1.0 - smoothstep(shadeWidth - 0.5, shadeWidth + 0.5, inset));
        color = mix(color, color * (1.0 - 0.1 * uRim.x) - 0.05 * uRim.x, shade);
        color = clamp(color, 0.0, 1.0);
    }
    // Skia reads a runtime shader's colour as premultiplied, so the body has
    // to be scaled by its own alpha before it leaves: returned straight, a
    // white plate at 18% alpha would come out as solid white, not a translucent
    // fill.
    float coverage = clamp(0.5 - sd, 0.0, 1.0) * uFill.a;
    return half4(color * coverage, coverage);
}
)";

sk_sp<SkRuntimeEffect> glassEffect()
{
    static const sk_sp<SkRuntimeEffect> effect = [] {
        SkRuntimeEffect::Result result = SkRuntimeEffect::MakeForShader(SkString(kGlassShader));
        if (!result.effect)
            fprintf(stderr, "lingmo-sdk: glass: %s\n", result.errorText.c_str());
        return result.effect;
    }();
    return effect;
}

sk_sp<SkRuntimeEffect> plateEffect()
{
    static const sk_sp<SkRuntimeEffect> effect = [] {
        SkRuntimeEffect::Result result = SkRuntimeEffect::MakeForShader(SkString(kPlateShader));
        if (!result.effect)
            fprintf(stderr, "lingmo-sdk: plate: %s\n", result.errorText.c_str());
        return result.effect;
    }();
    return effect;
}

// Draws the refracted, tinted, lit glass; false when the backdrop or the
// shader is unavailable, so the caller falls back to a solid fill.
bool paintRefractedGlass(Painter& painter, const RectF& bounds, double radius, Corners corners,
                         const GlassSurfaceMaterial& material, Color tint)
{
    const SkImage* image = painter.backdrop();
    sk_sp<SkRuntimeEffect> effect = glassEffect();
    if (!image || !effect)
        return false;

    const double scale = painter.scale();
    const Rect dst = painter.deviceRect(bounds);
    if (dst.width <= 0 || dst.height <= 0)
        return false;

    sk_sp<SkShader> source = image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                                               SkSamplingOptions(SkFilterMode::kLinear));
    if (!source)
        return false;

    SkRuntimeShaderBuilder builder(effect);
    builder.child("source") = std::move(source);
    builder.uniform("uOrigin") = SkV2{SkScalar(dst.x), SkScalar(dst.y)};
    builder.uniform("uSize") = SkV2{SkScalar(dst.width), SkScalar(dst.height)};
    builder.uniform("uBackdropSize") = SkV2{SkScalar(image->width()), SkScalar(image->height())};
    const Color surface = Theme::current().background;
    builder.uniform("uSurface") = SkV3{SkScalar(surface.r / 255.0), SkScalar(surface.g / 255.0),
                                       SkScalar(surface.b / 255.0)};
    builder.uniform("uRadius") = SkScalar(radius * scale);
    builder.uniform("uBevel") = SkScalar(std::max(material.bevel, 0.0) * scale);
    builder.uniform("uDepth") = SkScalar(std::max(material.depth, 0.0) * scale);
    builder.uniform("uEta") = SkScalar(1.0 / std::max(material.ior, 1.001));
    builder.uniform("uProfile") = SkScalar(std::max(material.profile, 1.01));
    builder.uniform("uDisplacement") = SkScalar(material.displacement * scale);
    builder.uniform("uChroma") = SkScalar(std::clamp(material.chroma, 0.0, 1.0));
    const double angle = material.lightAngle * std::numbers::pi / 180.0;
    const double lx = std::cos(angle);
    const double ly = std::sin(angle);
    constexpr double kLightZ = 0.38;
    const double length = std::sqrt(lx * lx + ly * ly + kLightZ * kLightZ);
    builder.uniform("uLight") = SkV3{SkScalar(lx / length), SkScalar(ly / length),
                                     SkScalar(kLightZ / length)};
    builder.uniform("uSpecular") = SkV3{SkScalar(std::max(material.specularIntensity, 0.0)),
                                        SkScalar(std::max(material.shininess, 1.0)),
                                        SkScalar(std::max(material.sheen, 0.0))};
    builder.uniform("uAmbient") =
        SkV2{SkScalar(std::clamp(material.ambientOcclusion, 0.0, 1.0)),
             SkScalar(std::max(material.ambientOcclusionRadius, 0.001) * scale)};
    builder.uniform("uSaturation") = SkScalar(std::max(material.saturation, 0.0));
    builder.uniform("uRim") = SkV2{SkScalar(std::clamp(material.rim, 0.0, 1.0)),
                                   SkScalar(std::max(1.0, scale))};
    builder.uniform("uTint") = SkV4{SkScalar(tint.r / 255.0), SkScalar(tint.g / 255.0),
                                    SkScalar(tint.b / 255.0), SkScalar(tint.a / 255.0)};
    builder.uniform("uContinuous") = corners == Corners::Continuous ? 1.0f : 0.0f;

    sk_sp<SkShader> shader = builder.makeShader();
    if (!shader)
        return false;

    // The shader's own coverage antialiases the rounding; clipping as well
    // would cut it twice and leave a sliver at the corners.
    painter.save();
    SkPaint paint;
    paint.setShader(std::move(shader));
    paint.setAlphaf(SkScalar(painter.opacity()));
    paint.setAntiAlias(true);
    painter.canvas()->drawRect(SkRect::MakeXYWH(SkScalar(dst.x), SkScalar(dst.y),
                                                SkScalar(dst.width), SkScalar(dst.height)),
                               paint);
    painter.restore();
    return true;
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
                                Color{0, 0, 0, uint8_t(theme.darkMode ? 70 : 22)}, {0, 2}, corners);

    // The edge is the rim's own normals — no fixed gradient. A focused surface
    // hands the edge to the accent ring instead, so the rim steps down there.
    GlassSurfaceMaterial material;
    if (state.accent)
        material.rim = 0;

    const bool refracted = paintRefractedGlass(painter, bounds, radius, corners, material, tint);
    if (!refracted) {
        // Without the window's backdrop, or where the shader cannot run, the
        // surface is an approximation: the fallback colour under the tint.
        Color fill = fallback;
        if (!state.enabled)
            fill = fill.withAlpha(fill.a / 255.0 * 0.28);
        painter.fillRoundedRect(bounds, radius, fill, corners);
        painter.fillRoundedRect(bounds, radius, tint, corners);
    }

    if (state.accent) {
        // Focus or an open popup: the accent is the edge, and the light would
        // only double it.
        const RectF rim = bounds.adjusted(0.5, 0.5, -0.5, -0.5);
        painter.strokeRoundedRect(rim, std::max(0.0, radius - 0.5), *state.accent,
                                  painter.borderWidth(1), corners);
    }
}

void paintLitPlate(Painter& painter, const RectF& bounds, double radius, Corners corners,
                   Color fill, double rimIntensity)
{
    if (fill.a == 0)
        return;

    sk_sp<SkRuntimeEffect> effect = plateEffect();
    if (effect) {
        const double scale = painter.scale();
        const Rect dst = painter.deviceRect(bounds);
        if (dst.width > 0 && dst.height > 0) {
            SkRuntimeShaderBuilder builder(effect);
            builder.uniform("uSize") = SkV2{SkScalar(dst.width), SkScalar(dst.height)};
            builder.uniform("uOrigin") = SkV2{SkScalar(dst.x), SkScalar(dst.y)};
            builder.uniform("uRadius") = SkScalar(radius * scale);
            builder.uniform("uContinuous") = corners == Corners::Continuous ? 1.0f : 0.0f;
            builder.uniform("uRim") = SkV2{SkScalar(std::clamp(rimIntensity, 0.0, 1.0)),
                                           SkScalar(std::max(1.0, scale))};
            builder.uniform("uFill") = SkV4{SkScalar(fill.r / 255.0), SkScalar(fill.g / 255.0),
                                            SkScalar(fill.b / 255.0), SkScalar(fill.a / 255.0)};
            sk_sp<SkShader> shader = builder.makeShader();
            if (shader) {
                painter.save();
                SkPaint paint;
                paint.setShader(std::move(shader));
                paint.setAlphaf(SkScalar(painter.opacity()));
                paint.setAntiAlias(true);
                painter.canvas()->drawRect(
                    SkRect::MakeXYWH(SkScalar(dst.x), SkScalar(dst.y), SkScalar(dst.width),
                                     SkScalar(dst.height)),
                    paint);
                painter.restore();
                return;
            }
        }
    }

    // Where the shader cannot run the plate is a flat fill, as the glass falls
    // back to a solid colour.
    painter.fillRoundedRect(bounds, radius, fill, corners);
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
