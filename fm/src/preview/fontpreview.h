// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A font preview for Quick Look: whether a file is a font, a sample line
// rasterised from its own outlines (FreeType), and installing it for the
// current user. This is the file manager's own thin slice of the font viewer's
// backend (lingmo-font-viewer/src/font_file.cpp); the two share the same
// rasterisation, so a font previewed here and opened in the viewer shows the
// same glyphs.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fm {

// A sample line rasterised at a pixel size, greyscale (0..255).
struct FontSample
{
    int width = 0;
    int height = 0;
    int baseline = 0;
    std::vector<uint8_t> pixels;
    // The family and style, for the preview header.
    std::string family;
    std::string style;
};

// Whether the path names a font file (by suffix, cheap for many files).
bool isFontFile(const std::string& path);

// The font's family and style and a rasterised sample, or nullopt when the
// file is not a readable font.
std::optional<FontSample> readFontSample(const std::string& path, const std::string& sample, int pixelSize);

// Whether a font with this family is already installed (system or user).
bool fontFamilyInstalled(const std::string& family);

// Installs the font at `path` for the current user (copy into
// ~/.local/share/fonts and refresh fontconfig). True on success.
bool installFont(const std::string& path, std::string* error = nullptr);

} // namespace fm
