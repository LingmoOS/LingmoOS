// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/color.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "lingmo/graphics/value.h"

namespace Lingmo::render
{

namespace
{

std::string_view
trimmed( std::string_view text )
{
    while ( !text.empty() && std::isspace( static_cast< unsigned char >( text.front() ) ) )
    {
        text.remove_prefix( 1 );
    }
    while ( !text.empty() && std::isspace( static_cast< unsigned char >( text.back() ) ) )
    {
        text.remove_suffix( 1 );
    }
    return text;
}

int
hexDigit( char c )
{
    if ( c >= '0' && c <= '9' )
    {
        return c - '0';
    }
    if ( c >= 'a' && c <= 'f' )
    {
        return c - 'a' + 10;
    }
    if ( c >= 'A' && c <= 'F' )
    {
        return c - 'A' + 10;
    }
    return -1;
}

std::uint8_t
channel( double value )
{
    return static_cast< std::uint8_t >( std::clamp( std::lround( value ), 0L, 255L ) );
}

}  // namespace

std::uint32_t
Color::argb() const
{
    return ( std::uint32_t( alpha ) << 24 ) | ( std::uint32_t( red ) << 16 ) | ( std::uint32_t( green ) << 8 )
        | std::uint32_t( blue );
}

std::optional< Color >
Color::parse( std::string_view text )
{
    text = trimmed( text );
    if ( text.empty() )
    {
        return std::nullopt;
    }

    if ( text == "transparent" )
    {
        return Color { 0, 0, 0, 0 };
    }

    struct NamedColor
    {
        std::string_view name;
        Color color;
    };
    static constexpr NamedColor kNames[] = {
        { "black", { 0x00, 0x00, 0x00, 255 } },   { "silver", { 0xC0, 0xC0, 0xC0, 255 } },
        { "gray", { 0x80, 0x80, 0x80, 255 } },    { "grey", { 0x80, 0x80, 0x80, 255 } },
        { "white", { 0xFF, 0xFF, 0xFF, 255 } },   { "maroon", { 0x80, 0x00, 0x00, 255 } },
        { "red", { 0xFF, 0x00, 0x00, 255 } },     { "purple", { 0x80, 0x00, 0x80, 255 } },
        { "fuchsia", { 0xFF, 0x00, 0xFF, 255 } }, { "magenta", { 0xFF, 0x00, 0xFF, 255 } },
        { "green", { 0x00, 0x80, 0x00, 255 } },   { "lime", { 0x00, 0xFF, 0x00, 255 } },
        { "olive", { 0x80, 0x80, 0x00, 255 } },   { "yellow", { 0xFF, 0xFF, 0x00, 255 } },
        { "navy", { 0x00, 0x00, 0x80, 255 } },    { "blue", { 0x00, 0x00, 0xFF, 255 } },
        { "teal", { 0x00, 0x80, 0x80, 255 } },    { "aqua", { 0x00, 0xFF, 0xFF, 255 } },
        { "cyan", { 0x00, 0xFF, 0xFF, 255 } },    { "orange", { 0xFF, 0xA5, 0x00, 255 } },
    };
    for ( const NamedColor& named : kNames )
    {
        if ( text == named.name )
        {
            return named.color;
        }
    }

    if ( text.front() == '#' )
    {
        std::vector< int > digits;
        for ( std::size_t i = 1; i < text.size(); ++i )
        {
            const int digit = hexDigit( text[ i ] );
            if ( digit < 0 )
            {
                return std::nullopt;
            }
            digits.push_back( digit );
        }
        if ( digits.size() == 3 || digits.size() == 4 )
        {
            Color color;
            color.red = static_cast< std::uint8_t >( digits[ 0 ] * 17 );
            color.green = static_cast< std::uint8_t >( digits[ 1 ] * 17 );
            color.blue = static_cast< std::uint8_t >( digits[ 2 ] * 17 );
            color.alpha = digits.size() == 4 ? static_cast< std::uint8_t >( digits[ 3 ] * 17 ) : 255;
            return color;
        }
        if ( digits.size() == 6 || digits.size() == 8 )
        {
            Color color;
            color.red = static_cast< std::uint8_t >( digits[ 0 ] * 16 + digits[ 1 ] );
            color.green = static_cast< std::uint8_t >( digits[ 2 ] * 16 + digits[ 3 ] );
            color.blue = static_cast< std::uint8_t >( digits[ 4 ] * 16 + digits[ 5 ] );
            color.alpha = digits.size() == 8 ? static_cast< std::uint8_t >( digits[ 6 ] * 16 + digits[ 7 ] ) : 255;
            return color;
        }
        return std::nullopt;
    }

    const bool withAlpha = text.rfind( "rgba(", 0 ) == 0;
    if ( !withAlpha && text.rfind( "rgb(", 0 ) != 0 )
    {
        return std::nullopt;
    }

    const std::size_t open = text.find( '(' );
    const std::size_t close = text.rfind( ')' );
    if ( open == std::string_view::npos || close == std::string_view::npos || close < open )
    {
        return std::nullopt;
    }

    std::vector< double > parts;
    std::string_view body = text.substr( open + 1, close - open - 1 );
    while ( !body.empty() )
    {
        const std::size_t comma = body.find( ',' );
        const std::string_view part = trimmed( body.substr( 0, comma ) );
        if ( part.empty() )
        {
            return std::nullopt;
        }
        if ( part.back() == '%' )
        {
            const auto number = parseNumber( part.substr( 0, part.size() - 1 ) );
            if ( !number )
            {
                return std::nullopt;
            }
            parts.push_back( *number * 255.0 / 100.0 );
        }
        else
        {
            const auto number = parseNumber( part );
            if ( !number )
            {
                return std::nullopt;
            }
            parts.push_back( *number );
        }
        if ( comma == std::string_view::npos )
        {
            break;
        }
        body.remove_prefix( comma + 1 );
    }

    if ( parts.size() != 3 && parts.size() != 4 )
    {
        return std::nullopt;
    }

    Color color;
    color.red = channel( parts[ 0 ] );
    color.green = channel( parts[ 1 ] );
    color.blue = channel( parts[ 2 ] );
    if ( parts.size() == 4 )
    {
        const double alpha = parts[ 3 ] <= 1.0 && parts[ 3 ] >= 0.0 ? parts[ 3 ] * 255.0 : parts[ 3 ];
        color.alpha = channel( alpha );
    }
    return color;
}

}  // namespace Lingmo::render
