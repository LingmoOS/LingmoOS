// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: BSD-3-Clause

// Adapters over the Lingmo SDK's image types, for the pieces Cutefish's
// toolkit exposes that the SDK spells differently: ImageInfo and
// readImageInfo for a file's header, imageMimeTypes for the decodable
// types, and RasterImage for pixels drawn frame after frame (PDF pages).

#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "ui/image.h"

namespace Lingmo::ui {

// The part of Cutefish's text editor this program needs: the word, or run
// of spaces, around a UTF-8 byte position, for PDF text selection. Words
// break on ASCII whitespace; the SDK does not expose SkUnicode's word
// boundaries.
class EditableText
{
public:
    void setText(std::string text) { m_text = std::move(text); }
    const std::string& text() const { return m_text; }

    // The word, or run of spaces, around `position`, as [start, end).
    std::pair<size_t, size_t> wordAt(size_t position) const;

private:
    std::string m_text;
};

// What a viewer needs of an image before decoding it: its pixel size after
// the EXIF orientation, whether it moves, whether it is drawn from vectors.
struct ImageInfo
{
    bool readable = false;
    int width = 0;
    int height = 0;
    bool animated = false;
    bool vector = false;
};

// Whether the platform uses the Command-key shortcut convention (macOS);
// Lingmo always uses Control, so this is always false.
inline bool commandKeys()
{
    return false;
}

// The MIME types the toolkit decodes, by their canonical names.
const std::vector<std::string>& imageMimeTypes();

// The file's header: its pixel size, whether it moves, whether it is SVG.
ImageInfo readImageInfo(const std::string& path, const std::string& mimeType);

// The file decoded to unpremultiplied 0xAARRGGBB words, as tests and
// rotations read a picture.
Image imageFromFile(const std::string& path);

// Pixels drawn frame after frame, such as rendered PDF pages: unpremultiplied
// 0xAARRGGBB words, row by row, taken over once. Made on any thread.
class RasterImage
{
public:
    RasterImage() = default;
    // Premultiplied 0xAARRGGBB words (as PDFium renders) are turned
    // unpremultiplied on the way in.
    RasterImage(int width, int height, std::vector<uint32_t> pixels, bool premultiplied);

    bool isNull() const { return m_image.isNull(); }
    int width() const { return m_image.width(); }
    int height() const { return m_image.height(); }
    size_t sizeInBytes() const { return size_t(width()) * size_t(height()) * 4; }
    const Image& image() const { return m_image; }

private:
    Image m_image;
};

} // namespace Lingmo::ui

namespace Lingmo::base::mimeapps {

// Opens `uri` with the application the desktop chose for its scheme, started
// directly (the SDK has no application runtime to hand the token to). The
// token is passed on the environment as the desktop's launcher does.
void openUri(const std::string& uri, const std::string& activationToken = {});

} // namespace Lingmo::base::mimeapps
