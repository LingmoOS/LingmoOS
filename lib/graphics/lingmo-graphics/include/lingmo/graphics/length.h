// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <string_view>

namespace Lingmo::render
{

// A CSS length. Percentages resolve against a supplied basis; em and rem
// against a supplied font size (rem uses the root size, which reference
// widgets approximate with the element's).
struct Length
{
    enum class Unit
    {
        None,
        Pixels,
        Percent,
        Em,
        Rem,
    };

    double value = 0;
    Unit unit = Unit::None;

    static std::optional< Length > parse( std::string_view text );

    double resolve( double basis = 0, double fontSize = 0 ) const;

    bool operator==( const Length& ) const = default;
};

}  // namespace Lingmo::render
