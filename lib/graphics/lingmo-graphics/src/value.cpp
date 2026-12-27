// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/value.h"

#include <cctype>
#include <cmath>
#include <cstdlib>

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

}  // namespace

std::optional< double >
parseNumber( std::string_view text )
{
    text = trimmed( text );
    if ( text.empty() )
    {
        return std::nullopt;
    }

    const std::string owned( text );
    char* end = nullptr;
    const double value = std::strtod( owned.c_str(), &end );
    if ( end == owned.c_str() || *end != '\0' || !std::isfinite( value ) )
    {
        return std::nullopt;
    }
    return value;
}

std::optional< int >
parseFontWeight( std::string_view text )
{
    text = trimmed( text );
    if ( text == "normal" )
    {
        return 400;
    }
    if ( text == "bold" )
    {
        return 700;
    }
    if ( text == "lighter" )
    {
        return 300;
    }
    if ( text == "bolder" )
    {
        return 700;
    }

    const auto number = parseNumber( text );
    if ( !number )
    {
        return std::nullopt;
    }
    const double rounded = std::round( *number );
    if ( rounded < 1 || rounded > 1000 )
    {
        return std::nullopt;
    }
    return static_cast< int >( rounded );
}

std::string
unquote( std::string_view text )
{
    text = trimmed( text );
    if ( text.size() >= 2
         && ( ( text.front() == '"' && text.back() == '"' ) || ( text.front() == '\'' && text.back() == '\'' ) ) )
    {
        text.remove_prefix( 1 );
        text.remove_suffix( 1 );
    }
    return std::string( text );
}

}  // namespace Lingmo::render
