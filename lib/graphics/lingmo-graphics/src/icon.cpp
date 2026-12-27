// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/icon.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace Lingmo::render
{

namespace
{

constexpr double kPi = 3.141592653589793;

void
fillCircle( Canvas& canvas, double center_x, double center_y, double radius, Color color )
{
    if ( radius <= 0.0 )
    {
        return;
    }
    canvas.fillRoundedRect( { center_x - radius, center_y - radius, radius * 2.0, radius * 2.0 }, radius, color );
}

}  // namespace

std::optional< Icon >
iconFromName( std::string_view name )
{
    const std::string value( name );
    if ( value == "check" )
    {
        return Icon::Check;
    }
    if ( value == "close" )
    {
        return Icon::Close;
    }
    if ( value == "wifi" )
    {
        return Icon::Wifi;
    }
    if ( value == "bluetooth" )
    {
        return Icon::Bluetooth;
    }
    if ( value == "moon" || value == "night" )
    {
        return Icon::Moon;
    }
    return std::nullopt;
}

void
drawIcon( Canvas& canvas, Icon icon, const Rect& box, Color ink, Color background )
{
    if ( ink.alpha == 0 || box.width <= 0.0 || box.height <= 0.0 )
    {
        return;
    }

    const double size = std::min( box.width, box.height );
    const double left = box.x + ( box.width - size ) / 2.0;
    const double top = box.y + ( box.height - size ) / 2.0;
    const double centerX = left + size / 2.0;
    const double centerY = top + size / 2.0;
    const auto x = [ & ]( double fraction ) { return left + size * fraction; };
    const auto y = [ & ]( double fraction ) { return top + size * fraction; };
    const double thickness = std::max( 1.2, size * 0.1 );

    switch ( icon )
    {
    case Icon::Check:
        canvas.drawLine( x( 0.18 ), y( 0.52 ), x( 0.42 ), y( 0.72 ), thickness, ink );
        canvas.drawLine( x( 0.42 ), y( 0.72 ), x( 0.82 ), y( 0.28 ), thickness, ink );
        break;
    case Icon::Close:
        canvas.drawLine( x( 0.25 ), y( 0.25 ), x( 0.75 ), y( 0.75 ), thickness, ink );
        canvas.drawLine( x( 0.75 ), y( 0.25 ), x( 0.25 ), y( 0.75 ), thickness, ink );
        break;
    case Icon::Wifi: {
        const double dotX = x( 0.5 );
        const double dotY = y( 0.82 );
        fillCircle( canvas, dotX, dotY, size * 0.055, ink );
        for ( const double radius : { 0.18, 0.34, 0.50 } )
        {
            canvas.strokeArc( dotX,
                              dotY,
                              size * radius,
                              225.0 * kPi / 180.0,
                              315.0 * kPi / 180.0,
                              std::max( 1.0, size * 0.08 ),
                              ink );
        }
        break;
    }
    case Icon::Bluetooth: {
        const double halfHeight = size * 0.40;
        const double halfWidth = size * 0.22;
        const double topX = centerX;
        const double topY = centerY - halfHeight;
        const double bottomY = centerY + halfHeight;
        const double rightX = centerX + halfWidth;
        const double leftX = centerX - halfWidth;
        const double upperY = centerY - halfHeight / 2.0;
        const double lowerY = centerY + halfHeight / 2.0;
        canvas.drawLine( topX, topY, topX, bottomY, thickness, ink );
        canvas.drawLine( topX, topY, rightX, upperY, thickness, ink );
        canvas.drawLine( rightX, upperY, leftX, lowerY, thickness, ink );
        canvas.drawLine( topX, bottomY, rightX, lowerY, thickness, ink );
        canvas.drawLine( rightX, lowerY, leftX, upperY, thickness, ink );
        break;
    }
    case Icon::Moon: {
        fillCircle( canvas, centerX - size * 0.02, centerY, size * 0.40, ink );
        if ( background.alpha > 0 )
        {
            fillCircle( canvas,
                        centerX + size * 0.16,
                        centerY - size * 0.10,
                        size * 0.32,
                        background );
        }
        break;
    }
    }
}

}  // namespace Lingmo::render
