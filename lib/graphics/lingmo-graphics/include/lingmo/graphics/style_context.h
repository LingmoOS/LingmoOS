// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>

#include "lingmo/graphics/resolver.h"
#include "lingmo/graphics/style_sheet.h"
#include "lingmo/graphics/theme.h"

namespace Lingmo::render
{

// Keeps a style sheet, its resolver and its theme alive together. Widgets use
// one context and never re-parse a sheet themselves.
class StyleContext
{
public:
    explicit StyleContext( const StyleSheet& sheet,
                           bool dark = false,
                           std::map< std::string, std::string > variables = {} );

    const StyleSheet& sheet() const { return m_sheet; }
    const Theme& theme() const { return m_theme; }
    const StyleResolver& resolver() const { return *m_resolver; }

    // Replaces the sheet, for example after a theme file changed. Widgets bound
    // to this context pick up the new styles on their next paint.
    void setSheet( const StyleSheet& sheet, bool dark = false );

    // Host variables such as the system accent. They take precedence over the
    // sheet's :root declarations in both light and dark mode.
    void setVariables( std::map< std::string, std::string > variables );
    const std::map< std::string, std::string >& variables() const { return m_variables; }

    // Evaluated by @media (prefers-reduced-motion: ...).
    void setReducedMotion( bool reduced );
    bool reducedMotion() const { return m_reduced_motion; }

    // Changes when the theme is rebuilt; widgets key their style cache on it.
    std::uint64_t generation() const { return m_generation; }

private:
    void rebuild();

    StyleSheet m_sheet;
    Theme m_theme;
    std::unique_ptr< StyleResolver > m_resolver;
    std::map< std::string, std::string > m_variables;
    bool m_dark = false;
    bool m_reduced_motion = false;
    std::uint64_t m_generation = 0;
};

}  // namespace Lingmo::render
