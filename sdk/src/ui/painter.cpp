// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/painter.h"
#include "ui/path_private.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <list>
#include <utility>

#include "include/core/SkBlurTypes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkImageFilters.h"

#include "ui/icon_loader.h"
#include "ui/image.h"
#include "ui/smooth_rectangle.h"
#include "ui/rounded_path.h"
#include "ui/rounded_shape.h"
#include "ui/theme.h"

namespace Lingmo::ui {

static SkRect toSkRect(const Rect& rect)
{
    return SkRect::MakeXYWH(rect.x, rect.y, rect.width, rect.height);
}

static SkPaint makePaint(Color color, double opacity, bool antialias)
{
    SkPaint paint;
    paint.setColor(color.withAlpha(color.a / 255.0 * opacity).argb());
    paint.setAntiAlias(antialias);
    return paint;
}

Painter::Painter(SkCanvas* canvas, double scale)
    : m_canvas(canvas)
    , m_scale(scale)
{
}

void Painter::save()
{
    m_saved.push_back({m_offset, m_opacity});
    m_canvas->save();
}

void Painter::restore()
{
    m_offset = m_saved.back().offset;
    m_opacity = m_saved.back().opacity;
    m_saved.pop_back();
    m_canvas->restore();
}

void Painter::clip(const RectF& rect)
{
    m_canvas->clipRect(toSkRect(deviceRect(rect)));
}

RectF Painter::clipBounds() const
{
    // The painter draws in device pixels whatever matrix the canvas has.
    const SkIRect device = m_canvas->getDeviceClipBounds();
    return {device.left() / m_scale - m_offset.x, device.top() / m_scale - m_offset.y, device.width() / m_scale,
            device.height() / m_scale};
}

void Painter::clipRoundedRect(const RectF& rect, double radius, Corners corners)
{
    const SkRect device = toSkRect(snappedRect(rect));
    const SkScalar r = SkScalar(radius * m_scale);
    if (corners == Corners::Continuous)
        m_canvas->clipPath(roundedRectPath(device, r, true), true);
    else
        m_canvas->clipRRect(SkRRect::MakeRectXY(device, r, r), true);
}

void Painter::translate(PointF offset)
{
    m_offset.x += offset.x;
    m_offset.y += offset.y;
}

void Painter::rotate(double degrees, PointF centre)
{
    m_canvas->rotate(SkScalar(degrees), SkScalar((m_offset.x + centre.x) * m_scale),
                     SkScalar((m_offset.y + centre.y) * m_scale));
}

// Where a GPU rasterises a plain rectangle: a pixel is covered when
// its centre is, so an edge on a pixel centre goes to the lower side.
int Painter::toDevice(double logical) const
{
    return int(std::ceil(logical * m_scale - 0.5));
}

Rect Painter::deviceRect(const RectF& rect) const
{
    const int left = toDevice(m_offset.x + rect.x);
    const int top = toDevice(m_offset.y + rect.y);
    const int right = toDevice(m_offset.x + rect.right());
    const int bottom = toDevice(m_offset.y + rect.bottom());
    return {left, top, right - left, bottom - top};
}

int Painter::borderWidth(double logical) const
{
    return std::max(1, int(std::lround(logical * m_scale)));
}

void Painter::fillRect(const RectF& rect, Color color)
{
    m_canvas->drawRect(toSkRect(deviceRect(rect)), makePaint(color, m_opacity, false));
}

Corners themeCorners()
{
    return Theme::current().continuousCorners ? Corners::Continuous : Corners::Circular;
}

Rect Painter::snappedRect(const RectF& rect) const
{
    constexpr double kSlack = 1e-4;
    const auto snapped = [this](double begin, double extent) {
        return std::pair{int(std::ceil(begin * m_scale - kSlack)),
                         std::max(int(std::floor(extent * m_scale + kSlack)), 1)};
    };
    const auto [x, width] = snapped(m_offset.x + rect.x, rect.width);
    const auto [y, height] = snapped(m_offset.y + rect.y, rect.height);
    return {x, y, width, height};
}

static SkColor4f premultiplied(Color color, double opacity)
{
    const float a = float(color.a / 255.0 * opacity);
    return {float(color.r / 255.0) * a, float(color.g / 255.0) * a, float(color.b / 255.0) * a, a};
}

void Painter::drawRoundedRect(const RectF& rect, const RoundedShape& shape, Color fill, double borderWidth,
                              Color border)
{
    const bool paintsFill = fill.a > 0;
    const bool paintsBorder = borderWidth > 0 && border.a > 0;
    if (rect.width <= 0 || rect.height <= 0 || (!paintsFill && !paintsBorder))
        return;

    // The shape snaps, so a ring around a field lands where the field does;
    // the inset and the border are whole pixels.
    const double inset = std::round(shape.inset * m_scale);
    const double borderPixels = borderWidth > 0 ? std::max(std::round(borderWidth * m_scale), 1.0) : 0;
    const Rect snapped = snappedRect({rect.x - shape.inset, rect.y - shape.inset, rect.width + 2 * shape.inset,
                                      rect.height + 2 * shape.inset});
    const SkIRect quad = SkIRect::MakeXYWH(snapped.x, snapped.y, snapped.width, snapped.height)
                                 .makeInset(int(inset), int(inset));
    drawRoundedShape(m_canvas, {quad, float(std::max(shape.radius, 0.0) * m_scale), float(inset), float(borderPixels),
                                shape.corners == Corners::Continuous, premultiplied(fill, m_opacity),
                                premultiplied(paintsBorder ? border : Color{0, 0, 0, 0}, m_opacity)});
}

void Painter::fillRoundedRect(const RectF& rect, double radius, Color color, Corners corners)
{
    drawRoundedRect(rect, {radius, 0, corners}, color);
}

void Painter::fillDeviceRoundedRect(const Rect& rect, double radiusPx, Color color)
{
    const SkScalar r = SkScalar(radiusPx);
    m_canvas->drawRRect(SkRRect::MakeRectXY(toSkRect(rect), r, r), makePaint(color, m_opacity, true));
}

void Painter::strokeRoundedRect(const RectF& rect, double radius, Color color, int widthPx, Corners corners)
{
    drawRoundedRect(rect, {radius, 0, corners}, Color{0, 0, 0, 0}, widthPx / m_scale, color);
}

void Painter::strokeLitRim(const RectF& rect, double radius, Color top, Color bottom, double width)
{
    const double r = std::max(0.0, std::min({radius, rect.width / 2, rect.height / 2}));
    const double x = rect.x;
    const double y = rect.y;
    const double w = rect.width;
    const double h = rect.height;

    // One stroke round the whole shape, not two arcs with ends: the light has a
    // direction, and a direction that stops is a cap — a dot on the side where
    // the top edge runs out. Drawn as a gradient, the light gives itself up as
    // it goes down the sides and the bottom's shade rises to meet it, so there
    // is no place on the edge where anything begins or ends.
    Path rim;
    rim.moveTo({x + r, y});
    rim.lineTo({x + w - r, y});
    if (r > 0) {
        rim.arcTo({x + w - 2 * r, y, 2 * r, 2 * r}, 90, -90);
        rim.lineTo({x + w, y + h - r});
        rim.arcTo({x + w - 2 * r, y + h - 2 * r, 2 * r, 2 * r}, 0, -90);
        rim.lineTo({x + r, y + h});
        rim.arcTo({x, y + h - 2 * r, 2 * r, 2 * r}, 270, -90);
        rim.lineTo({x, y + r});
        rim.arcTo({x, y, 2 * r, 2 * r}, 180, -90);
    } else {
        rim.lineTo({x + w, y + h});
        rim.lineTo({x, y + h});
    }
    rim.close();

    // The top edge and the turns under it keep the light, the sides have given
    // it up by a little past halfway, and the shade takes the bottom quarter.
    const Color none = top.withAlpha(0.0);
    const LinearGradient light{{x, y}, {x, y + h},
                               {{0.0, top}, {0.18, top}, {0.55, none},
                                {0.70, bottom.withAlpha(0.0)}, {1.0, bottom}}};
    strokePath(rim, light, width, LineCap::Round);
}

static sk_sp<SkShader> makeShader(const LinearGradient& gradient, PointF offset, double scale, double opacity)
{
    std::vector<SkColor4f> colors;
    std::vector<float> positions;
    for (const GradientStop& stop : gradient.stops) {
        SkColor4f color = SkColor4f::FromColor(stop.color.argb());
        color.fA *= float(opacity);
        colors.push_back(color);
        positions.push_back(float(stop.position));
    }
    const SkPoint points[2] = {
        {SkScalar((offset.x + gradient.start.x) * scale), SkScalar((offset.y + gradient.start.y) * scale)},
        {SkScalar((offset.x + gradient.end.x) * scale), SkScalar((offset.y + gradient.end.y) * scale)},
    };
    const SkGradient::Colors spec(SkSpan<const SkColor4f>(colors), SkSpan<const float>(positions), SkTileMode::kClamp);
    return SkShaders::LinearGradient(points, SkGradient(spec, SkGradient::Interpolation()));
}

void Painter::fillRoundedRect(const RectF& rect, double radius, const LinearGradient& gradient, Corners corners)
{
    if (gradient.stops.empty())
        return;
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setShader(makeShader(gradient, m_offset, m_scale, m_opacity));
    const SkRect device = toSkRect(snappedRect(rect));
    const SkScalar r = SkScalar(radius * m_scale);
    if (corners == Corners::Continuous)
        m_canvas->drawPath(roundedRectPath(device, r, true), paint);
    else
        m_canvas->drawRRect(SkRRect::MakeRectXY(device, r, r), paint);
}

SkPath Painter::toSkPath(const Path& path) const
{
    return PathAccess::toSkPath(path, m_scale, m_offset);
}

void Painter::fillPath(const Path& path, Color color)
{
    m_canvas->drawPath(toSkPath(path), makePaint(color, m_opacity, true));
}

void Painter::fillPath(const Path& path, const LinearGradient& gradient)
{
    if (gradient.stops.empty())
        return;
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setShader(makeShader(gradient, m_offset, m_scale, m_opacity));
    m_canvas->drawPath(toSkPath(path), paint);
}

void Painter::strokePath(const Path& path, const LinearGradient& gradient, double width, LineCap cap,
                         LineJoin join)
{
    if (gradient.stops.empty())
        return;
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(SkScalar(width * m_scale));
    paint.setStrokeCap(cap == LineCap::Butt   ? SkPaint::kButt_Cap
                       : cap == LineCap::Round ? SkPaint::kRound_Cap
                                               : SkPaint::kSquare_Cap);
    paint.setStrokeJoin(join == LineJoin::Miter   ? SkPaint::kMiter_Join
                        : join == LineJoin::Round ? SkPaint::kRound_Join
                                                  : SkPaint::kBevel_Join);
    paint.setShader(makeShader(gradient, m_offset, m_scale, m_opacity));
    m_canvas->drawPath(toSkPath(path), paint);
}

void Painter::strokePath(const Path& path, Color color, double width, LineCap cap, LineJoin join)
{
    SkPaint paint = makePaint(color, m_opacity, true);
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(SkScalar(width * m_scale));
    switch (cap) {
    case LineCap::Butt:
        paint.setStrokeCap(SkPaint::kButt_Cap);
        break;
    case LineCap::Round:
        paint.setStrokeCap(SkPaint::kRound_Cap);
        break;
    case LineCap::Square:
        paint.setStrokeCap(SkPaint::kSquare_Cap);
        break;
    }
    switch (join) {
    case LineJoin::Miter:
        paint.setStrokeJoin(SkPaint::kMiter_Join);
        break;
    case LineJoin::Round:
        paint.setStrokeJoin(SkPaint::kRound_Join);
        break;
    case LineJoin::Bevel:
        paint.setStrokeJoin(SkPaint::kBevel_Join);
        break;
    }
    m_canvas->drawPath(toSkPath(path), paint);
}

void Painter::drawSvg(const std::string& file, const RectF& rect, std::optional<Color> tint)
{
    const Rect device = deviceRect(rect);
    if (device.width <= 0 || device.height <= 0)
        return;
    const sk_sp<SkImage> image = IconLoader::instance().svg(file, device.width, device.height, tint ? &*tint : nullptr);
    drawImage(image.get(), device.x, device.y);
}

void Painter::drawSmoothRectangle(const RectF& rect, double radius, Color fill, double borderWidth, Color border)
{
    if (rect.width <= 0 || rect.height <= 0)
        return;
    // A radius of half a pixel or less draws square corners.
    if (std::min(std::min(rect.width, rect.height) * 0.4999, radius) > 0.5) {
        drawSmoothRoundedRectangle(m_canvas, {m_offset.x + rect.x, m_offset.y + rect.y, rect.width, rect.height},
                                  radius, m_scale, fill, border.a > 0 ? borderWidth : 0, border, float(m_opacity));
        return;
    }
    const SkRect device = SkRect::MakeXYWH(SkScalar((m_offset.x + rect.x) * m_scale), SkScalar((m_offset.y + rect.y) * m_scale),
                                           SkScalar(rect.width * m_scale), SkScalar(rect.height * m_scale));
    const SkScalar r = SkScalar(std::clamp(radius, 0.0, std::min(rect.width, rect.height) / 2) * m_scale);
    const SkRRect outer = SkRRect::MakeRectXY(device, r, r);
    const SkScalar width = SkScalar(std::max(borderWidth, 0.0) * m_scale);
    if (width <= 0 || border.a == 0) {
        m_canvas->drawRRect(outer, makePaint(fill, m_opacity, true));
        return;
    }
    const SkScalar innerRadius = std::max<SkScalar>(0, r - width);
    const SkRRect inner = SkRRect::MakeRectXY(device.makeInset(width, width), innerRadius, innerRadius);
    if (fill.a > 0)
        m_canvas->drawRRect(inner, makePaint(fill, m_opacity, true));
    m_canvas->drawDRRect(outer, inner, makePaint(border, m_opacity, true));
}

void Painter::fillEllipse(const RectF& rect, Color color)
{
    m_canvas->drawOval(toSkRect(deviceRect(rect)), makePaint(color, m_opacity, true));
}

void Painter::drawBackdrop(const RectF& rect, double radius, double sigma, Corners corners,
                           Color tint)
{
    if (!m_backdrop || rect.width <= 0 || rect.height <= 0)
        return;
    const Rect dst = deviceRect(rect);
    if (dst.width <= 0 || dst.height <= 0)
        return;

    // Sampled one device pixel to one, so the blur's sigma is the only scale
    // the backdrop goes through: the window's pixels are already the frame's.
    const SkRect source = SkRect::MakeXYWH(SkScalar(dst.x), SkScalar(dst.y),
                                           SkScalar(dst.width), SkScalar(dst.height));
    SkPaint paint;
    paint.setAlphaf(float(m_opacity));
    paint.setAntiAlias(true);
    if (sigma > 0) {
        paint.setImageFilter(SkImageFilters::Blur(SkScalar(sigma * m_scale),
                                                  SkScalar(sigma * m_scale), nullptr));
    }
    save();
    clipRoundedRect(rect, radius, corners);
    m_canvas->drawImageRect(m_backdrop, source, toSkRect(dst),
                            SkSamplingOptions(SkFilterMode::kLinear), &paint,
                            SkCanvas::kFast_SrcRectConstraint);
    if (tint.a > 0)
        fillRoundedRect(rect, radius, tint, corners);
    restore();
}

void Painter::drawShadow(const RectF& rect, double radius, double sigma, Color color,
                         PointF offset)
{
    SkPaint paint = makePaint(color, m_opacity, true);
    paint.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, SkScalar(sigma * m_scale)));
    const RectF shifted = {rect.x + offset.x, rect.y + offset.y, rect.width, rect.height};
    const SkScalar r = SkScalar(radius * m_scale);
    m_canvas->drawRRect(SkRRect::MakeRectXY(toSkRect(deviceRect(shifted)), r, r), paint);
}

void Painter::drawOuterShadow(const RectF& rect, double radius, double sigma, Color color,
                              PointF offset, Corners corners)
{
    if (color.a == 0 || rect.width <= 0 || rect.height <= 0)
        return;

    // The shape is subtracted from the clip rather than boxed in by four
    // strips: strips cut on the rect's edges leave the corner notches, which
    // sit outside the rounded surface but inside its box, unshadowed and
    // therefore brighter than their surroundings.
    const SkRect device = toSkRect(snappedRect(rect));
    const SkScalar r = SkScalar(radius * m_scale);

    m_canvas->save();
    if (corners == Corners::Continuous)
        m_canvas->clipPath(roundedRectPath(device, r, true), SkClipOp::kDifference, true);
    else
        m_canvas->clipRRect(SkRRect::MakeRectXY(device, r, r), SkClipOp::kDifference, true);
    drawShadow(rect, radius, sigma, color, offset);
    m_canvas->restore();
}

void Painter::drawHorizontalLine(double x, double y, double width, Color color, int widthPx)
{
    const int left = toDevice(m_offset.x + x);
    const int right = toDevice(m_offset.x + x + width);
    const int top = toDevice(m_offset.y + y);
    m_canvas->drawRect(toSkRect({left, top, right - left, widthPx}), makePaint(color, m_opacity, false));
}

void Painter::drawVerticalLine(double x, double y, double height, Color color, int widthPx)
{
    const int left = toDevice(m_offset.x + x);
    const int top = toDevice(m_offset.y + y);
    const int bottom = toDevice(m_offset.y + y + height);
    m_canvas->drawRect(toSkRect({left, top, widthPx, bottom - top}), makePaint(color, m_opacity, false));
}

void Painter::drawImage(const SkImage* image, const RectF& rect)
{
    if (!image)
        return;
    const Rect device = deviceRect(rect);
    if (device.width <= 0 || device.height <= 0)
        return;
    SkPaint paint;
    paint.setAlphaf(float(m_opacity));
    const bool shrinks = device.width < image->width() || device.height < image->height();
    const SkSamplingOptions sampling = shrinks ? SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear)
                                               : SkSamplingOptions(SkFilterMode::kLinear);
    m_canvas->drawImageRect(image, toSkRect(device), sampling, &paint);
}

// Copies of the Image pixels drawn lately, by where the pixels were: one
// drawn every frame is copied, and uploaded to the GPU, once while its
// pixels stay the same.
static constexpr size_t kImageCopiesBytes = size_t(8) * 1024 * 1024;
static constexpr size_t kImageCopies = 16;

namespace {

struct ImageCopy
{
    const uint32_t* source;
    sk_sp<SkImage> image;
};

} // namespace

static sk_sp<SkImage> imageCopy(const Image& image)
{
    // 0xAARRGGBB words are BGRA bytes on a little-endian machine.
    const size_t rowBytes = size_t(image.width()) * 4;
    const SkPixmap pixels(SkImageInfo::Make(image.width(), image.height(), kBGRA_8888_SkColorType,
                                            kUnpremul_SkAlphaType),
                          image.bits(), rowBytes);
    const size_t bytes = rowBytes * size_t(image.height());
    if (bytes > kImageCopiesBytes)
        return SkImages::RasterFromPixmapCopy(pixels);

    // Most recently drawn first.
    thread_local std::list<ImageCopy> copies;
    for (auto it = copies.begin(); it != copies.end(); ++it) {
        SkPixmap kept;
        if (it->source != image.bits() || it->image->width() != image.width()
            || it->image->height() != image.height() || !it->image->peekPixels(&kept))
            continue;
        bool same = true;
        for (int y = 0; y < image.height() && same; ++y)
            same = std::memcmp(kept.addr32(0, y), pixels.addr32(0, y), rowBytes) == 0;
        if (!same) {
            copies.erase(it);
            break;
        }
        copies.splice(copies.begin(), copies, it);
        return copies.front().image;
    }
    sk_sp<SkImage> copy = SkImages::RasterFromPixmapCopy(pixels);
    if (!copy)
        return nullptr;
    copies.push_front({image.bits(), copy});
    size_t kept = 0;
    size_t count = 0;
    for (auto it = copies.begin(); it != copies.end();) {
        kept += size_t(it->image->width()) * size_t(it->image->height()) * 4;
        if (++count > kImageCopies || kept > kImageCopiesBytes)
            it = copies.erase(it);
        else
            ++it;
    }
    return copy;
}

void Painter::drawImage(const Image& image, const RectF& rect)
{
    if (image.isNull())
        return;
    const sk_sp<SkImage> pixels = imageCopy(image);
    drawImage(pixels.get(), rect);
}

void Painter::drawImage(const SkImage* image, int x, int y)
{
    if (!image)
        return;
    SkPaint paint;
    paint.setAlphaf(float(m_opacity));
    m_canvas->drawImage(image, SkScalar(x), SkScalar(y), SkSamplingOptions(), &paint);
}

void Painter::drawLine(PointF from, PointF to, Color color, double widthPx)
{
    SkPaint paint = makePaint(color, m_opacity, true);
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(SkScalar(widthPx));
    paint.setStrokeCap(SkPaint::kRound_Cap);
    m_canvas->drawLine(SkScalar((m_offset.x + from.x) * m_scale),
                       SkScalar((m_offset.y + from.y) * m_scale),
                       SkScalar((m_offset.x + to.x) * m_scale),
                       SkScalar((m_offset.y + to.y) * m_scale), paint);
}

} // namespace Lingmo::ui
