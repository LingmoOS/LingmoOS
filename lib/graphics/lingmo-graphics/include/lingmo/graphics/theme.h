// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "lingmo/graphics/color.h"
#include "lingmo/graphics/length.h"
#include "lingmo/graphics/style_sheet.h"

namespace Lingmo::render
{

// Typed access to the variables of a :root block. Names include the leading
// dashes, for example "--background".
class Theme
{
public:
    Theme() = default;

    static Theme fromStyleSheet( const StyleSheet& sheet,
                                 bool dark,
                                 const std::map< std::string, std::string >& overrides = {} );

    std::optional< Color > color( std::string_view name ) const;
    std::optional< Length > length( std::string_view name ) const;
    std::optional< double > number( std::string_view name ) const;
    std::optional< std::string > text( std::string_view name ) const;

    bool contains( std::string_view name ) const;
    const std::map< std::string, std::string >& variables() const { return m_variables; }

private:
    std::map< std::string, std::string > m_variables;
};

}  // namespace Lingmo::render
