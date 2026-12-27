// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// libFuzzer entry point for the style sheet parser. Build with
// -DLINGMO_GRAPHICS_BUILD_FUZZER=ON.

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "lingmo/graphics/style_sheet.h"

extern "C" int
LLVMFuzzerTestOneInput( const std::uint8_t* data, std::size_t size )
{
    if ( size > 1024 * 1024 )
    {
        return 0;
    }
    const std::string_view text( reinterpret_cast< const char* >( data ), size );
    const auto parsed = Lingmo::render::StyleSheet::parse( text );
    for ( const auto& rule : parsed.sheet.rules() )
    {
        for ( const auto& declaration : rule.declarations )
        {
            (void)declaration.value.size();
        }
    }
    return 0;
}
