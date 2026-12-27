// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/canvas.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "text_engine.h"

namespace Lingmo::render
{

namespace
{

double
roundedRectDistance( double px, double py, const Rect& rect, double radius )
{
    const double halfWidth = rect.width / 2.0;
    const double halfHeight = rect.height / 2.0;
    radius = std::clamp( radius, 0.0, std::min( halfWidth, halfHeight ) );
    const double centerX = rect.x + halfWidth;
    const double centerY = rect.y + halfHeight;

    const double qx = std::abs( px - centerX ) - ( halfWidth - radius );
    const double qy = std::abs( py - centerY ) - ( halfHeight - radius );
    const double outside = std::hypot( std::max( qx, 0.0 ), std::max( qy, 0.0 ) );
    const double inside = std::min( std::max( qx, qy ), 0.0 );
    return outside + inside - radius;
}

double
segmentDistance( double px, double py, double x1, double y1, double x2, double y2 )
{
    const double dx = x2 - x1;
    const double dy = y2 - y1;
    const double lengthSquared = dx * dx + dy * dy;
    if ( lengthSquared <= 0 )
    {
        return std::hypot( px - x1, py - y1 );
    }
    const double t = std::clamp( ( ( px - x1 ) * dx + ( py - y1 ) * dy ) / lengthSquared, 0.0, 1.0 );
    return std::hypot( px - ( x1 + t * dx ), py - ( y1 + t * dy ) );
}

}  // namespace

Canvas::Canvas( int width, int height, int supersample )
    : Canvas( width, height, supersample, 1.0 )
{
}

Canvas::Canvas( int width, int height, int supersample, double renderScale )
    : m_width( std::max( 0, width ) )
    , m_height( std::max( 0, height ) )
    , m_supersample( std::clamp( supersample, 1, 8 ) )
    , m_renderScale( std::clamp( int( std::ceil( renderScale ) ), 1, 4 ) )
    , m_scale( m_supersample * m_renderScale )
{
    m_pixels.assign( std::size_t( m_width ) * std::size_t( m_height ) * std::size_t( m_scale ) * std::size_t( m_scale ),
                     0 );
    m_text = std::make_unique< TextEngine >();
}

Canvas::~Canvas() = default;

void
Canvas::clear( Color color )
{
    std::fill( m_pixels.begin(), m_pixels.end(), color.argb() );
    m_translucent = color.alpha < 255;
}

void
Canvas::setOrigin( double x, double y )
{
    m_originX = x;
    m_originY = y;
}

void
Canvas::blend( int x, int y, Color color )
{
    const int width = m_width * m_scale;
    const int height = m_height * m_scale;
    if ( x < 0 || y < 0 || x >= width || y >= height || color.alpha == 0 )
    {
        return;
    }

    std::uint32_t& destination = m_pixels[ std::size_t( y ) * std::size_t( width ) + std::size_t( x ) ];
    // Opaque paint and paint over transparency need no channel mixing.
    if ( color.alpha == 255 || ( destination >> 24 ) == 0 )
    {
        destination = color.argb();
        if ( color.alpha < 255 )
        {
            m_translucent = true;
        }
        return;
    }

    const double sourceAlpha = double( color.alpha ) / 255.0;
    const double destinationAlpha = double( destination >> 24 ) / 255.0;
    const double alpha = sourceAlpha + destinationAlpha * ( 1.0 - sourceAlpha );
    if ( alpha <= 0.0 )
    {
        destination = 0;
        return;
    }

    const auto mix = [ & ]( std::uint8_t source, std::uint8_t target )
    {
        const double value
            = ( double( source ) * sourceAlpha + double( target ) * destinationAlpha * ( 1.0 - sourceAlpha ) ) / alpha;
        return static_cast< std::uint8_t >( std::clamp( value, 0.0, 255.0 ) );
    };

    destination = ( std::uint32_t( std::uint8_t( std::lround( alpha * 255.0 ) ) ) << 24 )
        | ( std::uint32_t( mix( color.red, std::uint8_t( destination >> 16 ) ) ) << 16 )
        | ( std::uint32_t( mix( color.green, std::uint8_t( destination >> 8 ) ) ) << 8 )
        | std::uint32_t( mix( color.blue, std::uint8_t( destination ) ) );
    if ( ( destination >> 24 ) < 255 )
    {
        m_translucent = true;
    }
}

void
Canvas::fillRect( const Rect& rect, Color color )
{
    const double scale = double( m_scale );
    const int x0 = std::max( 0, int( std::floor( ( rect.x - m_originX ) * scale ) ) );
    const int y0 = std::max( 0, int( std::floor( ( rect.y - m_originY ) * scale ) ) );
    const int x1 = std::min( m_width * m_scale, int( std::ceil( ( rect.right() - m_originX ) * scale ) ) );
    const int y1 = std::min( m_height * m_scale, int( std::ceil( ( rect.bottom() - m_originY ) * scale ) ) );
    for ( int y = y0; y < y1; ++y )
    {
        for ( int x = x0; x < x1; ++x )
        {
            blend( x, y, color );
        }
    }
}

void
Canvas::fillRoundedRect( const Rect& rect, double radius, Color color )
{
    const double scale = double( m_scale );
    Rect scaled { ( rect.x - m_originX ) * scale,
                  ( rect.y - m_originY ) * scale,
                  rect.width * scale,
                  rect.height * scale };
    const int x0 = std::max( 0, int( std::floor( scaled.x ) ) - 1 );
    const int y0 = std::max( 0, int( std::floor( scaled.y ) ) - 1 );
    const int x1 = std::min( m_width * m_scale, int( std::ceil( scaled.right() ) ) + 1 );
    const int y1 = std::min( m_height * m_scale, int( std::ceil( scaled.bottom() ) ) + 1 );
    const double halfWidth = scaled.width / 2.0;
    const double halfHeight = scaled.height / 2.0;
    const double centerX = scaled.x + halfWidth;
    const double centerY = scaled.y + halfHeight;
    const double cornerRadius = std::clamp( radius * scale, 0.0, std::min( halfWidth, halfHeight ) );
    const double straightX = halfWidth - cornerRadius;
    const double straightY = halfHeight - cornerRadius;
    for ( int y = y0; y < y1; ++y )
    {
        for ( int x = x0; x < x1; ++x )
        {
            const double px = x + 0.5;
            const double py = y + 0.5;
            const double dx = std::abs( px - centerX );
            const double dy = std::abs( py - centerY );
            if ( dx > halfWidth || dy > halfHeight )
            {
                continue;
            }
            // Only the corner squares need the exact distance; every other
            // pixel inside the bounds is covered.
            if ( dx > straightX && dy > straightY
                 && roundedRectDistance( px, py, scaled, cornerRadius ) > 0 )
            {
                continue;
            }
            blend( x, y, color );
        }
    }
}

void
Canvas::fillCircleInRoundedRect( const Rect& clip,
                                 double clip_radius,
                                 double center_x,
                                 double center_y,
                                 double radius,
                                 Color color )
{
    if ( radius <= 0.0 || clip.width <= 0.0 || clip.height <= 0.0 || color.alpha == 0 )
    {
        return;
    }

    const double scale = double( m_scale );
    const Rect scaledClip { clip.x * scale, clip.y * scale, clip.width * scale, clip.height * scale };
    const double centerX = center_x * scale;
    const double centerY = center_y * scale;
    const double scaledRadius = radius * scale;

    const int x0 = std::max( 0, int( std::floor( scaledClip.x ) ) );
    const int y0 = std::max( 0, int( std::floor( scaledClip.y ) ) );
    const int x1 = std::min( m_width * m_scale, int( std::ceil( scaledClip.right() ) ) );
    const int y1 = std::min( m_height * m_scale, int( std::ceil( scaledClip.bottom() ) ) );

    for ( int y = y0; y < y1; ++y )
    {
        for ( int x = x0; x < x1; ++x )
        {
            if ( roundedRectDistance( x + 0.5, y + 0.5, scaledClip, clip_radius * scale ) > 0.0 )
            {
                continue;
            }
            if ( std::hypot( ( x + 0.5 ) - centerX, ( y + 0.5 ) - centerY ) <= scaledRadius )
            {
                blend( x, y, color );
            }
        }
    }
}

void
Canvas::fillShadow( const Rect& rect,
                    double radius,
                    double offset_x,
                    double offset_y,
                    double blur,
                    double spread,
                    Color color )
{
    if ( color.alpha == 0 )
    {
        return;
    }

    const double scale = double( m_scale );
    const Rect shadow { rect.x + offset_x - spread,
                        rect.y + offset_y - spread,
                        rect.width + spread * 2.0,
                        rect.height + spread * 2.0 };
    if ( shadow.width <= 0.0 || shadow.height <= 0.0 )
    {
        return;
    }
    const Rect scaled { ( shadow.x - m_originX ) * scale,
                        ( shadow.y - m_originY ) * scale,
                        shadow.width * scale,
                        shadow.height * scale };
    const double shadowRadius = std::max( 0.0, radius + spread ) * scale;
    const double softness = std::max( 0.0, blur * scale * 0.5 );
    const double padding = softness + 1.0;

    const int x0 = std::max( 0, int( std::floor( scaled.x - padding ) ) );
    const int y0 = std::max( 0, int( std::floor( scaled.y - padding ) ) );
    const int x1 = std::min( m_width * m_scale, int( std::ceil( scaled.right() + padding ) ) );
    const int y1 = std::min( m_height * m_scale, int( std::ceil( scaled.bottom() + padding ) ) );

    for ( int y = y0; y < y1; ++y )
    {
        for ( int x = x0; x < x1; ++x )
        {
            const double distance = roundedRectDistance( x + 0.5, y + 0.5, scaled, shadowRadius );
            double coverage = 0.0;
            if ( softness <= 0.0 )
            {
                coverage = distance <= 0.0 ? 1.0 : 0.0;
            }
            else
            {
                const double t = std::clamp( 0.5 - distance / ( softness * 2.0 ), 0.0, 1.0 );
                coverage = t * t * ( 3.0 - 2.0 * t );
            }
            if ( coverage <= 0.0 )
            {
                continue;
            }
            Color ink = color;
            ink.alpha = std::uint8_t( std::clamp( std::lround( double( color.alpha ) * coverage ), 0L, 255L ) );
            blend( x, y, ink );
        }
    }
}

void
Canvas::fillInsetShadow( const Rect& rect,
                         double radius,
                         double offset_x,
                         double offset_y,
                         double blur,
                         double spread,
                         Color color )
{
    if ( color.alpha == 0 )
    {
        return;
    }

    const Rect inner { rect.x + offset_x + spread,
                       rect.y + offset_y + spread,
                       rect.width - spread * 2.0,
                       rect.height - spread * 2.0 };
    if ( inner.width <= 0.0 || inner.height <= 0.0 )
    {
        return;
    }

    const double scale = double( m_scale );
    const Rect scaled { ( rect.x - m_originX ) * scale,
                        ( rect.y - m_originY ) * scale,
                        rect.width * scale,
                        rect.height * scale };
    const Rect scaledInner { ( inner.x - m_originX ) * scale,
                             ( inner.y - m_originY ) * scale,
                             inner.width * scale,
                             inner.height * scale };
    const double outerRadius = radius * scale;
    const double innerRadius = std::max( 0.0, radius - spread ) * scale;
    const double softness = std::max( 0.0, blur * scale * 0.5 );
    const double padding = softness + 1.0;

    const int x0 = std::max( 0, int( std::floor( scaled.x - padding ) ) );
    const int y0 = std::max( 0, int( std::floor( scaled.y - padding ) ) );
    const int x1 = std::min( m_width * m_scale, int( std::ceil( scaled.right() + padding ) ) );
    const int y1 = std::min( m_height * m_scale, int( std::ceil( scaled.bottom() + padding ) ) );

    for ( int y = y0; y < y1; ++y )
    {
        for ( int x = x0; x < x1; ++x )
        {
            // The shadow only paints inside the element's own rounded shape.
            if ( roundedRectDistance( x + 0.5, y + 0.5, scaled, outerRadius ) > 0.0 )
            {
                continue;
            }
            const double distance = roundedRectDistance( x + 0.5, y + 0.5, scaledInner, innerRadius );
            if ( distance <= 0.0 )
            {
                continue;
            }
            double coverage = 1.0;
            if ( softness > 0.0 )
            {
                const double t = std::clamp( distance / ( softness * 2.0 ), 0.0, 1.0 );
                coverage = t * t * ( 3.0 - 2.0 * t );
            }
            if ( coverage <= 0.0 )
            {
                continue;
            }
            Color ink = color;
            ink.alpha = std::uint8_t( std::clamp( std::lround( double( color.alpha ) * coverage ), 0L, 255L ) );
            blend( x, y, ink );
        }
    }
}

void
Canvas::drawImageTransformed( const Image& source,
                              const Rect& sourceLogical,
                              const std::array< double, 6 >& matrix,
                              double opacity )
{
    if ( source.isEmpty() || sourceLogical.width <= 0.0 || sourceLogical.height <= 0.0 || opacity <= 0.0 )
    {
        return;
    }

    const double a = matrix[ 0 ];
    const double b = matrix[ 1 ];
    const double c = matrix[ 2 ];
    const double d = matrix[ 3 ];
    const double e = matrix[ 4 ];
    const double f = matrix[ 5 ];
    const double determinant = a * d - b * c;
    if ( std::abs( determinant ) < 1e-12 )
    {
        return;
    }

    // Transformed bounding box of the source rectangle in canvas coordinates.
    const std::array< double, 4 > xs { sourceLogical.x, sourceLogical.right(), sourceLogical.right(), sourceLogical.x };
    const std::array< double, 4 > ys { sourceLogical.y, sourceLogical.y, sourceLogical.bottom(), sourceLogical.bottom() };
    double minX = xs[ 0 ];
    double maxX = xs[ 0 ];
    double minY = ys[ 0 ];
    double maxY = ys[ 0 ];
    for ( std::size_t i = 0; i < xs.size(); ++i )
    {
        const double x = a * xs[ i ] + c * ys[ i ] + e;
        const double y = b * xs[ i ] + d * ys[ i ] + f;
        minX = std::min( minX, x );
        maxX = std::max( maxX, x );
        minY = std::min( minY, y );
        maxY = std::max( maxY, y );
    }

    const double scale = double( m_scale );
    const int x0 = std::max( 0, int( std::floor( ( minX - m_originX ) * scale ) ) );
    const int y0 = std::max( 0, int( std::floor( ( minY - m_originY ) * scale ) ) );
    const int x1 = std::min( m_width * m_scale, int( std::ceil( ( maxX - m_originX ) * scale ) ) );
    const int y1 = std::min( m_height * m_scale, int( std::ceil( ( maxY - m_originY ) * scale ) ) );

    const double pixelRatioX = double( source.width() ) / sourceLogical.width;
    const double pixelRatioY = double( source.height() ) / sourceLogical.height;
    const double inverse = 1.0 / determinant;

    for ( int y = y0; y < y1; ++y )
    {
        for ( int x = x0; x < x1; ++x )
        {
            // Map the device pixel centre back to logical canvas coordinates.
            const double canvasX = m_originX + ( x + 0.5 ) / scale;
            const double canvasY = m_originY + ( y + 0.5 ) / scale;
            const double dx = canvasX - e;
            const double dy = canvasY - f;
            const double sourceX = ( d * dx - c * dy ) * inverse;
            const double sourceY = ( -b * dx + a * dy ) * inverse;
            if ( sourceX < sourceLogical.x || sourceX > sourceLogical.right() || sourceY < sourceLogical.y
                 || sourceY > sourceLogical.bottom() )
            {
                continue;
            }

            // Bilinear sample in image pixels, with half-pixel centres.
            const double imageX = std::clamp( ( sourceX - sourceLogical.x ) * pixelRatioX - 0.5,
                                              0.0,
                                              double( source.width() - 1 ) );
            const double imageY = std::clamp( ( sourceY - sourceLogical.y ) * pixelRatioY - 0.5,
                                              0.0,
                                              double( source.height() - 1 ) );
            const int ix = int( std::floor( imageX ) );
            const int iy = int( std::floor( imageY ) );
            const int ix2 = std::min( ix + 1, source.width() - 1 );
            const int iy2 = std::min( iy + 1, source.height() - 1 );
            const double fx = imageX - ix;
            const double fy = imageY - iy;

            const std::uint32_t p00 = source.pixel( ix, iy );
            const std::uint32_t p10 = source.pixel( ix2, iy );
            const std::uint32_t p01 = source.pixel( ix, iy2 );
            const std::uint32_t p11 = source.pixel( ix2, iy2 );
            const std::array< double, 4 > weights { ( 1.0 - fx ) * ( 1.0 - fy ),
                                                    fx * ( 1.0 - fy ),
                                                    ( 1.0 - fx ) * fy,
                                                    fx * fy };
            const std::array< std::uint32_t, 4 > samples { p00, p10, p01, p11 };
            // Interpolate premultiplied colour so transparent edges do not
            // darken the result.
            double alphaSum = 0;
            double redSum = 0;
            double greenSum = 0;
            double blueSum = 0;
            for ( std::size_t i = 0; i < samples.size(); ++i )
            {
                const double alpha = double( samples[ i ] >> 24 ) * weights[ i ];
                alphaSum += alpha;
                redSum += double( ( samples[ i ] >> 16 ) & 0xFF ) * alpha;
                greenSum += double( ( samples[ i ] >> 8 ) & 0xFF ) * alpha;
                blueSum += double( samples[ i ] & 0xFF ) * alpha;
            }
            if ( alphaSum <= 0.0 )
            {
                continue;
            }

            Color ink { std::uint8_t( std::clamp( std::lround( redSum / alphaSum ), 0L, 255L ) ),
                        std::uint8_t( std::clamp( std::lround( greenSum / alphaSum ), 0L, 255L ) ),
                        std::uint8_t( std::clamp( std::lround( blueSum / alphaSum ), 0L, 255L ) ),
                        std::uint8_t( std::clamp( std::lround( alphaSum * opacity ), 0L, 255L ) ) };
            blend( x, y, ink );
        }
    }
}

void
Canvas::strokeRoundedRect( const Rect& rect, double radius, double thickness, Color color )
{
    if ( thickness <= 0 )
    {
        return;
    }
    const double scale = double( m_scale );
    Rect scaled { ( rect.x - m_originX ) * scale,
                  ( rect.y - m_originY ) * scale,
                  rect.width * scale,
                  rect.height * scale };
    const double half = thickness * scale / 2.0;
    const int x0 = std::max( 0, int( std::floor( scaled.x - half ) ) - 1 );
    const int y0 = std::max( 0, int( std::floor( scaled.y - half ) ) - 1 );
    const int x1 = std::min( m_width * m_scale, int( std::ceil( scaled.right() + half ) ) + 1 );
    const int y1 = std::min( m_height * m_scale, int( std::ceil( scaled.bottom() + half ) ) + 1 );
    for ( int y = y0; y < y1; ++y )
    {
        for ( int x = x0; x < x1; ++x )
        {
            if ( std::abs( roundedRectDistance( x + 0.5, y + 0.5, scaled, radius * scale ) ) <= half )
            {
                blend( x, y, color );
            }
        }
    }
}

void
Canvas::strokeArc( double center_x,
                   double center_y,
                   double radius,
                   double start_angle,
                   double end_angle,
                   double thickness,
                   Color color )
{
    if ( radius <= 0.0 || thickness <= 0.0 || color.alpha == 0 )
    {
        return;
    }

    const double scale = double( m_scale );
    const double scaledRadius = radius * scale;
    const double half = thickness * scale / 2.0;
    const double centerX = center_x * scale;
    const double centerY = center_y * scale;

    const int x0 = std::max( 0, int( std::floor( centerX - scaledRadius - half ) ) );
    const int y0 = std::max( 0, int( std::floor( centerY - scaledRadius - half ) ) );
    const int x1 = std::min( m_width * m_scale, int( std::ceil( centerX + scaledRadius + half ) ) );
    const int y1 = std::min( m_height * m_scale, int( std::ceil( centerY + scaledRadius + half ) ) );

    constexpr double kTwoPi = 6.283185307179586;
    const auto normalize = []( double angle )
    {
        while ( angle < 0.0 )
        {
            angle += kTwoPi;
        }
        while ( angle >= kTwoPi )
        {
            angle -= kTwoPi;
        }
        return angle;
    };
    const double from = normalize( start_angle );
    const double to = normalize( end_angle );

    for ( int y = y0; y < y1; ++y )
    {
        for ( int x = x0; x < x1; ++x )
        {
            const double dx = ( x + 0.5 ) - centerX;
            const double dy = ( y + 0.5 ) - centerY;
            if ( std::abs( std::hypot( dx, dy ) - scaledRadius ) > half )
            {
                continue;
            }
            const double angle = normalize( std::atan2( dy, dx ) );
            const bool inside = from <= to ? ( angle >= from && angle <= to ) : ( angle >= from || angle <= to );
            if ( inside )
            {
                blend( x, y, color );
            }
        }
    }
}

void
Canvas::drawLine( double x1, double y1, double x2, double y2, double thickness, Color color )
{
    if ( thickness <= 0 )
    {
        return;
    }
    const double scale = double( m_scale );
    const double startX = ( x1 - m_originX ) * scale;
    const double startY = ( y1 - m_originY ) * scale;
    const double endX = ( x2 - m_originX ) * scale;
    const double endY = ( y2 - m_originY ) * scale;
    const double half = thickness * scale / 2.0;

    const int left = std::max( 0, int( std::floor( std::min( startX, endX ) - half ) ) - 1 );
    const int top = std::max( 0, int( std::floor( std::min( startY, endY ) - half ) ) - 1 );
    const int right = std::min( m_width * m_scale, int( std::ceil( std::max( startX, endX ) + half ) ) + 1 );
    const int bottom = std::min( m_height * m_scale, int( std::ceil( std::max( startY, endY ) + half ) ) + 1 );
    for ( int y = top; y < bottom; ++y )
    {
        for ( int x = left; x < right; ++x )
        {
            if ( segmentDistance( x + 0.5, y + 0.5, startX, startY, endX, endY ) <= half )
            {
                blend( x, y, color );
            }
        }
    }
}

void
Canvas::drawText( double x, double baseline, std::string_view text, double pixelSize, Color color, int weight )
{
    if ( !m_text || text.empty() )
    {
        return;
    }
    m_text->rasterize( text,
                       pixelSize,
                       weight,
                       m_scale,
                       x - m_originX,
                       baseline - m_originY,
                       [ & ]( int glyphX, int glyphY, const std::uint8_t* bitmap, int pitch, int width, int height )
                       {
                           for ( int row = 0; row < height; ++row )
                           {
                               for ( int column = 0; column < width; ++column )
                               {
                                   const std::uint8_t coverage = bitmap[ row * pitch + column ];
                                   if ( coverage == 0 )
                                   {
                                       continue;
                                   }
                                   Color ink = color;
                                   ink.alpha = std::uint8_t( ( unsigned( color.alpha ) * coverage ) / 255 );
                                   blend( glyphX + column, glyphY + row, ink );
                               }
                           }
                       } );
}

double
Canvas::measureText( std::string_view text, double pixelSize, int weight ) const
{
    if ( !m_text || text.empty() )
    {
        return 0;
    }
    return m_text->measure( text, pixelSize, weight, m_scale );
}

double
Canvas::ascent( double pixelSize, int weight ) const
{
    if ( !m_text )
    {
        return pixelSize * 0.8;
    }
    return m_text->ascent( pixelSize, weight, m_scale );
}

double
Canvas::descent( double pixelSize, int weight ) const
{
    if ( !m_text )
    {
        return pixelSize * 0.2;
    }
    return m_text->descent( pixelSize, weight, m_scale );
}

Image
Canvas::image() const
{
    Image result( m_width * m_renderScale, m_height * m_renderScale );
    const int scale = m_supersample;
    const int stride = m_width * m_scale;
    const int outputWidth = m_width * m_renderScale;
    const std::uint64_t samples = std::uint64_t( scale ) * std::uint64_t( scale );
    const bool opaque = !m_translucent;
    for ( int y = 0; y < result.height(); ++y )
    {
        for ( int x = 0; x < outputWidth; ++x )
        {
            std::uint64_t red = 0;
            std::uint64_t green = 0;
            std::uint64_t blue = 0;
            std::uint64_t alpha = 0;
            for ( int dy = 0; dy < scale; ++dy )
            {
                for ( int dx = 0; dx < scale; ++dx )
                {
                    const std::uint32_t value = m_pixels[ std::size_t( y * scale + dy ) * std::size_t( stride )
                                                          + std::size_t( x * scale + dx ) ];
                    if ( opaque )
                    {
                        red += ( value >> 16 ) & 0xFF;
                        green += ( value >> 8 ) & 0xFF;
                        blue += value & 0xFF;
                    }
                    else
                    {
                        const std::uint64_t sampleAlpha = value >> 24;
                        alpha += sampleAlpha;
                        red += ( ( value >> 16 ) & 0xFF ) * sampleAlpha;
                        green += ( ( value >> 8 ) & 0xFF ) * sampleAlpha;
                        blue += ( value & 0xFF ) * sampleAlpha;
                    }
                }
            }
            std::uint32_t output;
            if ( opaque )
            {
                output = 0xFF000000u | ( std::uint32_t( red / samples ) << 16 )
                    | ( std::uint32_t( green / samples ) << 8 ) | std::uint32_t( blue / samples );
            }
            else
            {
                // Average premultiplied colour so transparent supersamples do
                // not darken edges into a jagged fringe.
                const std::uint64_t outputAlpha = alpha / samples;
                const std::uint64_t outputRed = alpha > 0 ? red / alpha : 0;
                const std::uint64_t outputGreen = alpha > 0 ? green / alpha : 0;
                const std::uint64_t outputBlue = alpha > 0 ? blue / alpha : 0;
                output = ( std::uint32_t( outputAlpha ) << 24 ) | ( std::uint32_t( outputRed ) << 16 )
                    | ( std::uint32_t( outputGreen ) << 8 ) | std::uint32_t( outputBlue );
            }
            result.m_pixels[ std::size_t( y ) * std::size_t( outputWidth ) + std::size_t( x ) ] = output;
        }
    }
    return result;
}

}  // namespace Lingmo::render
