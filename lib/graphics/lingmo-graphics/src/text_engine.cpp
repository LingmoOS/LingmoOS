// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "text_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

#include <ft2build.h>
#include FT_FREETYPE_H

namespace Lingmo::render
{

namespace
{

const char* const kRegularFonts[] = {
    "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
};

const char* const kBoldFonts[] = {
    "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
};

const char* const kFallbackFonts[] = {
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
    "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
    "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
};

std::vector< std::uint32_t >
decodeUtf8( std::string_view text )
{
    std::vector< std::uint32_t > codepoints;
    for ( std::size_t i = 0; i < text.size(); )
    {
        const unsigned char lead = static_cast< unsigned char >( text[ i ] );
        std::uint32_t value = lead;
        std::size_t length = 1;
        if ( lead >= 0xF0 )
        {
            value = lead & 0x07;
            length = 4;
        }
        else if ( lead >= 0xE0 )
        {
            value = lead & 0x0F;
            length = 3;
        }
        else if ( lead >= 0xC0 )
        {
            value = lead & 0x1F;
            length = 2;
        }
        if ( i + length > text.size() )
        {
            length = 1;
        }
        for ( std::size_t j = 1; j < length; ++j )
        {
            value = ( value << 6 ) | ( static_cast< unsigned char >( text[ i + j ] ) & 0x3F );
        }
        codepoints.push_back( value );
        i += length;
    }
    return codepoints;
}

}  // namespace

struct TextEngine::Impl
{
    FT_Library library = nullptr;
    FT_Face regular = nullptr;
    FT_Face bold = nullptr;
    FT_Face fallback = nullptr;

    ~Impl()
    {
        if ( fallback )
        {
            FT_Done_Face( fallback );
        }
        if ( regular )
        {
            FT_Done_Face( regular );
        }
        if ( bold )
        {
            FT_Done_Face( bold );
        }
        if ( library )
        {
            FT_Done_FreeType( library );
        }
    }

    void load()
    {
        if ( FT_Init_FreeType( &library ) != 0 )
        {
            return;
        }

        const char* regularPath = std::getenv( "LINGMO_GRAPHICS_FONT" );
        if ( !regularPath || FT_New_Face( library, regularPath, 0, &regular ) != 0 )
        {
            for ( const char* candidate : kRegularFonts )
            {
                if ( FT_New_Face( library, candidate, 0, &regular ) == 0 )
                {
                    break;
                }
            }
        }

        const char* boldPath = std::getenv( "LINGMO_GRAPHICS_FONT_BOLD" );
        if ( !boldPath || FT_New_Face( library, boldPath, 0, &bold ) != 0 )
        {
            for ( const char* candidate : kBoldFonts )
            {
                if ( FT_New_Face( library, candidate, 0, &bold ) == 0 )
                {
                    break;
                }
            }
        }

        const char* fallbackPath = std::getenv( "LINGMO_GRAPHICS_FONT_FALLBACK" );
        if ( !fallbackPath || FT_New_Face( library, fallbackPath, 0, &fallback ) != 0 )
        {
            for ( const char* candidate : kFallbackFonts )
            {
                if ( FT_New_Face( library, candidate, 0, &fallback ) == 0 )
                {
                    break;
                }
            }
        }
    }

    FT_Face faceFor( FT_Face primary, std::uint32_t codepoint )
    {
        if ( FT_Get_Char_Index( primary, codepoint ) != 0 )
        {
            return primary;
        }
        if ( fallback && FT_Get_Char_Index( fallback, codepoint ) != 0 )
        {
            return fallback;
        }
        return primary;
    }

    FT_Face face( int weight ) { return weight >= 600 && bold ? bold : regular; }

    bool setSize( int weight, double pixelSize, int scale )
    {
        FT_Face selected = face( weight );
        if ( !selected )
        {
            return false;
        }
        const auto size = static_cast< FT_UInt >( std::max( 1.0, std::round( pixelSize * scale ) ) );
        if ( FT_Set_Pixel_Sizes( selected, 0, size ) != 0 )
        {
            return false;
        }
        if ( fallback && fallback != selected )
        {
            FT_Set_Pixel_Sizes( fallback, 0, size );
        }
        return true;
    }
};

TextEngine::TextEngine()
    : m_impl( std::make_unique< Impl >() )
{
    m_impl->load();
}

TextEngine::~TextEngine() = default;

bool
TextEngine::valid() const
{
    return m_impl && m_impl->regular;
}

double
TextEngine::measure( std::string_view text, double pixelSize, int weight, int scale )
{
    if ( !m_impl->setSize( weight, pixelSize, scale ) )
    {
        return 0;
    }
    FT_Face selected = m_impl->face( weight );
    double advance = 0;
    for ( std::uint32_t codepoint : decodeUtf8( text ) )
    {
        FT_Face glyphFace = m_impl->faceFor( selected, codepoint );
        if ( FT_Load_Char( glyphFace, codepoint, FT_LOAD_DEFAULT ) != 0 )
        {
            continue;
        }
        advance += double( glyphFace->glyph->advance.x ) / 64.0;
    }
    return advance / double( scale );
}

double
TextEngine::ascent( double pixelSize, int weight, int scale )
{
    if ( !m_impl->setSize( weight, pixelSize, scale ) )
    {
        return pixelSize * 0.8;
    }
    return double( m_impl->face( weight )->size->metrics.ascender ) / 64.0 / double( scale );
}

double
TextEngine::descent( double pixelSize, int weight, int scale )
{
    if ( !m_impl->setSize( weight, pixelSize, scale ) )
    {
        return pixelSize * 0.2;
    }
    return double( -m_impl->face( weight )->size->metrics.descender ) / 64.0 / double( scale );
}

void
TextEngine::rasterize( std::string_view text,
                       double pixelSize,
                       int weight,
                       int scale,
                       double x,
                       double baseline,
                       const Glyph& glyph )
{
    if ( !m_impl->setSize( weight, pixelSize, scale ) )
    {
        return;
    }
    FT_Face selected = m_impl->face( weight );
    double penX = x * double( scale );
    const double baselineY = baseline * double( scale );

    for ( std::uint32_t codepoint : decodeUtf8( text ) )
    {
        FT_Face glyphFace = m_impl->faceFor( selected, codepoint );
        if ( FT_Load_Char( glyphFace, codepoint, FT_LOAD_RENDER ) != 0 )
        {
            continue;
        }
        const FT_GlyphSlot slot = glyphFace->glyph;
        const FT_Bitmap& bitmap = slot->bitmap;
        if ( bitmap.width > 0 && bitmap.rows > 0 )
        {
            glyph( int( std::round( penX ) ) + slot->bitmap_left,
                   int( std::round( baselineY ) ) - slot->bitmap_top,
                   bitmap.buffer,
                   bitmap.pitch,
                   int( bitmap.width ),
                   int( bitmap.rows ) );
        }
        penX += double( slot->advance.x ) / 64.0;
    }
}

}  // namespace Lingmo::render
