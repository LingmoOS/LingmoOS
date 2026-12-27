// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "lingmo/pdf/document.h"
#include "base/strings.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <png.h>

namespace Pdf = Lingmo::Pdf;
namespace base = Lingmo::base;

int main(int argc, char** argv)
{
    if (argc != 4)
        return 1;
    const int extent = base::strings::toNumber<int>(argv[3]).value_or(0);
    if (extent <= 0 || extent > 1024)
        return 1;

    auto opening = Pdf::Document::open(argv[1]);
    if (!opening.document)
        return 1;

    const base::SizeF size = opening.document->pageSize(0);
    if (!std::isfinite(size.width()) || !std::isfinite(size.height()) || size.isEmpty())
        return 1;

    const double scale = extent / std::max(size.width(), size.height());
    const int width = std::max(1, int(std::lround(size.width() * scale)));
    const int height = std::max(1, int(std::lround(size.height() * scale)));
    const Pdf::Bitmap page = opening.document->render(0, scale, {0, 0, width, height});
    if (page.isNull())
        return 1;

    png_image image {};
    image.version = PNG_IMAGE_VERSION;
    image.width = page.width;
    image.height = page.height;
    image.format = std::endian::native == std::endian::little ? PNG_FORMAT_BGRA : PNG_FORMAT_ARGB;
    image.flags = PNG_IMAGE_FLAG_FAST;
    return png_image_write_to_file(&image, argv[2], 0, page.pixels.data(), 0, nullptr) ? 0 : 1;
}
