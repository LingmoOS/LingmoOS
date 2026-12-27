// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The font backend: one font file loaded through FreeType, its metadata and
// glyph rasterisation. Shared by the font viewer and the file manager's
// Quick Look preview, so a font is described and drawn in one place. Kept free
// of the UI (no Window, no Painter) so it can run on a worker thread and be
// unit tested headlessly.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct FT_FaceRec_;
using FT_Face = FT_FaceRec_*;

namespace font {

// The glyphs of a sample line rasterised at a size, as a greyscale bitmap.
// Callers draw it (or downscale it) themselves; this backend stays UI-free.
struct Raster
{
    int width = 0;
    int height = 0;
    int baseline = 0;      // rows from the top to the baseline
    std::vector<uint8_t> pixels; // width*height, 0..255, row-major
};

// A font's name table, as the viewer and the install preview show it.
struct FaceInfo
{
    std::string family;     // typographic family, else the face family
    std::string style;      // typographic subfamily, else the style name
    std::string postScriptName;
    std::string fullName;
    std::string copyright;
    std::string version;
    std::string vendor;
    int unitsPerEm = 0;
    long faceCount = 1;     // faces in a collection (.ttc)
    long faceIndex = 0;     // this face's place in the collection
    bool scalable = false;  // outline (TrueType/CFF) vs bitmap strikes
    bool fixedPitch = false;
};

// A font file opened for inspection. One instance wraps one FT_Face (a single
// face of a collection). Not thread-safe; create one per thread/use.
class FontFile
{
public:
    // Opens `path` and selects `faceIndex` (0 for the first face). Returns
    // nullopt with a message when the file is not a readable font.
    static std::optional<FontFile> open(const std::string& path, long faceIndex = 0,
                                        std::string* error = nullptr);

    FontFile(FontFile&&) noexcept;
    FontFile& operator=(FontFile&&) noexcept;
    ~FontFile();
    FontFile(const FontFile&) = delete;
    FontFile& operator=(const FontFile&) = delete;

    const FaceInfo& info() const { return m_info; }

    // The sample line shaped and rasterised at `pixelSize` (the font size in
    // pixels, not points), greyscale antialiased, with `text` laid out at the
    // face's own advances (no shaping; this is a glyph sampler). Empty when
    // the face holds no outline for the text.
    std::optional<Raster> rasterize(const std::string& text, int pixelSize) const;

private:
    FontFile() = default;
    bool readInfo();

    struct Impl;
    std::unique_ptr<Impl> m_impl;
    FaceInfo m_info;
};

// The name of the first face of `path`, empty when it is not a font. A cheap
// probe the file manager runs for many files at once.
std::string faceFamily(const std::string& path);

// Whether `path` names a font the file manager previews: the suffix, not a
// full parse, so it is free to run on every file.
bool isFontFile(const std::string& path);

} // namespace font
