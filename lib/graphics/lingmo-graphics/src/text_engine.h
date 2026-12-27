// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace Lingmo::render
{

// FreeType-backed text rasterisation for the software canvas.
class TextEngine
{
public:
    using Glyph = std::function< void( int x, int y, const std::uint8_t* bitmap, int pitch, int width, int height ) >;

    TextEngine();
    ~TextEngine();

    TextEngine( const TextEngine& ) = delete;
    TextEngine& operator=( const TextEngine& ) = delete;

    bool valid() const;

    double measure( std::string_view text, double pixelSize, int weight, int scale );
    double ascent( double pixelSize, int weight, int scale );
    double descent( double pixelSize, int weight, int scale );

    void rasterize( std::string_view text,
                    double pixelSize,
                    int weight,
                    int scale,
                    double x,
                    double baseline,
                    const Glyph& glyph );

private:
    struct Impl;
    std::unique_ptr< Impl > m_impl;
};

}  // namespace Lingmo::render
