// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/theme.h"

#include "lingmo/graphics/resolver.h"
#include "lingmo/graphics/value.h"

namespace Lingmo::render
{

Theme
Theme::fromStyleSheet( const StyleSheet& sheet,
                       bool dark,
                       const std::map< std::string, std::string >& overrides )
{
    const StyleNode root = StyleNode::root( dark );
    const StyleResolver resolver( sheet, root, false, overrides );
    Theme theme;
    theme.m_variables = resolver.variables();
    return theme;
}

std::optional< Color >
Theme::color( std::string_view name ) const
{
    const auto found = m_variables.find( std::string( name ) );
    if ( found == m_variables.end() )
    {
        return std::nullopt;
    }
    return Color::parse( found->second );
}

std::optional< Length >
Theme::length( std::string_view name ) const
{
    const auto found = m_variables.find( std::string( name ) );
    if ( found == m_variables.end() )
    {
        return std::nullopt;
    }
    return Length::parse( found->second );
}

std::optional< double >
Theme::number( std::string_view name ) const
{
    const auto found = m_variables.find( std::string( name ) );
    if ( found == m_variables.end() )
    {
        return std::nullopt;
    }
    return parseNumber( found->second );
}

std::optional< std::string >
Theme::text( std::string_view name ) const
{
    const auto found = m_variables.find( std::string( name ) );
    if ( found == m_variables.end() )
    {
        return std::nullopt;
    }
    return unquote( found->second );
}

bool
Theme::contains( std::string_view name ) const
{
    return m_variables.contains( std::string( name ) );
}

}  // namespace Lingmo::render
