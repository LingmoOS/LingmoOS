// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/dock/dock_thumbnail_view.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ui/painter.h"

namespace Lingmo::Shell {

namespace {

// The widest the picture is kept before conversion: a 224 px bubble cannot
// show more, and the per-pixel conversion of a 4K grab is not worth it.
constexpr int kMaximumWidth = 512;

// Unpremultiplied 0xAARRGGBB, as Painter::drawImage takes it.
ui::Image toImage(const ui::Bitmap &source)
{
    ui::Bitmap bitmap = source;
    if (bitmap.width() > kMaximumWidth) {
        const double factor = double(kMaximumWidth) / bitmap.width();
        bitmap = bitmap.scaled({kMaximumWidth, std::max(1, int(std::lround(bitmap.height() * factor)))},
                               true);
    }
    const ui::Bitmap rgba = bitmap.converted(ui::Bitmap::Format::Rgba8888Premultiplied);
    ui::Image image(rgba.width(), rgba.height());
    if (image.isNull())
        return image;
    for (int y = 0; y < rgba.height(); ++y) {
        const uint8_t *line = rgba.constScanLine(y);
        uint32_t *out = image.bits() + size_t(y) * rgba.width();
        for (int x = 0; x < rgba.width(); ++x) {
            const uint8_t *pixel = line + size_t(x) * 4;
            const uint32_t a = pixel[3];
            const auto channel = [a](uint32_t value) {
                return a ? std::min<uint32_t>(255, (value * 255 + a / 2) / a) : 0;
            };
            out[x] = a << 24 | channel(pixel[0]) << 16 | channel(pixel[1]) << 8 | channel(pixel[2]);
        }
    }
    return image;
}

} // namespace

void DockThumbnailView::setImage(const ui::Bitmap &bitmap)
{
    m_image = bitmap.isNull() ? ui::Image() : toImage(bitmap);
    requestPaint();
}

void DockThumbnailView::clear()
{
    m_image = ui::Image();
    requestPaint();
}

void DockThumbnailView::paint(ui::Painter &painter)
{
    if (m_image.isNull())
        return;
    const ui::RectF box = localRect();
    if (box.width <= 0 || box.height <= 0)
        return;
    const double aspect = double(m_image.width()) / std::max(1, m_image.height());
    const bool wide = box.width / box.height < aspect;
    const double width = wide ? box.width : box.height * aspect;
    const double height = wide ? box.width / aspect : box.height;
    const ui::RectF fitted {box.x + (box.width - width) / 2, box.y + (box.height - height) / 2, width,
                            height};
    const double radius = std::min(8.0, std::min(fitted.width, fitted.height) / 2);
    painter.save();
    painter.clipRoundedRect(fitted, radius);
    painter.drawImage(m_image, fitted);
    painter.restore();
}

} // namespace Lingmo::Shell
