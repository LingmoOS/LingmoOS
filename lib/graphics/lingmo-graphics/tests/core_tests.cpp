// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "lingmo/graphics/color.h"
#include "lingmo/graphics/length.h"
#include "lingmo/graphics/resolver.h"
#include "lingmo/graphics/style_sheet.h"
#include "lingmo/graphics/theme.h"

namespace render = Lingmo::render;

namespace
{

const char* const kTheme = R"theme(
/* A small theme used by the tests. */
:root {
    --background: #ffffff;
    --accent: #3366ff;
    --radius: 10px;
    --font-size: 14px;
}

:root.dark {
    --background: #101112;
}

Button {
    background-color: var(--background);
    border-radius: var(--radius);
    color: #000000;
}

Button:hover {
    background-color: #ff0000;
}

.primary {
    background-color: #00ff00;
}

#save {
    background-color: #0000ff;
}

Button.primary:disabled {
    color: var(--missing, #abcdef);
}

.first {
    color: #111111;
}

.second {
    color: #222222;
}
)theme";

render::StyleNode
button()
{
    render::StyleNode node;
    node.type = "Button";
    return node;
}

}  // namespace

TEST( StyleSheetTest, ParsesRulesCommentsAndDeclarations )
{
    const render::ParseResult parsed = render::StyleSheet::parse( kTheme );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    EXPECT_EQ( 9u, parsed.sheet.rules().size() );
    EXPECT_EQ( 4u, parsed.sheet.rules()[ 0 ].declarations.size() );
    EXPECT_EQ( "--background", parsed.sheet.rules()[ 0 ].declarations[ 0 ].property );
    EXPECT_EQ( "#ffffff", parsed.sheet.rules()[ 0 ].declarations[ 0 ].value );
}

TEST( StyleSheetTest, ReportsErrorsAndKeepsGoodRules )
{
    const render::ParseResult parsed = render::StyleSheet::parse( "Button { color: }\n"
                                                                  "@font-face { font-family: \"Demo\"; }\n"
                                                                  "Label { color: #123456; }\n" );
    EXPECT_FALSE( parsed.ok() );
    ASSERT_EQ( 1u, parsed.sheet.rules().size() );
    EXPECT_EQ( "Label", parsed.sheet.rules()[ 0 ].selectors[ 0 ].type() );
}

TEST( StyleSheetTest, AcceptsCombinatorsAndAttributeSelectors )
{
    const render::ParseResult parsed = render::StyleSheet::parse( "Button Label { color: #fff; }\n"
                                                                  "Button[disabled] { color: #fff; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    EXPECT_EQ( 2u, parsed.sheet.rules().size() );
    ASSERT_EQ( 2u, parsed.sheet.rules()[ 0 ].selectors[ 0 ].parts().size() );
}

TEST( SelectorTest, MatchesAdjacentAndGeneralSiblings )
{
    render::StyleNode panel;
    panel.type = "Panel";
    render::StyleNode first;
    first.type = "Button";
    first.parent = &panel;
    render::StyleNode second;
    second.type = "Button";
    second.parent = &panel;
    second.previous_sibling = &first;
    render::StyleNode label;
    label.type = "Label";
    label.parent = &panel;
    label.previous_sibling = &second;

    const auto adjacent = render::Selector::parse( "Button + Button" );
    ASSERT_TRUE( adjacent );
    EXPECT_FALSE( adjacent->matches( first ) );
    EXPECT_TRUE( adjacent->matches( second ) );

    const auto general = render::Selector::parse( "Button ~ Label" );
    ASSERT_TRUE( general );
    EXPECT_TRUE( general->matches( label ) );
    EXPECT_FALSE( general->matches( second ) );

    const auto children = render::Selector::parse( "Panel > Button + Label" );
    ASSERT_TRUE( children );
    EXPECT_TRUE( children->matches( label ) );
}

TEST( SelectorTest, MatchesDescendantAndChild )
{
    const auto descendant = render::Selector::parse( "Panel Button" );
    ASSERT_TRUE( descendant );

    render::StyleNode panel;
    panel.type = "Panel";
    render::StyleNode group;
    group.type = "Group";
    group.parent = &panel;
    render::StyleNode button;
    button.type = "Button";
    button.parent = &group;

    EXPECT_TRUE( descendant->matches( button ) );
    EXPECT_FALSE( descendant->matches( panel ) );
    EXPECT_EQ( 2, descendant->specificity() );

    const auto child = render::Selector::parse( "Panel > Button" );
    ASSERT_TRUE( child );
    EXPECT_FALSE( child->matches( button ) );

    render::StyleNode direct;
    direct.type = "Button";
    direct.parent = &panel;
    EXPECT_TRUE( child->matches( direct ) );

    const auto childOfGroup = render::Selector::parse( "Group > Button" );
    ASSERT_TRUE( childOfGroup );
    EXPECT_TRUE( childOfGroup->matches( button ) );
    EXPECT_FALSE( childOfGroup->matches( direct ) );
}

TEST( SelectorTest, SpecificityAndStates )
{
    const auto selector = render::Selector::parse( "Button.primary#save:hover" );
    ASSERT_TRUE( selector );
    EXPECT_EQ( 121, selector->specificity() );

    render::StyleNode node;
    node.type = "Button";
    node.id = "save";
    node.classes = { "primary" };
    node.states = { "hover" };
    EXPECT_TRUE( selector->matches( node ) );

    node.states.clear();
    EXPECT_FALSE( selector->matches( node ) );
}

TEST( SelectorTest, MatchesIsWhereAndNot )
{
    const auto selector = render::Selector::parse( "Button:is(.primary, .secondary):not(.flat)" );
    ASSERT_TRUE( selector );

    render::StyleNode node;
    node.type = "Button";
    node.classes = { "secondary" };
    EXPECT_TRUE( selector->matches( node ) );

    node.classes = { "primary", "flat" };
    EXPECT_FALSE( selector->matches( node ) );

    node.classes = { "ghost" };
    EXPECT_FALSE( selector->matches( node ) );

    // type + the most specific :is() + the most specific :not()
    EXPECT_EQ( 21, selector->specificity() );

    const auto where = render::Selector::parse( "Button:where(.primary)" );
    ASSERT_TRUE( where );
    EXPECT_EQ( 1, where->specificity() );
}

TEST( SelectorTest, MatchesAttributes )
{
    render::StyleNode node;
    node.type = "Button";

    const auto exists = render::Selector::parse( "Button[disabled]" );
    ASSERT_TRUE( exists );
    EXPECT_FALSE( exists->matches( node ) );
    node.attributes[ "disabled" ] = std::string();
    EXPECT_TRUE( exists->matches( node ) );
    EXPECT_EQ( 11, exists->specificity() );

    const auto equals = render::Selector::parse( "Field[type=\"checkbox\"]" );
    ASSERT_TRUE( equals );
    render::StyleNode field;
    field.type = "Field";
    field.attributes[ "type" ] = "checkbox";
    EXPECT_TRUE( equals->matches( field ) );
    field.attributes[ "type" ] = "radio";
    EXPECT_FALSE( equals->matches( field ) );

    const auto includes = render::Selector::parse( "Label[data-role~=chip]" );
    ASSERT_TRUE( includes );
    render::StyleNode label;
    label.type = "Label";
    label.attributes[ "data-role" ] = "tag chip";
    EXPECT_TRUE( includes->matches( label ) );
}

TEST( StyleSheetTest, ResolvesAttributeSelectors )
{
    const auto parsed = render::StyleSheet::parse( "Button { color: #000000; }\n"
                                                   "Button[disabled] { color: #ff0000; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode button;
    button.type = "Button";
    EXPECT_EQ( render::Color::parse( "#000000" )->argb(), resolver.compute( button ).color->argb() );

    button.attributes[ "disabled" ] = std::string();
    EXPECT_EQ( render::Color::parse( "#ff0000" )->argb(), resolver.compute( button ).color->argb() );
}

TEST( StyleSheetTest, AcceptsSelectorFunctions )
{
    const auto parsed = render::StyleSheet::parse( "Button:is(.primary, .secondary) { color: #ffffff; }\n"
                                                   "Label:not(.muted) { color: #000000; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    ASSERT_EQ( 2u, parsed.sheet.rules().size() );

    render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode button;
    button.type = "Button";
    button.classes = { "secondary" };
    ASSERT_TRUE( resolver.compute( button ).color );
    EXPECT_EQ( render::Color::parse( "#ffffff" )->argb(), resolver.compute( button ).color->argb() );

    render::StyleNode label;
    label.type = "Label";
    label.classes = { "muted" };
    EXPECT_FALSE( resolver.compute( label ).color.has_value() );
}

TEST( StyleSheetTest, AppliesMediaPreferences )
{
    const auto parsed = render::StyleSheet::parse( ":root { --ink: #000000; }\n"
                                                   "@media (prefers-color-scheme: dark) { Button { color: #ffffff; } }\n"
                                                   "@media (prefers-reduced-motion: reduce) { Button { opacity: 0.5; } }\n"
                                                   "@media print { Button { color: #00ff00; } }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    EXPECT_EQ( 4u, parsed.sheet.rules().size() );

    render::StyleNode button;
    button.type = "Button";

    const render::StyleResolver light( parsed.sheet, render::StyleNode::root( false ), false );
    EXPECT_FALSE( light.compute( button ).color.has_value() );
    EXPECT_FALSE( light.compute( button ).opacity.has_value() );

    const render::StyleResolver dark( parsed.sheet, render::StyleNode::root( true ), false );
    ASSERT_TRUE( dark.compute( button ).color );
    EXPECT_EQ( render::Color::parse( "#ffffff" )->argb(), dark.compute( button ).color->argb() );

    const render::StyleResolver reduced( parsed.sheet, render::StyleNode::root( false ), true );
    ASSERT_TRUE( reduced.compute( button ).opacity );
    EXPECT_DOUBLE_EQ( 0.5, *reduced.compute( button ).opacity );
}

TEST( ResolverTest, ResolvesCombinatorSelectors )
{
    const auto parsed = render::StyleSheet::parse( "Panel Button { color: #111111; }\n"
                                                   "Panel > Button { color: #222222; }\n"
                                                   "Button { color: #333333; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );

    render::StyleNode panel;
    panel.type = "Panel";
    render::StyleNode group;
    group.type = "Group";
    group.parent = &panel;
    render::StyleNode deep;
    deep.type = "Button";
    deep.parent = &group;
    EXPECT_EQ( render::Color::parse( "#111111" )->argb(), resolver.compute( deep ).color->argb() );

    render::StyleNode direct;
    direct.type = "Button";
    direct.parent = &panel;
    EXPECT_EQ( render::Color::parse( "#222222" )->argb(), resolver.compute( direct ).color->argb() );
}

TEST( ResolverTest, CascadesBySpecificityAndSourceOrder )
{
    const render::ParseResult parsed = render::StyleSheet::parse( kTheme );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );

    const auto plain = resolver.compute( button() );
    ASSERT_TRUE( plain.background_color );
    EXPECT_EQ( render::Color::parse( "#ffffff" )->argb(), plain.background_color->argb() );
    ASSERT_TRUE( plain.border_radius );
    EXPECT_DOUBLE_EQ( 10, plain.border_radius->value );

    auto hovered = button();
    hovered.states = { "hover" };
    EXPECT_EQ( render::Color::parse( "#ff0000" )->argb(), resolver.compute( hovered ).background_color->argb() );

    auto primary = button();
    primary.classes = { "primary" };
    EXPECT_EQ( render::Color::parse( "#00ff00" )->argb(), resolver.compute( primary ).background_color->argb() );

    auto saved = primary;
    saved.id = "save";
    EXPECT_EQ( render::Color::parse( "#0000ff" )->argb(), resolver.compute( saved ).background_color->argb() );

    render::StyleNode both;
    both.classes = { "first", "second" };
    EXPECT_EQ( render::Color::parse( "#222222" )->argb(), resolver.compute( both ).color->argb() );
}

TEST( ResolverTest, ParsesTransformAndTransformOrigin )
{
    const auto parsed = render::StyleSheet::parse(
        "Button { transform: translate(10px, 5%) rotate(90deg) scale(2); "
        "transform-origin: left top; }\n" );
    ASSERT_TRUE( parsed.ok() );

    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode node;
    node.type = "Button";
    const auto style = resolver.compute( node );

    ASSERT_EQ( 3u, style.transforms.size() );
    EXPECT_EQ( render::TransformFunction::Kind::Translate, style.transforms[ 0 ].kind );
    EXPECT_DOUBLE_EQ( 10, style.transforms[ 0 ].x.value );
    EXPECT_EQ( render::Length::Unit::Percent, style.transforms[ 0 ].y.unit );
    EXPECT_DOUBLE_EQ( 5, style.transforms[ 0 ].y.value );

    EXPECT_EQ( render::TransformFunction::Kind::Rotate, style.transforms[ 1 ].kind );
    EXPECT_NEAR( 3.14159265358979323846 / 2.0, style.transforms[ 1 ].angle, 1e-9 );

    EXPECT_EQ( render::TransformFunction::Kind::Scale, style.transforms[ 2 ].kind );
    EXPECT_DOUBLE_EQ( 2, style.transforms[ 2 ].x.value );
    EXPECT_DOUBLE_EQ( 2, style.transforms[ 2 ].y.value );

    ASSERT_TRUE( style.transform_origin_x );
    ASSERT_TRUE( style.transform_origin_y );
    EXPECT_DOUBLE_EQ( 0, style.transform_origin_x->value );
    EXPECT_DOUBLE_EQ( 0, style.transform_origin_y->value );
}

TEST( ResolverTest, SubstitutesVariablesInTransitionShorthand )
{
    const auto parsed = render::StyleSheet::parse(
        ":root { --speed: 300ms; }\nButton { transition: transform var(--speed) ease; }\n" );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode node;
    node.type = "Button";
    const auto style = resolver.compute( node );

    ASSERT_EQ( 1u, style.transitions.size() );
    EXPECT_EQ( "transform", style.transitions[ 0 ].property );
    EXPECT_DOUBLE_EQ( 0.3, style.transitions[ 0 ].duration );
}

TEST( ResolverTest, VariablesFallBackAndDarkRoot )
{
    const render::ParseResult parsed = render::StyleSheet::parse( kTheme );
    ASSERT_TRUE( parsed.ok() );

    const render::StyleResolver light( parsed.sheet, render::StyleNode::root( false ) );
    EXPECT_EQ( "#ffffff", light.variable( "--background" ) );

    const render::StyleResolver dark( parsed.sheet, render::StyleNode::root( true ) );
    EXPECT_EQ( "#101112", dark.variable( "--background" ) );

    render::StyleNode disabled;
    disabled.type = "Button";
    disabled.classes = { "primary" };
    disabled.states = { "disabled" };
    const auto style = dark.compute( disabled );
    ASSERT_TRUE( style.color );
    EXPECT_EQ( render::Color::parse( "#abcdef" )->argb(), style.color->argb() );
}

TEST( ResolverTest, VariableCyclesDoNotLoop )
{
    const auto parsed = render::StyleSheet::parse( ":root { --a: var(--b); --b: var(--a); }\n" );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    EXPECT_TRUE( resolver.variable( "--a" ).has_value() );
    EXPECT_TRUE( resolver.variable( "--b" ).has_value() );
}

TEST( ResolverTest, HostVariablesOverrideRootDeclarations )
{
    const auto parsed = render::StyleSheet::parse(
        ":root { --primary: #112233; --highlight: var(--primary); }\n"
        "Button { background-color: var(--primary); color: var(--highlight); }\n" );
    ASSERT_TRUE( parsed.ok() );

    const std::map< std::string, std::string > overrides { { "--primary", "#ff0000" } };
    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root(), false, overrides );
    render::StyleNode node;
    node.type = "Button";
    const render::ComputedStyle style = resolver.compute( node );

    ASSERT_TRUE( style.background_color.has_value() );
    EXPECT_EQ( 0xFF, style.background_color->red );
    EXPECT_EQ( 0x00, style.background_color->green );
    EXPECT_EQ( 0x00, style.background_color->blue );

    // Variables that reference the overridden name follow it too.
    EXPECT_EQ( "#ff0000", resolver.variable( "--highlight" ) );
    const render::Theme theme = render::Theme::fromStyleSheet( parsed.sheet, false, overrides );
    ASSERT_TRUE( theme.color( "--highlight" ).has_value() );
    EXPECT_EQ( 0xFF, theme.color( "--highlight" )->red );
}

TEST( ThemeTest, ProvidesTypedAccess )
{
    const auto parsed = render::StyleSheet::parse( kTheme );
    ASSERT_TRUE( parsed.ok() );

    const render::Theme theme = render::Theme::fromStyleSheet( parsed.sheet, true );
    EXPECT_EQ( render::Color::parse( "#101112" )->argb(), theme.color( "--background" )->argb() );
    EXPECT_DOUBLE_EQ( 10, theme.length( "--radius" )->value );
    EXPECT_DOUBLE_EQ( 14, theme.length( "--font-size" )->value );
    EXPECT_FALSE( theme.color( "--unknown" ) );
}

TEST( StyleSheetTest, EnforcesInputLimits )
{
    render::ParseOptions options;
    options.maxInputSize = 8;
    auto parsed = render::StyleSheet::parse( "Button { color: #fff; }", options );
    ASSERT_FALSE( parsed.ok() );
    EXPECT_EQ( render::ParseErrorCode::InputTooLarge, parsed.errors.front().code );

    options = { };
    options.maxRules = 1;
    parsed = render::StyleSheet::parse( "A { color: #fff; }\nB { color: #fff; }\n", options );
    ASSERT_FALSE( parsed.ok() );
    EXPECT_EQ( render::ParseErrorCode::TooManyRules, parsed.errors.front().code );

    options = { };
    options.maxDeclarations = 1;
    parsed = render::StyleSheet::parse( "A { color: #fff; background-color: #000; }\n", options );
    ASSERT_FALSE( parsed.ok() );
    EXPECT_EQ( render::ParseErrorCode::TooManyDeclarations, parsed.errors.front().code );
}

TEST( StyleSheetTest, ReportsMachineReadableErrorCodes )
{
    auto parsed = render::StyleSheet::parse( "@font-face { font-family: \"Demo\"; }\n" );
    ASSERT_FALSE( parsed.ok() );
    EXPECT_EQ( render::ParseErrorCode::UnsupportedAtRule, parsed.errors.front().code );

    parsed = render::StyleSheet::parse( "Button::before { color: #fff; }\n" );
    ASSERT_FALSE( parsed.ok() );
    EXPECT_EQ( render::ParseErrorCode::UnsupportedSelector, parsed.errors.front().code );
}

TEST( ResolverTest, InheritsCustomPropertiesFromAncestors )
{
    const auto parsed = render::StyleSheet::parse( ":root { --base: #112233; }\n"
                                                   ".card { --ink: #445566; }\n"
                                                   "Label { color: var(--ink, var(--base)); }\n"
                                                   "Button { color: var(--base); }\n" );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );

    render::StyleNode card;
    card.type = "Panel";
    card.classes = { "card" };

    render::StyleNode label;
    label.type = "Label";
    label.parent = &card;
    EXPECT_EQ( render::Color::parse( "#445566" )->argb(), resolver.compute( label ).color->argb() );

    render::StyleNode button;
    button.type = "Button";
    button.parent = &card;
    EXPECT_EQ( render::Color::parse( "#112233" )->argb(), resolver.compute( button ).color->argb() );
}

TEST( ValueTest, ParsesNamedColours )
{
    EXPECT_EQ( render::Color::parse( "red" )->argb(), render::Color::parse( "#ff0000" )->argb() );
    EXPECT_EQ( render::Color::parse( "white" )->argb(), render::Color::parse( "#ffffff" )->argb() );
    EXPECT_FALSE( render::Color::parse( "not-a-colour" ) );
}

TEST( ValueTest, ParsesColoursAndLengths )
{
    EXPECT_EQ( render::Color::parse( "#abc" )->argb(), render::Color::parse( "rgb(170, 187, 204)" )->argb() );
    EXPECT_EQ( 0x80FFFFFFu, render::Color::parse( "#ffffff80" )->argb() );
    EXPECT_FALSE( render::Color::parse( "#12" ) );

    EXPECT_DOUBLE_EQ( 12, render::Length::parse( "12px" )->value );
    EXPECT_EQ( render::Length::Unit::Percent, render::Length::parse( "50%" )->unit );
    EXPECT_FALSE( render::Length::parse( "12pt" ) );

    const auto rem = render::Length::parse( "1.5rem" );
    ASSERT_TRUE( rem );
    EXPECT_EQ( render::Length::Unit::Rem, rem->unit );
    EXPECT_DOUBLE_EQ( 21, rem->resolve( 0, 14 ) );

    const auto calc = render::Length::parse( "calc(10px + 2 * 3px)" );
    ASSERT_TRUE( calc );
    EXPECT_EQ( render::Length::Unit::Pixels, calc->unit );
    EXPECT_DOUBLE_EQ( 16, calc->value );

    const auto percent = render::Length::parse( "calc((100% - 50%) / 2)" );
    ASSERT_TRUE( percent );
    EXPECT_EQ( render::Length::Unit::Percent, percent->unit );
    EXPECT_DOUBLE_EQ( 25, percent->value );

    const auto em = render::Length::parse( "calc(1em + 0.5em)" );
    ASSERT_TRUE( em );
    EXPECT_EQ( render::Length::Unit::Em, em->unit );
    EXPECT_DOUBLE_EQ( 1.5, em->value );

    EXPECT_FALSE( render::Length::parse( "calc(50% + 2px)" ) );
    EXPECT_FALSE( render::Length::parse( "calc(10px / 0)" ) );
}

TEST( StyleSheetTest, IgnoresCommentsBetweenDeclarations )
{
    const auto parsed = render::StyleSheet::parse( ":root { --a: #fff; /* note */ --b: #000; }\n" );
    ASSERT_TRUE( parsed.ok() );
    ASSERT_EQ( 1u, parsed.sheet.rules().size() );
    EXPECT_EQ( 2u, parsed.sheet.rules()[ 0 ].declarations.size() );
}

TEST( StyleSheetTest, CustomPropertyNamesKeepTheirCase )
{
    const auto parsed
        = render::StyleSheet::parse( ":root { --ColorBrand: #123456; }\nButton { color: var(--ColorBrand); }\n" );
    ASSERT_TRUE( parsed.ok() );
    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    EXPECT_EQ( "#123456", resolver.variable( "--ColorBrand" ) );
    EXPECT_FALSE( resolver.variable( "--colorbrand" ) );

    render::StyleNode button;
    button.type = "Button";
    EXPECT_EQ( render::Color::parse( "#123456" )->argb(), resolver.compute( button ).color->argb() );
}

TEST( FluentThemeTest, MapsTokensToReferenceWidgets )
{
    std::ifstream file( std::string( LINGMO_GRAPHICS_THEME_DIR ) + "/fluent.css" );
    ASSERT_TRUE( file ) << "Cannot open the Fluent theme";
    std::ostringstream buffer;
    buffer << file.rdbuf();

    const auto parsed = render::StyleSheet::parse( buffer.str() );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    const render::StyleResolver light( parsed.sheet, render::StyleNode::root( false ) );
    render::StyleNode primary;
    primary.type = "Button";
    primary.classes = { "primary" };
    const auto primaryStyle = light.compute( primary );
    ASSERT_TRUE( primaryStyle.background_color );
    EXPECT_EQ( render::Color::parse( "#0078d4" )->argb(), primaryStyle.background_color->argb() );
    ASSERT_TRUE( primaryStyle.border_radius );
    EXPECT_DOUBLE_EQ( 4, primaryStyle.border_radius->value );

    const render::StyleResolver dark( parsed.sheet, render::StyleNode::root( true ) );
    EXPECT_EQ( render::Color::parse( "#106ebe" )->argb(), dark.compute( primary ).background_color->argb() );

    render::StyleNode field;
    field.type = "TextField";
    field.states = { "focus" };
    const auto fieldStyle = light.compute( field );
    ASSERT_TRUE( fieldStyle.border_width );
    ASSERT_TRUE( fieldStyle.border_color );
    EXPECT_DOUBLE_EQ( 2, *fieldStyle.border_width );
    EXPECT_EQ( render::Color::parse( "#0078d4" )->argb(), fieldStyle.border_color->argb() );

    const render::Theme lightTheme = render::Theme::fromStyleSheet( parsed.sheet, false );
    const render::Theme darkTheme = render::Theme::fromStyleSheet( parsed.sheet, true );
    EXPECT_EQ( render::Color::parse( "#ffffff" )->argb(), lightTheme.color( "--colorNeutralBackground1" )->argb() );
    EXPECT_EQ( render::Color::parse( "#ffffff" )->argb(), lightTheme.color( "--background" )->argb() );
    EXPECT_EQ( render::Color::parse( "#292929" )->argb(), darkTheme.color( "--background" )->argb() );
}

TEST( MaterialYouThemeTest, MapsBeerCssTokensToReferenceWidgets )
{
    std::ifstream file( std::string( LINGMO_GRAPHICS_THEME_DIR ) + "/material-you.css" );
    ASSERT_TRUE( file ) << "Cannot open the Material You theme";
    std::ostringstream buffer;
    buffer << file.rdbuf();

    const auto parsed = render::StyleSheet::parse( buffer.str() );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    const render::StyleResolver light( parsed.sheet, render::StyleNode::root( false ) );
    render::StyleNode primary;
    primary.type = "Button";
    primary.classes = { "primary" };
    const auto primaryStyle = light.compute( primary );
    ASSERT_TRUE( primaryStyle.background_color );
    EXPECT_EQ( render::Color::parse( "#6750a4" )->argb(), primaryStyle.background_color->argb() );
    ASSERT_TRUE( primaryStyle.border_radius );
    EXPECT_DOUBLE_EQ( 20, primaryStyle.border_radius->value );
    ASSERT_TRUE( primaryStyle.color );
    EXPECT_EQ( render::Color::parse( "#ffffff" )->argb(), primaryStyle.color->argb() );

    const render::StyleResolver dark( parsed.sheet, render::StyleNode::root( true ) );
    EXPECT_EQ( render::Color::parse( "#cfbcff" )->argb(), dark.compute( primary ).background_color->argb() );

    render::StyleNode field;
    field.type = "TextField";
    field.classes = { "border" };
    field.states = { "focus" };
    const auto fieldStyle = light.compute( field );
    ASSERT_TRUE( fieldStyle.border_width );
    ASSERT_TRUE( fieldStyle.border_color );
    EXPECT_DOUBLE_EQ( 2, *fieldStyle.border_width );
    EXPECT_EQ( render::Color::parse( "#6750a4" )->argb(), fieldStyle.border_color->argb() );

    const render::Theme lightTheme = render::Theme::fromStyleSheet( parsed.sheet, false );
    EXPECT_EQ( render::Color::parse( "#fffbff" )->argb(), lightTheme.color( "--background" )->argb() );
    EXPECT_EQ( render::Color::parse( "#6750a4" )->argb(), lightTheme.color( "--highlight" )->argb() );
    EXPECT_TRUE( lightTheme.color( "--switch-handle-on" ).has_value() );

    // The theme drives the state transitions the reference controls animate.
    ASSERT_FALSE( primaryStyle.transitions.empty() );
    EXPECT_DOUBLE_EQ( 0.2, primaryStyle.transitions.front().duration );
}

TEST( StyleSheetTest, ParsesKeyframesAndAnimation )
{
    const auto parsed = render::StyleSheet::parse( "@keyframes fade { from { opacity: 0; } 50% { opacity: 0.5; } "
                                                   "to { opacity: 1; } }\n"
                                                   "Button { animation: fade 200ms ease 100ms infinite alternate; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    ASSERT_EQ( 1u, parsed.sheet.keyframes().size() );
    const render::Keyframes* frames = parsed.sheet.keyframes( "fade" );
    ASSERT_NE( nullptr, frames );
    ASSERT_EQ( 3u, frames->steps.size() );
    EXPECT_DOUBLE_EQ( 0.0, frames->steps[ 0 ].offset );
    EXPECT_DOUBLE_EQ( 0.5, frames->steps[ 1 ].offset );
    EXPECT_DOUBLE_EQ( 1.0, frames->steps[ 2 ].offset );

    render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode button;
    button.type = "Button";
    const render::ComputedStyle style = resolver.compute( button );
    ASSERT_EQ( 1u, style.animations.size() );
    EXPECT_EQ( "fade", style.animations[ 0 ].name );
    EXPECT_DOUBLE_EQ( 0.2, style.animations[ 0 ].duration );
    EXPECT_DOUBLE_EQ( 0.1, style.animations[ 0 ].delay );
    EXPECT_TRUE( std::isinf( style.animations[ 0 ].iterations ) );
    EXPECT_TRUE( style.animations[ 0 ].alternate );

    const auto steps = resolver.resolveKeyframes( "fade", style.custom_properties );
    ASSERT_EQ( 3u, steps.size() );
    ASSERT_TRUE( steps[ 0 ].style.opacity );
    EXPECT_DOUBLE_EQ( 0.0, *steps[ 0 ].style.opacity );
    ASSERT_TRUE( steps[ 1 ].style.opacity );
    EXPECT_DOUBLE_EQ( 0.5, *steps[ 1 ].style.opacity );
}

TEST( StyleSheetTest, ReportsInvalidKeyframes )
{
    const auto parsed = render::StyleSheet::parse( "@keyframes fade { middle { opacity: 1; } }\n" );
    EXPECT_FALSE( parsed.ok() );
    EXPECT_EQ( render::ParseErrorCode::InvalidKeyframes, parsed.errors.front().code );
}

TEST( ResolverTest, ParsesTransitionShorthand )
{
    const auto parsed = render::StyleSheet::parse( "Button { background-color: #000000; transition: background-color 100ms "
                                                   "linear 50ms, color 0.2s ease; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode button;
    button.type = "Button";
    const render::ComputedStyle style = resolver.compute( button );

    ASSERT_EQ( 2u, style.transitions.size() );
    EXPECT_EQ( "background-color", style.transitions[ 0 ].property );
    EXPECT_DOUBLE_EQ( 0.1, style.transitions[ 0 ].duration );
    EXPECT_DOUBLE_EQ( 0.05, style.transitions[ 0 ].delay );
    EXPECT_DOUBLE_EQ( 0.0, style.transitions[ 0 ].timing[ 0 ] );
    EXPECT_DOUBLE_EQ( 0.0, style.transitions[ 0 ].timing[ 1 ] );
    EXPECT_DOUBLE_EQ( 1.0, style.transitions[ 0 ].timing[ 2 ] );
    EXPECT_DOUBLE_EQ( 1.0, style.transitions[ 0 ].timing[ 3 ] );

    EXPECT_EQ( "color", style.transitions[ 1 ].property );
    EXPECT_DOUBLE_EQ( 0.2, style.transitions[ 1 ].duration );
    EXPECT_DOUBLE_EQ( 0.25, style.transitions[ 1 ].timing[ 0 ] );
}

TEST( ResolverTest, ParsesStepsTiming )
{
    const auto parsed = render::StyleSheet::parse(
        "Button { opacity: 1; transition: opacity 100ms steps(4, start); }\n"
        "Label { opacity: 1; transition: opacity 100ms step-end; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode button;
    button.type = "Button";
    const auto buttonStyle = resolver.compute( button );
    ASSERT_EQ( 1u, buttonStyle.transitions.size() );
    EXPECT_EQ( 4, buttonStyle.transitions[ 0 ].timing_steps );
    EXPECT_TRUE( buttonStyle.transitions[ 0 ].timing_step_start );

    render::StyleNode label;
    label.type = "Label";
    const auto labelStyle = resolver.compute( label );
    ASSERT_EQ( 1u, labelStyle.transitions.size() );
    EXPECT_EQ( 1, labelStyle.transitions[ 0 ].timing_steps );
    EXPECT_FALSE( labelStyle.transitions[ 0 ].timing_step_start );
}

TEST( ResolverTest, ParsesTransitionLonghandsAndVariableTime )
{
    const auto parsed = render::StyleSheet::parse( ":root { --time: 250ms; }\n"
                                                   "Button { color: #000000; background-color: #111111;\n"
                                                   "  transition-property: color, background-color;\n"
                                                   "  transition-duration: var(--time);\n"
                                                   "  transition-delay: 10ms;\n"
                                                   "  transition-timing-function: ease-in-out; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode button;
    button.type = "Button";
    const render::ComputedStyle style = resolver.compute( button );

    ASSERT_EQ( 2u, style.transitions.size() );
    for ( const render::TransitionSpec& transition : style.transitions )
    {
        EXPECT_DOUBLE_EQ( 0.25, transition.duration );
        EXPECT_DOUBLE_EQ( 0.01, transition.delay );
    }
    EXPECT_EQ( "color", style.transitions[ 0 ].property );
    EXPECT_EQ( "background-color", style.transitions[ 1 ].property );
}

TEST( StyleSheetTest, EvaluatesSupportsConditions )
{
    const auto parsed = render::StyleSheet::parse( "@supports (display: flex) { Button { color: #ff0000; } }\n"
                                                   "@supports (display: grid) { Button { color: #00ff00; } }\n"
                                                   "@supports not (display: grid) { Button { background-color: "
                                                   "#0000ff; } }\n"
                                                   "@supports (unknown-property: 1px) { Button { opacity: 0.5; } }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    ASSERT_EQ( 4u, parsed.sheet.rules().size() );
    EXPECT_TRUE( parsed.sheet.rules()[ 0 ].supported );
    EXPECT_FALSE( parsed.sheet.rules()[ 1 ].supported );
    EXPECT_TRUE( parsed.sheet.rules()[ 2 ].supported );
    EXPECT_FALSE( parsed.sheet.rules()[ 3 ].supported );

    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode button;
    button.type = "Button";
    const render::ComputedStyle style = resolver.compute( button );
    ASSERT_TRUE( style.color );
    EXPECT_EQ( render::Color::parse( "#ff0000" )->argb(), style.color->argb() );
    ASSERT_TRUE( style.background_color );
    EXPECT_EQ( render::Color::parse( "#0000ff" )->argb(), style.background_color->argb() );
    EXPECT_FALSE( style.opacity.has_value() );
}

TEST( ResolverTest, ParsesBoxModelProperties )
{
    const auto parsed = render::StyleSheet::parse(
        "Button { padding: 4px 8px 6px; margin: 2px 10px; width: 120px; height: 40px;\n"
        "  min-width: 80px; max-height: 64px; gap: 6px; display: flex;\n"
        "  flex-direction: column-reverse; justify-content: space-between;\n"
        "  align-items: center; flex-wrap: wrap; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode button;
    button.type = "Button";
    const render::ComputedStyle style = resolver.compute( button );

    ASSERT_TRUE( style.padding.top );
    ASSERT_TRUE( style.padding.right );
    ASSERT_TRUE( style.padding.bottom );
    ASSERT_TRUE( style.padding.left );
    EXPECT_DOUBLE_EQ( 4, style.padding.top->value );
    EXPECT_DOUBLE_EQ( 8, style.padding.right->value );
    EXPECT_DOUBLE_EQ( 6, style.padding.bottom->value );
    EXPECT_DOUBLE_EQ( 8, style.padding.left->value );

    ASSERT_TRUE( style.margin.top );
    ASSERT_TRUE( style.margin.right );
    EXPECT_DOUBLE_EQ( 2, style.margin.top->value );
    EXPECT_DOUBLE_EQ( 10, style.margin.right->value );

    ASSERT_TRUE( style.width );
    ASSERT_TRUE( style.height );
    EXPECT_DOUBLE_EQ( 120, style.width->value );
    EXPECT_DOUBLE_EQ( 40, style.height->value );
    ASSERT_TRUE( style.min_width );
    ASSERT_TRUE( style.max_height );
    EXPECT_DOUBLE_EQ( 80, style.min_width->value );
    EXPECT_DOUBLE_EQ( 64, style.max_height->value );
    ASSERT_TRUE( style.gap );
    EXPECT_DOUBLE_EQ( 6, style.gap->value );

    ASSERT_TRUE( style.display );
    EXPECT_EQ( render::Display::Flex, *style.display );
    ASSERT_TRUE( style.flex_direction );
    EXPECT_EQ( render::FlexDirection::ColumnReverse, *style.flex_direction );
    ASSERT_TRUE( style.justify_content );
    EXPECT_EQ( render::JustifyContent::SpaceBetween, *style.justify_content );
    ASSERT_TRUE( style.align_items );
    EXPECT_EQ( render::AlignItems::Center, *style.align_items );
    ASSERT_TRUE( style.flex_wrap );
    EXPECT_EQ( render::FlexWrap::Wrap, *style.flex_wrap );
}

TEST( ResolverTest, ParsesBoxShadowLayers )
{
    const auto parsed = render::StyleSheet::parse(
        "Button { box-shadow: 0 2px 6px rgba(0, 0, 0, 0.5), inset 0 0 0 1px #ff0000; }\n" );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;

    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode button;
    button.type = "Button";
    const render::ComputedStyle style = resolver.compute( button );

    ASSERT_EQ( 2u, style.box_shadows.size() );
    EXPECT_FALSE( style.box_shadows[ 0 ].inset );
    EXPECT_DOUBLE_EQ( 0, style.box_shadows[ 0 ].offset_x.value );
    EXPECT_DOUBLE_EQ( 2, style.box_shadows[ 0 ].offset_y.value );
    EXPECT_DOUBLE_EQ( 6, style.box_shadows[ 0 ].blur.value );
    EXPECT_DOUBLE_EQ( 0, style.box_shadows[ 0 ].spread.value );
    EXPECT_EQ( 0x80u, style.box_shadows[ 0 ].color.alpha );

    EXPECT_TRUE( style.box_shadows[ 1 ].inset );
    EXPECT_DOUBLE_EQ( 1, style.box_shadows[ 1 ].spread.value );
    EXPECT_EQ( render::Color::parse( "#ff0000" )->argb(), style.box_shadows[ 1 ].color.argb() );
}

TEST( StyleSheetTest, ResolvesImportsRecursively )
{
    const std::filesystem::path directory
        = std::filesystem::temp_directory_path() / "lingmo-graphics-import-tests";
    std::filesystem::create_directories( directory );
    {
        std::ofstream base( directory / "base.css" );
        base << "Button { color: #111111; }\n"
             << "@import \"nested.css\";\n"
             << "Label { color: #333333; }\n";
    }
    {
        std::ofstream nested( directory / "nested.css" );
        nested << "Switch { color: #222222; }\n";
    }

    const auto parsed = render::StyleSheet::parseFile( ( directory / "base.css" ).string() );
    ASSERT_TRUE( parsed.ok() ) << parsed.errors.front().message;
    ASSERT_EQ( 3u, parsed.sheet.rules().size() );

    const render::StyleResolver resolver( parsed.sheet, render::StyleNode::root() );
    render::StyleNode toggle;
    toggle.type = "Switch";
    ASSERT_TRUE( resolver.compute( toggle ).color );
    EXPECT_EQ( render::Color::parse( "#222222" )->argb(), resolver.compute( toggle ).color->argb() );

    // Imports are only resolved by parseFile; a plain text parse reports them.
    const auto textParsed = render::StyleSheet::parse( "@import \"nested.css\";\n" );
    ASSERT_FALSE( textParsed.ok() );
    EXPECT_EQ( render::ParseErrorCode::ImportFailed, textParsed.errors.front().code );
}

TEST( StyleSheetTest, ReportsImportCycles )
{
    const std::filesystem::path directory
        = std::filesystem::temp_directory_path() / "lingmo-graphics-import-cycle";
    std::filesystem::create_directories( directory );
    {
        std::ofstream first( directory / "first.css" );
        first << "@import \"second.css\";\n";
    }
    {
        std::ofstream second( directory / "second.css" );
        second << "@import \"first.css\";\n";
    }

    const auto parsed = render::StyleSheet::parseFile( ( directory / "first.css" ).string() );
    ASSERT_FALSE( parsed.ok() );
    EXPECT_EQ( render::ParseErrorCode::ImportFailed, parsed.errors.front().code );
}


