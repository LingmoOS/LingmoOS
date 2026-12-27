// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/style_context.h"

#include <utility>

namespace Lingmo::render
{

StyleContext::StyleContext( const StyleSheet& sheet,
                            bool dark,
                            std::map< std::string, std::string > variables )
    : m_variables( std::move( variables ) )
{
    setSheet( sheet, dark );
}

void
StyleContext::setSheet( const StyleSheet& sheet, bool dark )
{
    m_sheet = sheet;
    m_dark = dark;
    rebuild();
}

void
StyleContext::setVariables( std::map< std::string, std::string > variables )
{
    if ( m_variables == variables )
    {
        return;
    }
    m_variables = std::move( variables );
    rebuild();
}

void
StyleContext::setReducedMotion( bool reduced )
{
    if ( m_reduced_motion == reduced )
    {
        return;
    }
    m_reduced_motion = reduced;
    rebuild();
}

void
StyleContext::rebuild()
{
    m_theme = Theme::fromStyleSheet( m_sheet, m_dark, m_variables );
    m_resolver = std::make_unique< StyleResolver >( m_sheet,
                                                    StyleNode::root( m_dark ),
                                                    m_reduced_motion,
                                                    m_variables );
    ++m_generation;
}

}  // namespace Lingmo::render
