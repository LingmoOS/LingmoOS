// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Lingmo::render
{

// An ARGB8888 image produced by the software canvas.
class Image
{
public:
    Image() = default;
    Image( int width, int height );

    int width() const { return m_width; }
    int height() const { return m_height; }
    bool isEmpty() const { return m_width <= 0 || m_height <= 0; }

    std::uint32_t pixel( int x, int y ) const;
    const std::vector< std::uint32_t >& pixels() const { return m_pixels; }

    bool savePng( const std::string& path, std::string* error = nullptr ) const;

private:
    int m_width = 0;
    int m_height = 0;
    std::vector< std::uint32_t > m_pixels;

    friend class Canvas;
};

}  // namespace Lingmo::render
