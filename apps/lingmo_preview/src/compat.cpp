// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "compat.h"

#include "base/application_registry.h"
#include "base/desktop_entry.h"
#include "base/mime_apps.h"
#include "base/process.h"
#include "ui/bitmap.h"

#include <unicode/ubrk.h>
#include <unicode/utext.h>

#include <algorithm>
#include <cctype>
#include <cstdint>

namespace Lingmo::ui {

namespace {

bool isAsciiSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

// One premultiplied 0xAARRGGBB word to its unpremultiplied form.
uint32_t unpremultiply(uint32_t word)
{
    const uint32_t a = word >> 24;
    if (a == 0 || a == 255)
        return word;
    const uint32_t r = ((word >> 16) & 0xff) * 255 / a;
    const uint32_t g = ((word >> 8) & 0xff) * 255 / a;
    const uint32_t b = (word & 0xff) * 255 / a;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

// A file that moves: GIF and animated PNG by their type; animated WebP
// shares the static type and is not told apart here.
bool animatedByName(const std::string& mimeType)
{
    return mimeType == "image/gif" || mimeType == "image/apng";
}

bool vectorByName(const std::string& mimeType)
{
    return mimeType == "image/svg+xml" || mimeType == "image/svg+xml-compressed";
}

} // namespace

RasterImage::RasterImage(int width, int height, std::vector<uint32_t> pixels, bool premultiplied)
{
    if (width <= 0 || height <= 0 || pixels.empty())
        return;
    if (premultiplied) {
        for (uint32_t& word : pixels)
            word = unpremultiply(word);
    }
    m_image = Image(width, height);
    std::copy(pixels.begin(), pixels.end(), m_image.bits());
}

std::pair<size_t, size_t> EditableText::wordAt(size_t position) const
{
    position = std::min(position, m_text.size());
    if (m_text.empty())
        return {0, 0};
    if (position == m_text.size())
        --position;
    if (isAsciiSpace(m_text[position])) {
        // A run of spaces is a word of its own, as SkUnicode breaks it.
        size_t start = position;
        while (start > 0 && isAsciiSpace(m_text[start - 1]))
            --start;
        size_t end = position + 1;
        while (end < m_text.size() && isAsciiSpace(m_text[end]))
            ++end;
        return {start, end};
    }
    UErrorCode status = U_ZERO_ERROR;
    UText text = UTEXT_INITIALIZER;
    utext_openUTF8(&text, m_text.data(), int32_t(m_text.size()), &status);
    UBreakIterator* breakIterator = ubrk_open(UBRK_WORD, nullptr, nullptr, 0, &status);
    if (U_SUCCESS(status))
        ubrk_setUText(breakIterator, &text, &status);
    size_t start = position;
    size_t end = position + 1;
    if (U_SUCCESS(status)) {
        const int32_t offset = int32_t(position);
        int32_t from = offset;
        int32_t to = offset;
        if (ubrk_isBoundary(breakIterator, offset)) {
            to = ubrk_following(breakIterator, offset);
        } else {
            from = ubrk_preceding(breakIterator, offset);
            to = ubrk_following(breakIterator, offset);
        }
        if (from != UBRK_DONE && from >= 0)
            start = size_t(from);
        if (to != UBRK_DONE && to >= 0)
            end = size_t(to);
    }
    if (breakIterator)
        ubrk_close(breakIterator);
    utext_close(&text);
    if (start > end)
        start = position;
    return {std::min(start, m_text.size()), std::min(end, m_text.size())};
}

const std::vector<std::string>& imageMimeTypes()
{
    static const std::vector<std::string> types = {
        "image/png",
        "image/apng",
        "image/jpeg",
        "image/gif",
        "image/webp",
        "image/bmp",
        "image/svg+xml",
        "image/svg+xml-compressed",
        "image/tiff",
        "image/heif",
        "image/avif",
        "image/jxl",
        "image/vnd.microsoft.icon",
        "image/x-tga",
        "image/x-portable-pixmap",
        "image/x-portable-graymap",
        "image/x-portable-bitmap",
        "image/x-xbitmap",
        "image/x-icns",
    };
    return types;
}

ImageInfo readImageInfo(const std::string& path, const std::string& mimeType)
{
    ImageInfo info;
    if (std::find(imageMimeTypes().begin(), imageMimeTypes().end(), mimeType) == imageMimeTypes().end())
        return info;
    info.animated = animatedByName(mimeType);
    info.vector = vectorByName(mimeType);
    // The decoded size, or nothing when the file cannot be read. Vector
    // images decode at a size the caller will re-draw at, so their header
    // size is not meaningful; the caller treats them by `vector`.
    if (!info.vector) {
        const Bitmap decoded = Bitmap::decodeFile(path, {}, Bitmap::Scaling::Fit, true);
        if (!decoded.isNull()) {
            info.readable = true;
            info.width = decoded.width();
            info.height = decoded.height();
        }
    } else {
        info.readable = true;
    }
    return info;
}

Image imageFromFile(const std::string& path)
{
    const Bitmap decoded = Bitmap::decodeFile(path, {}, Bitmap::Scaling::Fit, true);
    if (decoded.isNull())
        return {};
    Image image(decoded.width(), decoded.height());
    for (int y = 0; y < decoded.height(); ++y) {
        for (int x = 0; x < decoded.width(); ++x)
            image.setPixel(x, y, Color::fromArgb(unpremultiply(decoded.pixel(x, y))));
    }
    return image;
}

} // namespace Lingmo::ui

namespace Lingmo::base::mimeapps {

void openUri(const std::string& uri, const std::string& activationToken)
{
    const size_t colon = uri.find(':');
    const std::string scheme = colon == std::string::npos ? std::string() : uri.substr(0, colon);
    const bool valid = !scheme.empty() && std::isalpha(static_cast<unsigned char>(scheme.front()))
            && std::all_of(scheme.begin(), scheme.end(), [](unsigned char c) {
                   return std::isalnum(c) || c == '+' || c == '-' || c == '.';
               });
    if (!valid)
        return;
    const std::vector<std::string> paths = listPaths();
    const std::string desktopPath = defaultApplication(paths, "x-scheme-handler/" + scheme);
    const auto entry = ApplicationRegistry::instance().byPath(desktopPath);
    if (!entry)
        return;
    const std::vector<std::string> command = entry->commandForArguments({uri});
    if (command.empty())
        return;
    std::vector<std::string> environment;
    if (!activationToken.empty())
        environment.push_back("XDG_ACTIVATION_TOKEN=" + activationToken);
    Process::startDetached(command.front(), {command.begin() + 1, command.end()}, entry->workingDirectory,
                           environment);
}

} // namespace Lingmo::base::mimeapps
