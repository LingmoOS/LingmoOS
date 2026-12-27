// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/style_node.h"

namespace Lingmo::render
{

bool
StyleNode::hasClass( std::string_view name ) const
{
    for ( const std::string& value : classes )
    {
        if ( value == name )
        {
            return true;
        }
    }
    return false;
}

bool
StyleNode::hasState( std::string_view name ) const
{
    return states.contains( std::string( name ) );
}

bool
StyleNode::hasAttribute( std::string_view name ) const
{
    return attributes.contains( std::string( name ) );
}

StyleNode
StyleNode::root( bool dark )
{
    StyleNode node;
    node.states.insert( "root" );
    if ( dark )
    {
        node.classes.push_back( "dark" );
    }
    return node;
}

}  // namespace Lingmo::render
