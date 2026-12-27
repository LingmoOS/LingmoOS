// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <memory>
#include <string_view>
#include <vector>

#include "lingmo/graphics/color.h"
#include "lingmo/graphics/image.h"
#include "lingmo/graphics/rect.h"

namespace Lingmo::render
{

class TextEngine;

// A small software canvas for the reference widgets. Drawing happens at a
// supersampled resolution and is downsampled by image(), which keeps edges
// smooth without a GPU.
class Canvas
{
public:
    explicit Canvas( int width, int height, int supersample = 3 );
    Canvas( int width, int height, int supersample, double renderScale );
    ~Canvas();

    Canvas( const Canvas& ) = delete;
    Canvas& operator=( const Canvas& ) = delete;

    int width() const { return m_width; }
    int height() const { return m_height; }
    int supersample() const { return m_supersample; }
    int renderScale() const { return m_renderScale; }

    // Shifts the logical origin used by all drawing calls. Painting a subtree
    // into an offscreen canvas keeps its absolute widget bounds thanks to this.
    void setOrigin( double x, double y );

    void clear( Color color );
    void fillRect( const Rect& rect, Color color );
    void fillRoundedRect( const Rect& rect, double radius, Color color );
    // A circle clipped to a rounded rectangle, used for BeerCSS-style waves.
    void fillCircleInRoundedRect( const Rect& clip,
                                  double clip_radius,
                                  double center_x,
                                  double center_y,
                                  double radius,
                                  Color color );
    // A soft drop shadow behind `rect`: the shape is offset, expanded by
    // `spread` and faded over `blur` pixels.
    void fillShadow( const Rect& rect,
                     double radius,
                     double offset_x,
                     double offset_y,
                     double blur,
                     double spread,
                     Color color );
    // An inner shadow clipped to the rounded rectangle. The shadow shape is
    // offset, shrunk by `spread` and faded over `blur` pixels towards the
    // centre, as with an inset `box-shadow`.
    void fillInsetShadow( const Rect& rect,
                          double radius,
                          double offset_x,
                          double offset_y,
                          double blur,
                          double spread,
                          Color color );
    // Blits `image` with the affine matrix `m` (a, b, c, d, e, f) mapping
    // logical source coordinates of `sourceLogical` to logical canvas
    // coordinates. `opacity` scales the sampled alpha.
    void drawImageTransformed( const Image& image,
                               const Rect& sourceLogical,
                               const std::array< double, 6 >& matrix,
                               double opacity = 1.0 );
    void strokeRoundedRect( const Rect& rect, double radius, double thickness, Color color );
    // Strokes a circular arc; angles are radians and grow clockwise because the
    // y axis points down.
    void strokeArc( double center_x,
                    double center_y,
                    double radius,
                    double start_angle,
                    double end_angle,
                    double thickness,
                    Color color );
    void drawLine( double x1, double y1, double x2, double y2, double thickness, Color color );
    void drawText( double x, double baseline, std::string_view text, double pixelSize, Color color, int weight = 400 );

    double measureText( std::string_view text, double pixelSize, int weight = 400 ) const;
    double ascent( double pixelSize, int weight = 400 ) const;
    double descent( double pixelSize, int weight = 400 ) const;

    Image image() const;

private:
    void blend( int x, int y, Color color );
    int m_width = 0;
    int m_height = 0;
    int m_supersample = 1;
    int m_renderScale = 1;
    int m_scale = 1;
    double m_originX = 0;
    double m_originY = 0;
    // Tracks whether any pixel ended up translucent; opaque canvases take a
    // cheaper downsampling path in image().
    bool m_translucent = true;
    std::vector< std::uint32_t > m_pixels;
    std::unique_ptr< TextEngine > m_text;
};

}  // namespace Lingmo::render
