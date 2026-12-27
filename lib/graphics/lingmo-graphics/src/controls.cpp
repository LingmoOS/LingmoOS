// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/controls.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

#include "lingmo/graphics/canvas.h"
#include "lingmo/graphics/style_context.h"

namespace Lingmo::render
{

namespace
{

Color
withOpacity( Color color, double opacity )
{
    color.alpha = std::uint8_t( std::clamp( double( color.alpha ) * opacity, 0.0, 255.0 ) );
    return color;
}

Color
mix( Color from, Color to, double t )
{
    const auto channel = [ t ]( std::uint8_t a, std::uint8_t b )
    { return std::uint8_t( std::lround( double( a ) + ( double( b ) - double( a ) ) * t ) ); };
    return { channel( from.red, to.red ),
             channel( from.green, to.green ),
             channel( from.blue, to.blue ),
             channel( from.alpha, to.alpha ) };
}

double
radiusFor( const ComputedStyle& style, double height, double fontSizeValue, double fallback )
{
    if ( style.border_radius )
    {
        return style.border_radius->resolve( height, fontSizeValue );
    }
    return fallback;
}

double
edgeValue( const std::optional< Length >& length, double basis, double fontSizeValue )
{
    return length ? length->resolve( basis, fontSizeValue ) : 0.0;
}

// The content box after CSS padding, used for text placement.
Rect
contentRect( const Rect& rect, const ComputedStyle& style, double fontSizeValue )
{
    const double left = edgeValue( style.padding.left, rect.width, fontSizeValue );
    const double right = edgeValue( style.padding.right, rect.width, fontSizeValue );
    const double top = edgeValue( style.padding.top, rect.height, fontSizeValue );
    const double bottom = edgeValue( style.padding.bottom, rect.height, fontSizeValue );
    return { rect.x + left,
             rect.y + top,
             std::max( 0.0, rect.width - left - right ),
             std::max( 0.0, rect.height - top - bottom ) };
}

void
paintShadows( Canvas& canvas,
              const Rect& rect,
              double radius,
              const ComputedStyle& style,
              double fontSizeValue,
              double opacity,
              bool inset )
{
    // The first declared layer paints on top, so draw from the last one.
    for ( auto it = style.box_shadows.rbegin(); it != style.box_shadows.rend(); ++it )
    {
        const BoxShadow& shadow = *it;
        if ( shadow.inset != inset )
        {
            continue;
        }
        Color color = shadow.color;
        color.alpha = std::uint8_t( std::clamp( std::lround( double( color.alpha ) * opacity ), 0L, 255L ) );
        const double offsetX = shadow.offset_x.resolve( rect.width, fontSizeValue );
        const double offsetY = shadow.offset_y.resolve( rect.height, fontSizeValue );
        const double blur = shadow.blur.resolve( rect.height, fontSizeValue );
        const double spread = shadow.spread.resolve( rect.height, fontSizeValue );
        if ( inset )
        {
            canvas.fillInsetShadow( rect, radius, offsetX, offsetY, blur, spread, color );
        }
        else
        {
            canvas.fillShadow( rect, radius, offsetX, offsetY, blur, spread, color );
        }
    }
}

void
drawCenteredText( Canvas& canvas, const Rect& rect, std::string_view text, double pixelSize, Color color, int weight )
{
    if ( text.empty() )
    {
        return;
    }
    const double width = canvas.measureText( text, pixelSize, weight );
    const double ascent = canvas.ascent( pixelSize, weight );
    const double descent = canvas.descent( pixelSize, weight );
    const double baseline = rect.y + ( rect.height + ascent - descent ) / 2.0;
    canvas.drawText( rect.x + ( rect.width - width ) / 2.0, baseline, text, pixelSize, color, weight );
}

}  // namespace

Button::Button()
{
    setStyleType( "Button" );
}

void
Button::setText( std::string text )
{
    m_text = std::move( text );
}

void
Button::paintSelf( Canvas& canvas ) const
{
    const Rect rect = bounds();
    const ComputedStyle& computed = style();
    const double size = fontSize();
    const int weight = computed.font_weight.value_or( 400 );
    const bool disabled = hasState( "disabled" );

    const double radius = radiusFor( computed, rect.height, size, themeLength( "--radius-medium", 8 ) );
    Color background = computed.background_color.value_or( themeColor( "--button-background", { 0xE8, 0xEA, 0xED } ) );
    if ( disabled )
    {
        background = withOpacity( background, 0.5 );
    }
    if ( computed.opacity )
    {
        background = withOpacity( background, *computed.opacity );
    }
    paintShadows( canvas, rect, radius, computed, size, computed.opacity.value_or( 1.0 ), false );
    canvas.fillRoundedRect( rect, radius, background );
    // Inset shadows sit above the background but below the border and text.
    paintShadows( canvas, rect, radius, computed, size, computed.opacity.value_or( 1.0 ), true );

    const double border = computed.border_width.value_or( 0 );
    if ( border > 0 )
    {
        canvas.strokeRoundedRect(
            rect, radius, border, computed.border_color.value_or( themeColor( "--border", { 0xD7, 0xDB, 0xE0 } ) ) );
    }

    Color ink = disabled ? themeColor( "--disabled-text", { 0x9A, 0xA0, 0xA6 } )
                         : computed.color.value_or( themeColor( "--text", { 0x1F, 0x23, 0x28 } ) );
    if ( computed.opacity )
    {
        ink = withOpacity( ink, *computed.opacity );
    }
    drawCenteredText( canvas, contentRect( rect, computed, size ), m_text, size, ink, weight );

    // BeerCSS wave: a currentColor circle grows from the centre while hovered
    // and vanishes immediately while the button is pressed.
    const double hovered = std::clamp( stateWeight( "hover" ), 0.0, 1.0 );
    if ( hovered > 0.0 && !disabled && !hasState( "active" ) )
    {
        Color wave = ink;
        const double alpha = double( wave.alpha ) / 255.0 * 0.1 * hovered;
        wave.alpha = std::uint8_t( std::clamp( std::lround( alpha * 255.0 ), 0L, 255L ) );
        const double waveRadius = std::hypot( rect.width, rect.height ) / 2.0 * hovered;
        canvas.fillCircleInRoundedRect(
            rect, radius, rect.x + rect.width / 2.0, rect.y + rect.height / 2.0, waveRadius, wave );
    }

    paintFocusRing( canvas, rect, radius );
}

Label::Label()
{
    setStyleType( "Label" );
}

void
Label::setText( std::string text )
{
    m_text = std::move( text );
}

void
Label::paintSelf( Canvas& canvas ) const
{
    const Rect rect = bounds();
    const ComputedStyle& computed = style();
    const double size = fontSize();
    const int weight = computed.font_weight.value_or( 400 );
    const double radius = radiusFor( computed, rect.height, size, 0 );
    const double opacity = computed.opacity.value_or( 1.0 );

    // Labels carry card, chip and tooltip surfaces too, so they paint the same
    // shadow and border layers as the other reference controls.
    paintShadows( canvas, rect, radius, computed, size, opacity, false );
    if ( computed.background_color )
    {
        canvas.fillRoundedRect( rect, radius, *computed.background_color );
    }
    paintShadows( canvas, rect, radius, computed, size, opacity, true );

    const double border = computed.border_width.value_or( 0 );
    if ( border > 0 )
    {
        canvas.strokeRoundedRect(
            rect, radius, border, computed.border_color.value_or( themeColor( "--border", { 0xD7, 0xDB, 0xE0 } ) ) );
    }

    Color ink = computed.color.value_or( themeColor( "--text", { 0x1F, 0x23, 0x28 } ) );
    if ( computed.opacity )
    {
        ink = withOpacity( ink, *computed.opacity );
    }
    const Rect content = contentRect( rect, computed, size );
    const double ascent = canvas.ascent( size, weight );
    const double descent = canvas.descent( size, weight );
    canvas.drawText( content.x, content.y + ( content.height + ascent - descent ) / 2.0, m_text, size, ink, weight );
}

CheckBox::CheckBox()
{
    setStyleType( "CheckBox" );
}

void
CheckBox::setText( std::string text )
{
    m_text = std::move( text );
}

void
CheckBox::paintSelf( Canvas& canvas ) const
{
    const Rect rect = bounds();
    const ComputedStyle& computed = style();
    const double size = fontSize();
    const int weight = computed.font_weight.value_or( 400 );
    const double checked = std::clamp( stateWeight( "checked" ), 0.0, 1.0 );

    const double boxSize = std::min( { rect.height, rect.width, themeLength( "--checkbox-size", 22.0 ) } );
    const Rect box { rect.x, rect.y + ( rect.height - boxSize ) / 2.0, boxSize, boxSize };
    const double radius = radiusFor( computed, boxSize, size, boxSize * 0.24 );

    const Color uncheckedBackground
        = computed.background_color.value_or( themeColor( "--field-background", { 0xFF, 0xFF, 0xFF } ) );
    const Color checkedBackground = themeColor( "--highlight", { 0x3B, 0x82, 0xF6 } );
    canvas.fillRoundedRect( box, radius, mix( uncheckedBackground, checkedBackground, checked ) );

    const double border = computed.border_width.value_or( 1 );
    if ( border > 0 && checked < 1.0 )
    {
        const Color borderColor
            = withOpacity( computed.border_color.value_or( themeColor( "--border", { 0xD7, 0xDB, 0xE0 } ) ), 1.0 - checked );
        canvas.strokeRoundedRect( box, radius, border, borderColor );
    }

    if ( checked > 0.0 )
    {
        const Color ink = withOpacity( themeColor( "--highlighted-text", { 0xFF, 0xFF, 0xFF } ), checked );
        const double thickness = std::max( 2.0, boxSize * 0.11 );
        canvas.drawLine( box.x + boxSize * 0.22,
                         box.y + boxSize * 0.52,
                         box.x + boxSize * 0.42,
                         box.y + boxSize * 0.72,
                         thickness,
                         ink );
        canvas.drawLine( box.x + boxSize * 0.42,
                         box.y + boxSize * 0.72,
                         box.x + boxSize * 0.78,
                         box.y + boxSize * 0.30,
                         thickness,
                         ink );
    }

    if ( !m_text.empty() )
    {
        const double padLeft = edgeValue( computed.padding.left, rect.width, size );
        const Rect textRect { box.right() + 8 + padLeft,
                              rect.y,
                              std::max( 0.0, rect.width - boxSize - 8 - padLeft ),
                              rect.height };
        Color ink = hasState( "disabled" ) ? themeColor( "--disabled-text", { 0x9A, 0xA0, 0xA6 } )
                                           : computed.color.value_or( themeColor( "--text", { 0x1F, 0x23, 0x28 } ) );
        const double ascent = canvas.ascent( size, weight );
        const double descent = canvas.descent( size, weight );
        canvas.drawText(
            textRect.x, textRect.y + ( textRect.height + ascent - descent ) / 2.0, m_text, size, ink, weight );
    }

    paintFocusRing( canvas, box, radius );
}

Switch::Switch()
{
    setStyleType( "Switch" );
}

void
Switch::setIcon( std::optional< Icon > icon )
{
    m_icon = icon;
}

void
Switch::setCheckedIcon( std::optional< Icon > icon )
{
    m_checked_icon = icon;
}

void
Switch::paintSelf( Canvas& canvas ) const
{
    const Rect rect = bounds();
    const double checked = std::clamp( stateWeight( "checked" ), 0.0, 1.0 );
    const double hovered = std::clamp( stateWeight( "hover" ), 0.0, 1.0 );
    const double pressed = std::clamp( stateWeight( "active" ), 0.0, 1.0 );
    const double trackHeight = std::min( rect.height, themeLength( "--switch-track-height", 24.0 ) );
    const double trackWidth = std::min( rect.width, themeLength( "--switch-track-width", 44.0 ) );
    const Rect track { rect.x + ( rect.width - trackWidth ) / 2.0,
                       rect.y + ( rect.height - trackHeight ) / 2.0,
                       trackWidth,
                       trackHeight };

    const Color trackColor = mix( themeColor( "--switch-track", { 0xC9, 0xCE, 0xD5 } ),
                                  themeColor( "--highlight", { 0x3B, 0x82, 0xF6 } ),
                                  checked );
    canvas.fillRoundedRect( track, trackHeight / 2.0, trackColor );

    const double handleSize = std::min( trackHeight - 4.0, themeLength( "--switch-thumb-size", trackHeight - 4.0 ) );
    const double margin = ( trackHeight - handleSize ) / 2.0;
    const double travel = trackWidth - handleSize - margin * 2.0;
    const double centerX = track.x + margin + handleSize / 2.0 + travel * checked;
    const double centerY = track.y + trackHeight / 2.0;

    // BeerCSS shows a soft state layer around the knob on hover.
    if ( hovered > 0.0 )
    {
        const double haloSize = handleSize + 16.0;
        Color halo = themeColor( "--active", { 0x80, 0x80, 0x80, 0x31 } );
        halo.alpha = std::uint8_t( std::clamp( std::lround( double( halo.alpha ) * hovered ), 0L, 255L ) );
        const Rect haloRect { centerX - haloSize / 2.0, centerY - haloSize / 2.0, haloSize, haloSize };
        canvas.fillRoundedRect( haloRect, haloSize / 2.0, halo );
    }

    // Pressing grows the knob to 1.2x, as the BeerCSS active state does.
    const double knobSize = handleSize * ( 1.0 + 0.2 * pressed );
    const Rect handle { centerX - knobSize / 2.0, centerY - knobSize / 2.0, knobSize, knobSize };
    const Color handleColor
        = mix( themeColor( "--switch-handle", { 0xFF, 0xFF, 0xFF } ),
               themeColor( "--switch-handle-on", themeColor( "--switch-handle", { 0xFF, 0xFF, 0xFF } ) ),
               checked );
    canvas.fillRoundedRect( handle, knobSize / 2.0, handleColor );

    // BeerCSS `.switch.icon` shows the custom glyph while off and switches it
    // to a check mark while on; a plain switch shows the check when on.
    if ( m_icon )
    {
        const bool on = hasState( "checked" );
        const Icon glyph = on ? m_checked_icon.value_or( *m_icon ) : *m_icon;
        const Color offInk = themeColor( "--switch-icon", { 0xE7, 0xE0, 0xEB } );
        const Color onInk = themeColor( "--switch-icon-on", themeColor( "--primary", { 0x3B, 0x82, 0xF6 } ) );
        const double iconSize = knobSize * 0.66;
        const Rect iconBox { centerX - iconSize / 2.0, centerY - iconSize / 2.0, iconSize, iconSize };
        drawIcon( canvas, glyph, iconBox, mix( offInk, onInk, checked ), handleColor );
    }
    else if ( checked > 0.0 )
    {
        const Color ink = withOpacity( themeColor( "--primary", { 0x3B, 0x82, 0xF6 } ), checked );
        const double iconSize = knobSize * 0.7;
        const Rect iconBox { centerX - iconSize / 2.0, centerY - iconSize / 2.0, iconSize, iconSize };
        drawIcon( canvas, Icon::Check, iconBox, ink, handleColor );
    }

    paintFocusRing( canvas, track, trackHeight / 2.0 );
}

TextField::TextField()
{
    setStyleType( "TextField" );
}

void
TextField::setText( std::string text )
{
    m_text = std::move( text );
}

void
TextField::setPlaceholder( std::string placeholder )
{
    m_placeholder = std::move( placeholder );
}

void
TextField::paintSelf( Canvas& canvas ) const
{
    const Rect rect = bounds();
    const ComputedStyle& computed = style();
    const double size = fontSize();
    const int weight = computed.font_weight.value_or( 400 );
    const double radius = radiusFor( computed, rect.height, size, themeLength( "--radius-medium", 8 ) );
    const auto hasClass = [ this ]( std::string_view name )
    {
        const auto& classes = styleClasses();
        return std::find( classes.begin(), classes.end(), name ) != classes.end();
    };
    const bool outlined = hasClass( "border" );
    const bool round = hasClass( "round" );
    const bool focused = hasState( "focus" );

    paintShadows( canvas, rect, radius, computed, size, computed.opacity.value_or( 1.0 ), false );
    if ( computed.background_color && computed.background_color->alpha > 0 )
    {
        canvas.fillRoundedRect( rect, radius, *computed.background_color );
    }
    paintShadows( canvas, rect, radius, computed, size, computed.opacity.value_or( 1.0 ), true );
    const double border = computed.border_width.value_or( 0 );
    if ( border > 0 )
    {
        canvas.strokeRoundedRect(
            rect, radius, border, computed.border_color.value_or( themeColor( "--border", { 0xD7, 0xDB, 0xE0 } ) ) );
    }
    // BeerCSS's filled field has no outline, only a bottom indicator; rounded
    // and outlined fields use their border or elevation instead.
    if ( !outlined && !round )
    {
        const Color indicator
            = focused ? themeColor( "--primary", { 0x67, 0x50, 0xA4 } )
                      : themeColor( "--border", { 0xD7, 0xDB, 0xE0 } );
        canvas.fillRect( { rect.x, rect.bottom() - 1.0, rect.width, 1.0 }, indicator );
    }

    const bool empty = m_text.empty();
    const std::string_view text = empty ? std::string_view( m_placeholder ) : std::string_view( m_text );
    if ( !text.empty() )
    {
        Color ink = empty ? themeColor( "--placeholder-text", { 0x8A, 0x90, 0x98 } )
                          : computed.color.value_or( themeColor( "--text", { 0x1F, 0x23, 0x28 } ) );
        const Rect content = contentRect( rect, computed, size );
        const double ascent = canvas.ascent( size, weight );
        const double descent = canvas.descent( size, weight );
        const double baseline = content.y + ( content.height + ascent - descent ) / 2.0;
        const double inset = themeLength( "--field-padding", 15.0 );
        const double textX = computed.padding.left ? content.x : rect.x + inset;
        canvas.drawText( textX, baseline, text, size, ink, weight );
    }

    paintFocusRing( canvas, rect, radius );
}

}  // namespace Lingmo::render
