// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/image.h"

#include <csetjmp>
#include <cstdio>
#include <png.h>
#include <vector>

namespace Lingmo::render
{

Image::Image( int width, int height )
    : m_width( width > 0 ? width : 0 )
    , m_height( height > 0 ? height : 0 )
{
    m_pixels.assign( std::size_t( m_width ) * std::size_t( m_height ), 0 );
}

std::uint32_t
Image::pixel( int x, int y ) const
{
    if ( x < 0 || y < 0 || x >= m_width || y >= m_height )
    {
        return 0;
    }
    return m_pixels[ std::size_t( y ) * std::size_t( m_width ) + std::size_t( x ) ];
}

bool
Image::savePng( const std::string& path, std::string* error ) const
{
    if ( isEmpty() )
    {
        if ( error )
        {
            *error = "Image is empty";
        }
        return false;
    }

    std::FILE* file = std::fopen( path.c_str(), "wb" );
    if ( !file )
    {
        if ( error )
        {
            *error = "Cannot open " + path;
        }
        return false;
    }

    png_structp png = png_create_write_struct( PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr );
    png_infop info = png ? png_create_info_struct( png ) : nullptr;
    if ( !png || !info )
    {
        if ( png )
        {
            png_destroy_write_struct( &png, nullptr );
        }
        std::fclose( file );
        if ( error )
        {
            *error = "Cannot initialise libpng";
        }
        return false;
    }

    if ( setjmp( png_jmpbuf( png ) ) )
    {
        png_destroy_write_struct( &png, &info );
        std::fclose( file );
        if ( error )
        {
            *error = "libpng failed while writing " + path;
        }
        return false;
    }

    png_init_io( png, file );
    png_set_IHDR( png,
                  info,
                  std::uint32_t( m_width ),
                  std::uint32_t( m_height ),
                  8,
                  PNG_COLOR_TYPE_RGBA,
                  PNG_INTERLACE_NONE,
                  PNG_COMPRESSION_TYPE_DEFAULT,
                  PNG_FILTER_TYPE_DEFAULT );
    png_write_info( png, info );

    std::vector< std::uint8_t > row( std::size_t( m_width ) * 4 );
    for ( int y = 0; y < m_height; ++y )
    {
        for ( int x = 0; x < m_width; ++x )
        {
            const std::uint32_t value = pixel( x, y );
            row[ std::size_t( x ) * 4 + 0 ] = std::uint8_t( value >> 16 );
            row[ std::size_t( x ) * 4 + 1 ] = std::uint8_t( value >> 8 );
            row[ std::size_t( x ) * 4 + 2 ] = std::uint8_t( value );
            row[ std::size_t( x ) * 4 + 3 ] = std::uint8_t( value >> 24 );
        }
        png_write_row( png, row.data() );
    }

    png_write_end( png, nullptr );
    png_destroy_write_struct( &png, &info );
    std::fclose( file );
    return true;
}

}  // namespace Lingmo::render
