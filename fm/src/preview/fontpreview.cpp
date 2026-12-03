// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "preview/fontpreview.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_IDS_H
#include FT_SFNT_NAMES_H
#include FT_ADVANCES_H

#include <fontconfig/fontconfig.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>

namespace fm {

namespace {

// A name-table entry decoded as UTF-8 (Windows Unicode) or ASCII (Mac Roman).
std::string decodeName(FT_Face face, int nameId)
{
    FT_SfntName name;
    for (FT_UInt i = 0; FT_Get_Sfnt_Name(face, i, &name) == 0; ++i) {
        if (name.name_id != nameId)
            continue;
        if (name.platform_id == TT_PLATFORM_MICROSOFT && name.encoding_id == TT_MS_ID_UNICODE_CS) {
            if (name.string_len < 2)
                continue;
            std::string utf8;
            utf8.reserve(name.string_len);
            for (FT_UInt k = 0; k + 1 < name.string_len; k += 2) {
                const unsigned cp = (name.string[k] << 8) | name.string[k + 1];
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
        if (name.platform_id == TT_PLATFORM_MACINTOSH && name.encoding_id == 0) {
            std::string latin;
            for (FT_UInt k = 0; k < name.string_len; ++k) {
                if (name.string[k] < 0x80)
                    latin.push_back(char(name.string[k]));
            }
            if (!latin.empty())
                return latin;
        }
    }
    return {};
}

struct FaceDeleter
{
    void operator()(FT_Face face) const
    {
        if (face)
            FT_Done_Face(face);
    }
};

} // namespace

bool isFontFile(const std::string& path)
{
    static const char* const suffixes[] = {".ttf", ".otf", ".ttc", ".otc", ".pfa", ".pfb", ".woff", ".woff2"};
    for (const char* suffix : suffixes) {
        const size_t n = std::strlen(suffix);
        if (path.size() < n)
            continue;
        bool match = true;
        for (size_t i = 0; i < n; ++i) {
            if (std::tolower(static_cast<unsigned char>(path[path.size() - n + i])) != suffix[i]) {
                match = false;
                break;
            }
        }
        if (match)
            return true;
    }
    return false;
}

std::optional<FontSample> readFontSample(const std::string& path, const std::string& sample, int pixelSize)
{
    if (!isFontFile(path) || sample.empty() || pixelSize <= 0)
        return std::nullopt;

    FT_Library library = nullptr;
    if (FT_Init_FreeType(&library) != 0)
        return std::nullopt;

    FT_Face face = nullptr;
    if (FT_New_Face(library, path.c_str(), 0, &face) != 0) {
        FT_Done_FreeType(library);
        return std::nullopt;
    }
    std::unique_ptr<FT_FaceRec_, FaceDeleter> faceGuard(face);

    FontSample out;
    out.family = decodeName(face, 16); // typographic family
    if (out.family.empty())
        out.family = decodeName(face, 1); // font family
    if (out.family.empty() && face->family_name)
        out.family = face->family_name;
    out.style = decodeName(face, 17); // typographic subfamily
    if (out.style.empty())
        out.style = decodeName(face, 2);
    if (out.style.empty() && face->style_name)
        out.style = face->style_name;

    if (FT_Set_Pixel_Sizes(face, 0, FT_UInt(pixelSize)) != 0)
        return std::nullopt;

    const long ascender = FT_MulFix(face->ascender, face->size->metrics.y_scale) >> 6;
    const long descender = FT_MulFix(face->descender, face->size->metrics.y_scale) >> 6;
    const long lineHeight = ascender - descender;
    if (lineHeight <= 0)
        return std::nullopt;

    // Advance the text to find the width, kerning between successive glyphs.
    long penX = 0;
    bool previous = false;
    FT_UInt previousGlyph = 0;
    std::vector<FT_UInt> glyphs;
    glyphs.reserve(sample.size());
    for (unsigned char c : sample) {
        FT_UInt glyph = FT_Get_Char_Index(face, c);
        if (glyph == 0 && c != ' ')
            glyph = FT_Get_Char_Index(face, '?');
        FT_Pos advance = 0;
        if (FT_Get_Advance(face, glyph, FT_LOAD_DEFAULT, &advance) == 0) {
            if (previous && FT_HAS_KERNING(face)) {
                FT_Vector kerning;
                FT_Get_Kerning(face, previousGlyph, glyph, FT_KERNING_DEFAULT, &kerning);
                penX += kerning.x >> 6;
            }
            penX += advance >> 16; // FT_Get_Advance is 16.16 fixed point
        } else {
            penX += pixelSize;
        }
        glyphs.push_back(glyph);
        previous = true;
        previousGlyph = glyph;
    }

    const int width = std::max(1, int(penX));
    const int height = int(lineHeight);
    out.width = width;
    out.height = height;
    out.baseline = int(ascender);
    out.pixels.assign(size_t(width) * size_t(height), 0);

    penX = 0;
    previous = false;
    previousGlyph = 0;
    for (FT_UInt glyph : glyphs) {
        if (previous && FT_HAS_KERNING(face)) {
            FT_Vector kerning;
            FT_Get_Kerning(face, previousGlyph, glyph, FT_KERNING_DEFAULT, &kerning);
            penX += kerning.x >> 6;
        }
        if (FT_Load_Glyph(face, glyph, FT_LOAD_DEFAULT) == 0 && face->glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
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
                        if (bitmap.pixel_mode == FT_PIXEL_MODE_GRAY)
                            value = bitmap.buffer[row * bitmap.pitch + col];
                        else if (bitmap.pixel_mode == FT_PIXEL_MODE_MONO)
                            value = (bitmap.buffer[row * bitmap.pitch + col / 8] & (0x80 >> (col % 8))) ? 255 : 0;
                        uint8_t& dst = out.pixels[size_t(y) * size_t(width) + size_t(x)];
                        dst = std::max(dst, value);
                    }
                }
            }
        }
        penX += face->glyph->advance.x >> 6; // 26.6, already loaded
        previous = true;
        previousGlyph = glyph;
    }

    return out;
}

bool fontFamilyInstalled(const std::string& family)
{
    if (family.empty())
        return false;
    FcPattern* pattern = FcPatternCreate();
    FcPatternAddString(pattern, FC_FAMILY, reinterpret_cast<const FcChar8*>(family.c_str()));
    FcObjectSet* objects = FcObjectSetBuild(FC_FAMILY, nullptr);
    FcFontSet* fonts = FcFontList(nullptr, pattern, objects);
    const bool found = fonts && fonts->nfont > 0;
    if (fonts)
        FcFontSetDestroy(fonts);
    FcObjectSetDestroy(objects);
    FcPatternDestroy(pattern);
    return found;
}

bool installFont(const std::string& path, std::string* error)
{
    const char* dataHome = std::getenv("XDG_DATA_HOME");
    std::string base = dataHome && *dataHome ? dataHome
                                             : std::string(std::getenv("HOME") ? std::getenv("HOME") : "") + "/.local/share";
    const std::string dir = base + "/fonts";

    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        if (error)
            *error = ec.message();
        return false;
    }

    const std::filesystem::path destination = std::filesystem::path(dir) / std::filesystem::path(path).filename();
    if (std::filesystem::exists(destination))
        return true; // already there

    std::ifstream input(path, std::ios::binary);
    std::ofstream output(destination, std::ios::binary);
    if (!input || !output) {
        if (error)
            *error = "copy failed";
        return false;
    }
    output << input.rdbuf();
    output.flush();
    if (!output) {
        std::filesystem::remove(destination, ec);
        if (error)
            *error = "copy failed";
        return false;
    }

    FcInitReinitialize();
    return true;
}

} // namespace fm
