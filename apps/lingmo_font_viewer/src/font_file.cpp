// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "font_file.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H
#include FT_SFNT_NAMES_H
#include FT_GLYPH_H
#include FT_TRUETYPE_IDS_H
#include FT_ADVANCES_H

#include <algorithm>
#include <cstring>

namespace font {

namespace {

// A name-table entry decoded as UTF-8, when it carries a name we show.
std::string decodeName(FT_Face face, int nameId)
{
    FT_UInt count = 0;
    FT_SfntName name;
    std::string best; // the fallback (Mac Roman) name, if no Windows name
    for (FT_UInt i = 0; FT_Get_Sfnt_Name(face, i, &name) == 0; ++i) {
        if (name.name_id != nameId)
            continue;
        // Prefer a Windows Unicode name: it is the one fontconfig shows.
        if (name.platform_id == TT_PLATFORM_MICROSOFT && name.encoding_id == TT_MS_ID_UNICODE_CS) {
            if (name.string_len < 2)
                continue;
            // UTF-16BE.
            std::string utf8;
            utf8.reserve(name.string_len);
            for (FT_UInt k = 0; k + 1 < name.string_len; k += 2) {
                const unsigned hi = name.string[k];
                const unsigned lo = name.string[k + 1];
                const unsigned cp = (hi << 8) | lo;
                if (cp == 0)
                    continue;
                if (cp < 0x80) {
                    utf8.push_back(char(cp));
                } else if (cp < 0x800) {
                    utf8.push_back(char(0xC0 | (cp >> 6)));
                    utf8.push_back(char(0x80 | (cp & 0x3F)));
                } else {
                    utf8.push_back(char(0xE0 | (cp >> 12)));
                    utf8.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
                    utf8.push_back(char(0x80 | (cp & 0x3F)));
                }
            }
            if (!utf8.empty())
                return utf8;
        }
        if (best.empty() && name.platform_id == TT_PLATFORM_MACINTOSH && name.encoding_id == TT_MAC_ID_ROMAN) {
            // Mac Roman; the ASCII subset covers the common names.
            std::string latin;
            for (FT_UInt k = 0; k < name.string_len; ++k) {
                const unsigned char c = name.string[k];
                if (c >= 0x80)
                    continue;
                latin.push_back(char(c));
            }
            best = std::move(latin);
        }
    }
    return best;
}

} // namespace

struct FontFile::Impl
{
    ~Impl()
    {
        if (face)
            FT_Done_Face(face);
        if (library)
            FT_Done_FreeType(library);
    }

    FT_Library library = nullptr;
    FT_Face face = nullptr;
};

bool FontFile::readInfo()
{
    if (!m_impl || !m_impl->face)
        return false;
    FT_Face face = m_impl->face;
    m_info = FaceInfo{};

    m_info.family = decodeName(face, TT_NAME_ID_TYPOGRAPHIC_FAMILY);
    if (m_info.family.empty())
        m_info.family = decodeName(face, TT_NAME_ID_FONT_FAMILY);
    if (m_info.family.empty() && face->family_name)
        m_info.family = face->family_name;

    m_info.style = decodeName(face, TT_NAME_ID_TYPOGRAPHIC_SUBFAMILY);
    if (m_info.style.empty())
        m_info.style = decodeName(face, TT_NAME_ID_FONT_SUBFAMILY);
    if (m_info.style.empty() && face->style_name)
        m_info.style = face->style_name;

    m_info.postScriptName = decodeName(face, TT_NAME_ID_PS_NAME);
    m_info.fullName = decodeName(face, TT_NAME_ID_FULL_NAME);
    m_info.copyright = decodeName(face, TT_NAME_ID_COPYRIGHT);
    m_info.version = decodeName(face, TT_NAME_ID_VERSION_STRING);
    m_info.vendor = decodeName(face, TT_NAME_ID_VENDOR_URL);
    if (m_info.vendor.empty())
        m_info.vendor = decodeName(face, TT_NAME_ID_MANUFACTURER);

    m_info.unitsPerEm = face->units_per_EM;
    m_info.faceCount = face->num_faces;
    m_info.faceIndex = face->face_index;
    m_info.scalable = FT_IS_SCALABLE(face);
    m_info.fixedPitch = FT_IS_FIXED_WIDTH(face);
    return !m_info.family.empty();
}

std::optional<FontFile> FontFile::open(const std::string& path, long faceIndex, std::string* error)
{
    FontFile file;
    file.m_impl = std::make_unique<Impl>();
    if (FT_Init_FreeType(&file.m_impl->library) != 0) {
        if (error)
            *error = "the font library could not start";
        return std::nullopt;
    }
    // One call selects the requested face of a collection; the face keeps the
    // index, so the metadata describes the face the manager listed.
    if (FT_New_Face(file.m_impl->library, path.c_str(), faceIndex, &file.m_impl->face) != 0) {
        if (error)
            *error = "not a font";
        return std::nullopt;
    }
    if (!file.readInfo()) {
        if (error)
            *error = "no font family in the file";
        return std::nullopt;
    }
    return file;
}

FontFile::FontFile(FontFile&&) noexcept = default;
FontFile& FontFile::operator=(FontFile&&) noexcept = default;

FontFile::~FontFile() = default;

std::optional<Raster> FontFile::rasterize(const std::string& text, int pixelSize) const
{
    if (!m_impl || !m_impl->face || text.empty() || pixelSize <= 0)
        return std::nullopt;
    FT_Face face = m_impl->face;
    // A whole-pixel size, the same as the toolkit's FontMetrics.
    if (FT_Set_Pixel_Sizes(face, 0, FT_UInt(pixelSize)) != 0)
        return std::nullopt;

    // Measure the line and its vertical extents first. FT_MulFix gives a
    // 26.6 fixed-point pixel value; shift to whole pixels.
    const long ascender = FT_MulFix(face->ascender, face->size->metrics.y_scale) >> 6;
    const long descender = FT_MulFix(face->descender, face->size->metrics.y_scale) >> 6;
    const long lineHeight = ascender - descender;
    if (lineHeight <= 0)
        return std::nullopt;

    // Advance the text to find the width.
    long penX = 0;
    std::vector<FT_UInt> glyphs;
    std::vector<FT_Pos> advances;
    glyphs.reserve(text.size());
    advances.reserve(text.size());
    bool previous = false;
    FT_UInt previousGlyph = 0;
    for (unsigned char c : text) {
        FT_UInt glyph = FT_Get_Char_Index(face, c);
        if (glyph == 0 && c != ' ')
            glyph = FT_Get_Char_Index(face, '?');
        FT_Pos advance = 0;
        if (FT_Get_Advance(face, glyph, FT_LOAD_DEFAULT, &advance) == 0) {
            // Kerning between successive glyphs.
            if (previous && FT_HAS_KERNING(face)) {
                FT_Vector kerning;
                FT_Get_Kerning(face, previousGlyph, glyph, FT_KERNING_DEFAULT, &kerning);
                penX += kerning.x >> 6;
            }
            // FT_Get_Advance returns 16.16 fixed point, unlike the glyph's
            // 26.6 advance; shift by 16 to get whole pixels.
            penX += advance >> 16;
        } else {
            penX += pixelSize; // fallback advance for a missing glyph
        }
        glyphs.push_back(glyph);
        previous = true;
        previousGlyph = glyph;
    }

    const int width = std::max(1, int(penX));
    const int height = int(lineHeight);

    Raster out;
    out.width = width;
    out.height = height;
    out.baseline = int(ascender);
    out.pixels.assign(size_t(width) * size_t(height), 0);

    // Draw each glyph into the bitmap at its pen position.
    penX = 0;
    previous = false;
    previousGlyph = 0;
    for (size_t i = 0; i < glyphs.size(); ++i) {
        if (previous && FT_HAS_KERNING(face)) {
            FT_Vector kerning;
            FT_Get_Kerning(face, previousGlyph, glyphs[i], FT_KERNING_DEFAULT, &kerning);
            penX += kerning.x >> 6;
        }
        if (FT_Load_Glyph(face, glyphs[i], FT_LOAD_DEFAULT) == 0 && face->glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
            if (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) == 0) {
                const FT_Bitmap& bitmap = face->glyph->bitmap;
                const int left = face->glyph->bitmap_left;
                const int top = ascender - face->glyph->bitmap_top;
                for (unsigned row = 0; row < bitmap.rows; ++row) {
                    const int y = top + int(row);
                    if (y < 0 || y >= height)
                        continue;
                    for (unsigned col = 0; col < bitmap.width; ++col) {
                        const int x = int(penX) + left + int(col);
                        if (x < 0 || x >= width)
                            continue;
                        uint8_t value = 0;
                        if (bitmap.pixel_mode == FT_PIXEL_MODE_GRAY) {
                            value = bitmap.buffer[row * bitmap.pitch + col];
                        } else if (bitmap.pixel_mode == FT_PIXEL_MODE_MONO) {
                            value = (bitmap.buffer[row * bitmap.pitch + col / 8] & (0x80 >> (col % 8))) ? 255 : 0;
                        }
                        uint8_t& dst = out.pixels[size_t(y) * size_t(width) + size_t(x)];
                        // Max blend: overlapping antialiased edges never darken past the glyph.
                        dst = std::max(dst, value);
                    }
                }
            }
        }
        // FT_Load_Glyph already left the 26.6 advance in the slot.
        penX += face->glyph->advance.x >> 6;
        previous = true;
        previousGlyph = glyphs[i];
    }

    return out;
}

std::string faceFamily(const std::string& path)
{
    if (!isFontFile(path))
        return {};
    std::string error;
    auto file = FontFile::open(path, 0, &error);
    return file ? file->info().family : std::string();
}

bool isFontFile(const std::string& path)
{
    // The suffix names a font; the parser confirms it later.
    static const char* const suffixes[] = {".ttf", ".otf", ".ttc", ".otc", ".pfa", ".pfb", ".woff", ".woff2"};
    for (const char* suffix : suffixes) {
        if (path.size() >= std::strlen(suffix)) {
            const std::string tail = path.substr(path.size() - std::strlen(suffix));
            bool match = true;
            for (size_t i = 0; i < std::strlen(suffix); ++i) {
                if (std::tolower(static_cast<unsigned char>(tail[i])) != suffix[i]) {
                    match = false;
                    break;
                }
            }
            if (match)
                return true;
        }
    }
    return false;
}

} // namespace font
