// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <memory>

#include "lingmo/graphics/canvas.h"
#include "lingmo/graphics/controls.h"
#include "lingmo/graphics/style_context.h"

namespace render = Lingmo::render;

namespace
{

const char* const kTheme = R"theme(
:root {
    --background: #ffffff;
    --text: #000000;
    --highlight: #ff0000;
    --border: #808080;
    --field-background: #ffffff;
    --font-size: 14px;
    --radius-medium: 8px;
}

Button {
    background-color: #3366ff;
    color: var(--text);
    border-radius: var(--radius-medium);
}

Button:hover {
    background-color: #33cc66;
}

Switch {
    background-color: transparent;
}

CheckBox {
    background-color: var(--field-background);
}
)theme";

std::uint8_t
red( std::uint32_t argb )
{
    return std::uint8_t( argb >> 16 );
}

std::uint8_t
green( std::uint32_t argb )
{
    return std::uint8_t( argb >> 8 );
}

std::uint8_t
blue( std::uint32_t argb )
{
    return std::uint8_t( argb );
}

}  // namespace

TEST( ReferenceWidgetTest, ButtonPaintsItsCssBackground )
{
    const auto parsed = render::StyleSheet::parse( kTheme );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleContext context( parsed.sheet );

    render::Canvas canvas( 200, 100, 2 );
    canvas.clear( render::Color { 0xFF, 0xFF, 0xFF } );

    render::Button button;
    button.setText( "Save" );
    button.setBounds( { 20, 20, 120, 40 } );
    button.setContext( &context );
    button.paint( canvas );

    const render::Image image = canvas.image();
    const std::uint32_t center = image.pixel( 30, 30 );
    EXPECT_NEAR( 0x33, red( center ), 2 );
    EXPECT_NEAR( 0x66, green( center ), 2 );
    EXPECT_NEAR( 0xFF, blue( center ), 2 );
}

TEST( ReferenceWidgetTest, HoverStateResolvesANewStyle )
{
    const auto parsed = render::StyleSheet::parse( kTheme );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleContext context( parsed.sheet );

    render::Button button;
    button.setBounds( { 0, 0, 100, 40 } );
    button.setContext( &context );
    EXPECT_EQ( render::Color::parse( "#3366ff" )->argb(), button.style().background_color->argb() );

    button.setState( "hover", true );
    EXPECT_EQ( render::Color::parse( "#33cc66" )->argb(), button.style().background_color->argb() );
}

TEST( ReferenceWidgetTest, CheckedSwitchUsesTheThemeHighlight )
{
    const auto parsed = render::StyleSheet::parse( kTheme );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleContext context( parsed.sheet );

    render::Canvas canvas( 120, 60, 2 );
    canvas.clear( render::Color { 0xFF, 0xFF, 0xFF } );

    render::Switch toggle;
    toggle.setBounds( { 10, 15, 60, 24 } );
    toggle.setState( "checked", true );
    toggle.setContext( &context );
    toggle.paint( canvas );

    const render::Image image = canvas.image();
    const std::uint32_t track = image.pixel( 20, 27 );
    EXPECT_NEAR( 0xFF, red( track ), 2 );
    EXPECT_NEAR( 0x00, green( track ), 2 );
    EXPECT_NEAR( 0x00, blue( track ), 2 );
}

TEST( ReferenceWidgetTest, CheckedSwitchDrawsACheckMark )
{
    const auto parsed = render::StyleSheet::parse(
        ":root { --primary: #ff0000; --on-primary: #ffffff; }\n"
        "Switch { background-color: transparent; }\n" );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleContext context( parsed.sheet );

    render::Canvas canvas( 80, 60, 1 );
    canvas.clear( render::Color { 0xFF, 0xFF, 0xFF } );

    render::Switch toggle;
    toggle.setBounds( { 10, 15, 52, 32 } );
    toggle.setState( "checked", true );
    toggle.setContext( &context );
    toggle.paint( canvas );

    const render::Image image = canvas.image();
    bool foundInk = false;
    for ( int y = 15; y < 47; ++y )
    {
        for ( int x = 10; x < 62; ++x )
        {
            const std::uint32_t pixel = image.pixel( x, y );
            if ( red( pixel ) > 200 && green( pixel ) < 100 && blue( pixel ) < 100 )
            {
                foundInk = true;
            }
        }
    }
    EXPECT_TRUE( foundInk );
}

TEST( ReferenceWidgetTest, SwitchDrawsCustomKnobIcon )
{
    const auto parsed = render::StyleSheet::parse(
        ":root { --switch-handle: #808080; --switch-icon: #ffffff; }\n"
        "Switch { background-color: transparent; }\n" );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleContext context( parsed.sheet );

    render::Canvas canvas( 60, 40, 1 );
    canvas.clear( render::Color { 0x00, 0x00, 0x00 } );

    render::Switch toggle;
    toggle.setBounds( { 0, 0, 60, 40 } );
    toggle.setIcon( render::Icon::Close );
    toggle.setContext( &context );
    toggle.paint( canvas );

    const render::Image image = canvas.image();
    bool foundInk = false;
    for ( int y = 12; y < 28; ++y )
    {
        for ( int x = 12; x < 28; ++x )
        {
            const std::uint32_t pixel = image.pixel( x, y );
            if ( red( pixel ) > 220 && green( pixel ) > 220 && blue( pixel ) > 220 )
            {
                foundInk = true;
            }
        }
    }
    EXPECT_TRUE( foundInk );
}

TEST( ReferenceWidgetTest, CustomSwitchIconBecomesCheckWhenOn )
{
    const auto parsed = render::StyleSheet::parse(
        ":root { --primary: #ff0000; --on-primary: #000000; --highlight: #000000; "
        "--switch-handle: #000000; --switch-handle-on: #000000; "
        "--switch-icon: #00ff00; --switch-icon-on: #ff0000; }\n"
        "Switch { background-color: transparent; }\n" );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleContext context( parsed.sheet );

    render::Canvas canvas( 60, 40, 1 );
    canvas.clear( render::Color { 0x00, 0x00, 0x00 } );

    render::Switch toggle;
    toggle.setBounds( { 0, 0, 60, 40 } );
    toggle.setIcon( render::Icon::Close );
    toggle.setCheckedIcon( render::Icon::Check );
    toggle.setState( "checked", true );
    toggle.setContext( &context );
    toggle.paint( canvas );

    const render::Image image = canvas.image();
    bool foundCheck = false;
    bool foundClose = false;
    for ( int y = 0; y < 40; ++y )
    {
        for ( int x = 0; x < 60; ++x )
        {
            const std::uint32_t pixel = image.pixel( x, y );
            if ( red( pixel ) > 200 && green( pixel ) < 80 )
            {
                foundCheck = true;
            }
            if ( green( pixel ) > 200 && red( pixel ) < 80 )
            {
                foundClose = true;
            }
        }
    }
    EXPECT_TRUE( foundCheck );
    EXPECT_FALSE( foundClose );
}

TEST( ReferenceWidgetTest, ButtonWaveBlendsOnHover )
{
    const auto parsed = render::StyleSheet::parse(
        ":root { --text: #ffffff; --radius-medium: 8px; }\n"
        "Button { background-color: #000000; color: #ffffff; "
        "transition: background-color 100ms linear; }\n" );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleContext context( parsed.sheet );

    render::Button button;
    button.setBounds( { 0, 0, 100, 40 } );
    button.setText( "wave" );
    button.setContext( &context );
    button.setState( "hover", true );
    button.advance( 0.2 );

    render::Canvas canvas( 100, 40, 1 );
    canvas.clear( render::Color { 0x00, 0x00, 0x00 } );
    button.paint( canvas );
    const render::Image image = canvas.image();
    const std::uint32_t pixel = image.pixel( 12, 12 );
    EXPECT_GT( red( pixel ), 10 );
    EXPECT_LT( red( pixel ), 60 );
}

TEST( ReferenceWidgetTest, ContextReloadUpdatesBoundWidgets )
{
    const auto light = render::StyleSheet::parse( "Button { background-color: #ff0000; }\n" );
    const auto dark = render::StyleSheet::parse( "Button { background-color: #00ff00; }\n" );
    ASSERT_TRUE( light.ok() );
    ASSERT_TRUE( dark.ok() );

    render::StyleContext context( light.sheet );
    render::Button button;
    button.setBounds( { 0, 0, 100, 40 } );
    button.setContext( &context );
    EXPECT_EQ( render::Color::parse( "#ff0000" )->argb(), button.style().background_color->argb() );

    const std::uint64_t generation = context.generation();
    context.setSheet( dark.sheet, true );
    EXPECT_GT( context.generation(), generation );
    EXPECT_EQ( render::Color::parse( "#00ff00" )->argb(), button.style().background_color->argb() );
}

TEST( ReferenceWidgetTest, ChildInheritsAncestorCustomProperties )
{
    const auto parsed = render::StyleSheet::parse( ".card { --ink: #123456; }\n"
                                                   "Label { color: var(--ink, #000000); }\n" );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleContext context( parsed.sheet );

    render::Widget card;
    card.setStyleType( "Panel" );
    card.addStyleClass( "card" );
    card.setBounds( { 0, 0, 200, 100 } );
    card.setContext( &context );

    auto label = std::make_unique< render::Label >();
    label->setText( "Inherited" );
    label->setBounds( { 10, 10, 180, 30 } );
    label->setContext( &context );
    card.addChild( std::move( label ) );

    const auto& child = static_cast< const render::Label& >( *card.children().front() );
    EXPECT_EQ( render::Color::parse( "#123456" )->argb(), child.style().color->argb() );
}

TEST( ReferenceWidgetTest, TextIsMeasuredWithTheRequestedSize )
{
    render::Canvas canvas( 320, 80, 1 );
    const double small = canvas.measureText( "lingmo-graphics", 12 );
    const double large = canvas.measureText( "lingmo-graphics", 24 );
    EXPECT_GT( large, small );
}

TEST( ReferenceWidgetTest, CanvasRendersAtDeviceScale )
{
    render::Canvas canvas( 10, 10, 2, 2.0 );
    const render::Color red = *render::Color::parse( "#ff0000" );
    canvas.fillRect( { 0, 0, 10, 10 }, red );

    const render::Image image = canvas.image();
    ASSERT_EQ( 20, image.width() );
    ASSERT_EQ( 20, image.height() );
    EXPECT_EQ( red.argb(), image.pixel( 0, 0 ) );
    EXPECT_EQ( red.argb(), image.pixel( 19, 19 ) );
}

TEST( ReferenceWidgetTest, AnimatesTransitionBetweenStates )
{
    const auto parsed = render::StyleSheet::parse( "Button { background-color: #000000; transition: background-color "
                                                   "100ms linear; }\n"
                                                   "Button:hover { background-color: #ffffff; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    render::StyleContext context( parsed.sheet );
    render::Button button;
    button.setBounds( { 0, 0, 100, 40 } );
    button.setContext( &context );

    ASSERT_TRUE( button.style().background_color );
    EXPECT_EQ( 0xFF000000u, button.style().background_color->argb() );
    EXPECT_FALSE( button.isAnimating() );

    button.setState( "hover", true );
    EXPECT_TRUE( button.isAnimating() );
    // The first read after the change is still the start of the transition.
    EXPECT_EQ( 0xFF000000u, button.style().background_color->argb() );

    button.advance( 0.05 );
    const std::uint32_t middle = button.style().background_color->argb();
    EXPECT_GT( middle, 0xFF000000u );
    EXPECT_LT( middle, 0xFFFFFFFFu );

    button.advance( 0.06 );
    EXPECT_EQ( 0xFFFFFFFFu, button.style().background_color->argb() );
    EXPECT_FALSE( button.isAnimating() );
}

TEST( ReferenceWidgetTest, MatchesAdjacentSiblingRules )
{
    const auto parsed = render::StyleSheet::parse( "Panel > Button + Button { color: #ff0000; }\n"
                                                   "Button { color: #000000; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    render::StyleContext context( parsed.sheet );
    render::Widget panel;
    panel.setStyleType( "Panel" );
    panel.setBounds( { 0, 0, 200, 100 } );
    panel.setContext( &context );

    auto first = std::make_unique< render::Button >();
    auto second = std::make_unique< render::Button >();
    render::Button* firstButton = first.get();
    render::Button* secondButton = second.get();
    panel.addChild( std::move( first ) );
    panel.addChild( std::move( second ) );

    ASSERT_TRUE( firstButton->style().color );
    EXPECT_EQ( render::Color::parse( "#000000" )->argb(), firstButton->style().color->argb() );
    ASSERT_TRUE( secondButton->style().color );
    EXPECT_EQ( render::Color::parse( "#ff0000" )->argb(), secondButton->style().color->argb() );
}

TEST( ReferenceWidgetTest, ReflectsDisabledAsAttribute )
{
    const auto parsed = render::StyleSheet::parse( "Button { color: #000000; }\n"
                                                   "Button[disabled] { color: #ff0000; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    render::StyleContext context( parsed.sheet );
    render::Button button;
    button.setBounds( { 0, 0, 100, 40 } );
    button.setContext( &context );
    ASSERT_TRUE( button.style().color );
    EXPECT_EQ( render::Color::parse( "#000000" )->argb(), button.style().color->argb() );

    button.setState( "disabled", true );
    EXPECT_TRUE( button.hasAttribute( "disabled" ) );
    ASSERT_TRUE( button.style().color );
    EXPECT_EQ( render::Color::parse( "#ff0000" )->argb(), button.style().color->argb() );

    button.setState( "disabled", false );
    EXPECT_FALSE( button.hasAttribute( "disabled" ) );
    EXPECT_EQ( render::Color::parse( "#000000" )->argb(), button.style().color->argb() );
}

TEST( ReferenceWidgetTest, RunsKeyframeAnimations )
{
    const auto parsed = render::StyleSheet::parse( "@keyframes fade { from { opacity: 0; } to { opacity: 1; } }\n"
                                                   "Button { background-color: #000000; animation: fade 100ms linear; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    render::StyleContext context( parsed.sheet );
    render::Button button;
    button.setBounds( { 0, 0, 100, 40 } );
    button.setContext( &context );

    ASSERT_TRUE( button.style().opacity );
    EXPECT_DOUBLE_EQ( 0.0, *button.style().opacity );
    EXPECT_TRUE( button.isAnimating() );

    button.advance( 0.05 );
    ASSERT_TRUE( button.style().opacity );
    EXPECT_DOUBLE_EQ( 0.5, *button.style().opacity );

    // With fill-mode none the finished animation reverts to the base style,
    // which declares no opacity.
    button.advance( 0.06 );
    EXPECT_FALSE( button.style().opacity.has_value() );
    EXPECT_FALSE( button.isAnimating() );
}

TEST( ReferenceWidgetTest, SkipsPaintingDisplayNone )
{
    const auto parsed = render::StyleSheet::parse( "Button { display: none; background-color: #ff0000; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    const render::StyleContext context( parsed.sheet );

    render::Canvas canvas( 120, 80, 2 );
    canvas.clear( render::Color { 0xFF, 0xFF, 0xFF } );

    render::Button button;
    button.setText( "Hidden" );
    button.setBounds( { 10, 10, 100, 40 } );
    button.setContext( &context );
    button.paint( canvas );

    const render::Image image = canvas.image();
    EXPECT_EQ( 0xFFFFFFFFu, image.pixel( 50, 30 ) );
}

TEST( ReferenceWidgetTest, PaintsBoxShadowBehindTheWidget )
{
    const auto parsed
        = render::StyleSheet::parse( "Button { background-color: transparent; border-width: 0; "
                                     "box-shadow: 0 10px 0 0 #ff0000; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    const render::StyleContext context( parsed.sheet );

    render::Canvas canvas( 200, 120, 2 );
    canvas.clear( render::Color { 0xFF, 0xFF, 0xFF } );

    render::Button button;
    button.setBounds( { 20, 20, 120, 40 } );
    button.setContext( &context );
    button.paint( canvas );

    const render::Image image = canvas.image();
    const std::uint32_t shadow = image.pixel( 60, 67 );
    EXPECT_NEAR( 0xFF, red( shadow ), 2 );
    EXPECT_NEAR( 0x00, green( shadow ), 2 );
    EXPECT_NEAR( 0x00, blue( shadow ), 2 );
    // Above the shadow the transparent button leaves the background alone.
    EXPECT_EQ( 0xFFFFFFFFu, image.pixel( 60, 25 ) );
}

TEST( ReferenceWidgetTest, AppliesTranslateTransformWhenPainting )
{
    const auto parsed = render::StyleSheet::parse(
        "Button { background-color: #ff0000; border-width: 0; border-radius: 0; "
        "transform: translate(40px, 0); }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    const render::StyleContext context( parsed.sheet );

    render::Canvas canvas( 180, 80, 2 );
    canvas.clear( render::Color { 0xFF, 0xFF, 0xFF } );

    render::Button button;
    button.setBounds( { 20, 20, 60, 40 } );
    button.setContext( &context );
    button.paint( canvas );

    const render::Image image = canvas.image();
    // The original spot is untouched, the shifted copy carries the background.
    EXPECT_EQ( 0xFFFFFFFFu, image.pixel( 30, 40 ) );
    const std::uint32_t moved = image.pixel( 95, 40 );
    EXPECT_NEAR( 0xFF, red( moved ), 2 );
    EXPECT_NEAR( 0x00, green( moved ), 2 );
}

TEST( ReferenceWidgetTest, ScalesAroundTransformOrigin )
{
    const auto parsed = render::StyleSheet::parse(
        "Button { background-color: #ff0000; border-width: 0; border-radius: 0; "
        "transform: scale(2); transform-origin: left top; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    const render::StyleContext context( parsed.sheet );

    render::Canvas canvas( 160, 120, 2 );
    canvas.clear( render::Color { 0xFF, 0xFF, 0xFF } );

    render::Button button;
    button.setBounds( { 20, 20, 30, 20 } );
    button.setContext( &context );
    button.paint( canvas );

    const render::Image image = canvas.image();
    // Scaling by two around the top-left corner doubles the painted area.
    EXPECT_NEAR( 0xFF, red( image.pixel( 70, 55 ) ), 2 );
    EXPECT_EQ( 0xFFFFFFFFu, image.pixel( 70, 70 ) );
}

TEST( ReferenceWidgetTest, PaintsInsetBoxShadowInsideTheWidget )
{
    const auto parsed = render::StyleSheet::parse(
        "TextField { background-color: #ffffff; border-width: 0; border-radius: 0; "
        "box-shadow: inset 0 0 0 6px #ff0000; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    const render::StyleContext context( parsed.sheet );

    render::Canvas canvas( 160, 80, 2 );
    canvas.clear( render::Color { 0xFF, 0xFF, 0xFF } );

    render::TextField field;
    field.setBounds( { 20, 20, 100, 40 } );
    field.setContext( &context );
    field.paint( canvas );

    const render::Image image = canvas.image();
    const std::uint32_t edge = image.pixel( 24, 40 );
    EXPECT_NEAR( 0xFF, red( edge ), 2 );
    EXPECT_NEAR( 0x00, green( edge ), 2 );
    // The centre keeps the background colour.
    EXPECT_EQ( 0xFFFFFFFFu, image.pixel( 70, 40 ) );
}

TEST( ReferenceWidgetTest, LabelPaintsItsBorderAndShadow )
{
    const auto parsed = render::StyleSheet::parse(
        "Label { background-color: #ffffff; border-width: 2px; border-color: #00ff00; "
        "box-shadow: 0 10px 0 0 #ff0000; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    const render::StyleContext context( parsed.sheet );

    render::Canvas canvas( 180, 120, 2 );
    canvas.clear( render::Color { 0xFF, 0xFF, 0xFF } );

    render::Label label;
    label.setText( "Card" );
    label.setBounds( { 20, 20, 100, 40 } );
    label.setContext( &context );
    label.paint( canvas );

    const render::Image image = canvas.image();
    // Outer shadow below the label.
    const std::uint32_t shadow = image.pixel( 70, 67 );
    EXPECT_NEAR( 0xFF, red( shadow ), 2 );
    EXPECT_NEAR( 0x00, green( shadow ), 2 );
    // Border along the top edge.
    const std::uint32_t border = image.pixel( 70, 20 );
    EXPECT_NEAR( 0x00, red( border ), 2 );
    EXPECT_NEAR( 0xFF, green( border ), 2 );
    // The background stays white in the middle.
    EXPECT_EQ( 0xFFFFFFFFu, image.pixel( 70, 40 ) );
}

TEST( ReferenceWidgetTest, AnimatesTransformTransitions )
{
    const auto parsed = render::StyleSheet::parse(
        "Button { background-color: #ff0000; transition: transform 100ms linear; }\n"
        "Button:hover { transform: translateX(40px); }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    const render::StyleContext context( parsed.sheet );

    render::Button button;
    button.setBounds( { 0, 0, 100, 40 } );
    button.setContext( &context );
    (void)button.style();

    button.setState( "hover", true );
    (void)button.style();
    button.advance( 0.05 );
    ASSERT_EQ( 1u, button.style().transforms.size() );
    EXPECT_NEAR( 20.0, button.style().transforms[ 0 ].x.resolve( 100 ), 1e-6 );

    button.advance( 0.06 );
    ASSERT_EQ( 1u, button.style().transforms.size() );
    EXPECT_NEAR( 40.0, button.style().transforms[ 0 ].x.resolve( 100 ), 1e-6 );

    // Leaving the state animates back towards the identity transform.
    button.setState( "hover", false );
    (void)button.style();
    button.advance( 0.05 );
    ASSERT_EQ( 1u, button.style().transforms.size() );
    EXPECT_NEAR( 20.0, button.style().transforms[ 0 ].x.resolve( 100 ), 1e-6 );

    button.advance( 0.06 );
    EXPECT_TRUE( button.style().transforms.empty() );
    EXPECT_FALSE( button.isAnimating() );
}

TEST( ReferenceWidgetTest, KeepsEdgeColourWhenDownsampling )
{
    render::Canvas canvas( 40, 40, 3 );
    canvas.clear( render::Color { 0, 0, 0, 0 } );
    canvas.fillRoundedRect( render::Rect { 0, 0, 40, 40 }, 20, render::Color { 0xFF, 0x00, 0x00 } );

    const render::Image image = canvas.image();
    bool foundEdge = false;
    for ( int y = 0; y < image.height(); ++y )
    {
        for ( int x = 0; x < image.width(); ++x )
        {
            const std::uint32_t pixel = image.pixel( x, y );
            const int alpha = int( pixel >> 24 );
            if ( alpha <= 0 || alpha >= 255 )
            {
                continue;
            }
            foundEdge = true;
            // Partially covered pixels keep the full colour instead of being
            // darkened by the transparent supersamples.
            EXPECT_NEAR( 0xFF, red( pixel ), 1 );
            EXPECT_NEAR( 0x00, green( pixel ), 1 );
        }
    }
    EXPECT_TRUE( foundEdge );
}

TEST( ReferenceWidgetTest, AppliesHostVariablesToControls )
{
    const auto parsed = render::StyleSheet::parse(
        ":root { --primary: #112233; }\n"
        ":root.dark { --primary: #445566; }\n"
        "Button { background-color: var(--primary); }\n" );
    ASSERT_TRUE( parsed.ok() );
    render::StyleContext context( parsed.sheet, true, { { "--primary", "#ff0000" } } );

    render::Button button;
    button.setBounds( { 0, 0, 80, 40 } );
    button.setContext( &context );
    ASSERT_TRUE( button.style().background_color.has_value() );
    EXPECT_EQ( 0xFF, button.style().background_color->red );

    // Replacing the host variables invalidates the cached widget style.
    context.setVariables( { { "--primary", "#00ff00" } } );
    ASSERT_TRUE( button.style().background_color.has_value() );
    EXPECT_EQ( 0x00, button.style().background_color->red );
    EXPECT_EQ( 0xFF, button.style().background_color->green );
}

TEST( ReferenceWidgetTest, AppliesPaddingToTheContentBox )
{
    auto firstInkColumn = []( bool padded )
    {
        std::string css = "Label { color: #000000; font-size: 20px; ";
        if ( padded )
        {
            css += "padding-left: 80px; ";
        }
        css += "}\n";
        const auto parsed = render::StyleSheet::parse( css );
        EXPECT_TRUE( parsed.ok() ) << parsed.errors.front().message;
        const render::StyleContext context( parsed.sheet );

        render::Canvas canvas( 280, 60, 2 );
        canvas.clear( render::Color { 0xFF, 0xFF, 0xFF } );

        render::Label label;
        label.setText( "MMMM" );
        label.setBounds( { 10, 10, 220, 40 } );
        label.setContext( &context );
        label.paint( canvas );

        const render::Image image = canvas.image();
        for ( int x = 0; x < image.width(); ++x )
        {
            for ( int y = 0; y < image.height(); ++y )
            {
                if ( red( image.pixel( x, y ) ) < 128 )
                {
                    return x;
                }
            }
        }
        return image.width();
    };

    const int plain = firstInkColumn( false );
    const int padded = firstInkColumn( true );
    EXPECT_GT( plain, 0 );
    EXPECT_GT( padded, plain + 40 );
}

TEST( ReferenceWidgetTest, EasesStateWeightsForControls )
{
    const auto parsed = render::StyleSheet::parse( "Switch { transition: background-color 100ms linear; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    render::StyleContext context( parsed.sheet );
    render::Switch toggle;
    toggle.setBounds( { 0, 0, 52, 32 } );
    toggle.setContext( &context );
    EXPECT_DOUBLE_EQ( 0.0, toggle.stateWeight( "checked" ) );

    toggle.setState( "checked", true );
    EXPECT_DOUBLE_EQ( 0.0, toggle.stateWeight( "checked" ) );

    toggle.advance( 0.05 );
    EXPECT_DOUBLE_EQ( 0.5, toggle.stateWeight( "checked" ) );

    toggle.advance( 0.06 );
    EXPECT_DOUBLE_EQ( 1.0, toggle.stateWeight( "checked" ) );
    EXPECT_FALSE( toggle.isAnimating() );
}
