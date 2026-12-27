// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace Lingmo::render
{

// An 8-bit straight-alpha colour.
struct Color
{
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    std::uint8_t alpha = 255;

    // Parses #rgb, #rgba, #rrggbb, #rrggbbaa, rgb() and rgba().
    static std::optional< Color > parse( std::string_view text );

    std::uint32_t argb() const;

    bool operator==( const Color& ) const = default;
};

}  // namespace Lingmo::render
