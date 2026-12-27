// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/resolver.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <set>
#include <utility>

#include "lingmo/graphics/value.h"

namespace Lingmo::render
{

namespace
{

bool
isSpace( char c )
{
    return std::isspace( static_cast< unsigned char >( c ) ) != 0;
}

std::string_view
trimmed( std::string_view text )
{
    while ( !text.empty() && isSpace( text.front() ) )
    {
        text.remove_prefix( 1 );
    }
    while ( !text.empty() && isSpace( text.back() ) )
    {
        text.remove_suffix( 1 );
    }
    return text;
}

bool
isCustomProperty( std::string_view property )
{
    return property.rfind( "--", 0 ) == 0;
}

std::vector< std::pair< int, const Rule* > >
orderedRules( const StyleSheet& sheet, const StyleNode& node, bool dark, bool reduced_motion )
{
    std::vector< std::pair< int, const Rule* > > matched;
    for ( const Rule& rule : sheet.rules() )
    {
        if ( !rule.supported || !rule.media.matches( dark, reduced_motion ) )
        {
            continue;
        }
        int specificity = -1;
        for ( const Selector& selector : rule.selectors )
        {
            if ( selector.matches( node ) )
            {
                specificity = std::max( specificity, selector.specificity() );
            }
        }
        if ( specificity >= 0 )
        {
            matched.emplace_back( specificity, &rule );
        }
    }
    std::stable_sort( matched.begin(),
                      matched.end(),
                      []( const auto& a, const auto& b )
                      {
                          if ( a.first != b.first )
                          {
                              return a.first < b.first;
                          }
                          return a.second->order < b.second->order;
                      } );
    return matched;
}

// Substitutes every var() call in the value, not only a whole-value one, so
// shorthands such as `transition: all var(--duration) ease` resolve too.
std::optional< std::string >
resolveValue( std::string_view value,
              const std::map< std::string, std::string >& variables,
              std::set< std::string >& active,
              int depth )
{
    const std::string_view text = trimmed( value );
    if ( depth > 16 )
    {
        return std::nullopt;
    }

    std::string result;
    std::size_t cursor = 0;
    while ( true )
    {
        const std::size_t start = text.find( "var(", cursor );
        if ( start == std::string_view::npos )
        {
            result.append( text.substr( cursor ) );
            return result;
        }
        result.append( text.substr( cursor, start - cursor ) );

        int parentheses = 0;
        std::size_t end = std::string_view::npos;
        for ( std::size_t i = start + 4; i < text.size(); ++i )
        {
            if ( text[ i ] == '(' )
            {
                ++parentheses;
            }
            else if ( text[ i ] == ')' )
            {
                if ( parentheses == 0 )
                {
                    end = i;
                    break;
                }
                --parentheses;
            }
        }
        if ( end == std::string_view::npos )
        {
            result.append( text.substr( start ) );
            return result;
        }

        const std::string_view inner = trimmed( text.substr( start + 4, end - start - 4 ) );

        int innerParentheses = 0;
        std::size_t comma = std::string_view::npos;
        for ( std::size_t i = 0; i < inner.size(); ++i )
        {
            if ( inner[ i ] == '(' )
            {
                ++innerParentheses;
            }
            else if ( inner[ i ] == ')' )
            {
                --innerParentheses;
            }
            else if ( inner[ i ] == ',' && innerParentheses == 0 )
            {
                comma = i;
                break;
            }
        }

        const std::string name( trimmed( inner.substr( 0, comma ) ) );
        const auto found = variables.find( name );
        std::optional< std::string > replacement;
        if ( found != variables.end() && !active.contains( name ) )
        {
            active.insert( name );
            replacement = resolveValue( found->second, variables, active, depth + 1 );
            active.erase( name );
        }
        if ( !replacement && comma != std::string_view::npos )
        {
            replacement = resolveValue( inner.substr( comma + 1 ), variables, active, depth + 1 );
        }
        if ( !replacement )
        {
            return std::nullopt;
        }
        result.append( *replacement );
        cursor = end + 1;
    }
}

std::vector< std::string_view >
splitCommas( std::string_view text )
{
    std::vector< std::string_view > parts;
    int parentheses = 0;
    std::size_t begin = 0;
    for ( std::size_t i = 0; i < text.size(); ++i )
    {
        if ( text[ i ] == '(' )
        {
            ++parentheses;
        }
        else if ( text[ i ] == ')' )
        {
            --parentheses;
        }
        else if ( text[ i ] == ',' && parentheses <= 0 )
        {
            parts.push_back( trimmed( text.substr( begin, i - begin ) ) );
            begin = i + 1;
        }
    }
    parts.push_back( trimmed( text.substr( begin ) ) );
    return parts;
}

// Splits on whitespace outside parentheses, so cubic-bezier() stays one token.
std::vector< std::string_view >
splitWhitespace( std::string_view text )
{
    std::vector< std::string_view > tokens;
    int parentheses = 0;
    std::size_t begin = 0;
    for ( std::size_t i = 0; i <= text.size(); ++i )
    {
        const char c = i < text.size() ? text[ i ] : ' ';
        if ( i < text.size() )
        {
            if ( c == '(' )
            {
                ++parentheses;
            }
            else if ( c == ')' )
            {
                --parentheses;
            }
        }
        if ( i == text.size() || ( isSpace( c ) && parentheses <= 0 ) )
        {
            if ( i > begin )
            {
                tokens.push_back( text.substr( begin, i - begin ) );
            }
            begin = i + 1;
        }
    }
    return tokens;
}

std::optional< double >
parseTime( std::string_view text )
{
    text = trimmed( text );
    if ( text.empty() )
    {
        return std::nullopt;
    }

    double factor = 1.0;
    if ( text.ends_with( "ms" ) )
    {
        factor = 0.001;
        text.remove_suffix( 2 );
    }
    else if ( text.ends_with( "s" ) )
    {
        text.remove_suffix( 1 );
    }

    const auto number = parseNumber( trimmed( text ) );
    if ( !number || *number < 0 )
    {
        return std::nullopt;
    }
    return *number * factor;
}

struct TimingFunction
{
    std::array< double, 4 > bezier { 0.25, 0.1, 0.25, 1.0 };
    int steps = 0;
    bool step_start = false;
};

std::string
lowered( std::string_view text )
{
    std::string result( text );
    std::transform( result.begin(),
                    result.end(),
                    result.begin(),
                    []( unsigned char c ) { return static_cast< char >( std::tolower( c ) ); } );
    return result;
}

std::optional< TimingFunction >
parseTiming( std::string_view text )
{
    text = trimmed( text );
    if ( text == "linear" )
    {
        return TimingFunction { { 0, 0, 1, 1 } };
    }
    if ( text == "ease" )
    {
        return TimingFunction { { 0.25, 0.1, 0.25, 1.0 } };
    }
    if ( text == "ease-in" )
    {
        return TimingFunction { { 0.42, 0, 1, 1 } };
    }
    if ( text == "ease-out" )
    {
        return TimingFunction { { 0, 0, 0.58, 1 } };
    }
    if ( text == "ease-in-out" )
    {
        return TimingFunction { { 0.42, 0, 0.58, 1 } };
    }
    if ( text == "step-start" || text == "step-end" )
    {
        TimingFunction timing;
        timing.steps = 1;
        timing.step_start = text == "step-start";
        return timing;
    }
    if ( text.rfind( "cubic-bezier(", 0 ) == 0 && text.back() == ')' )
    {
        const std::string_view inner = text.substr( 13, text.size() - 14 );
        const std::vector< std::string_view > parts = splitCommas( inner );
        if ( parts.size() != 4 )
        {
            return std::nullopt;
        }
        TimingFunction timing;
        for ( std::size_t i = 0; i < 4; ++i )
        {
            const auto number = parseNumber( trimmed( parts[ i ] ) );
            if ( !number )
            {
                return std::nullopt;
            }
            timing.bezier[ i ] = *number;
        }
        return timing;
    }
    if ( text.rfind( "steps(", 0 ) == 0 && text.back() == ')' )
    {
        const std::string_view inner = text.substr( 6, text.size() - 7 );
        const std::vector< std::string_view > parts = splitCommas( inner );
        if ( parts.empty() || parts.size() > 2 )
        {
            return std::nullopt;
        }
        const auto count = parseNumber( trimmed( parts[ 0 ] ) );
        if ( !count || *count < 1 )
        {
            return std::nullopt;
        }
        TimingFunction timing;
        timing.steps = int( std::lround( *count ) );
        if ( parts.size() == 2 )
        {
            const std::string mode = lowered( trimmed( parts[ 1 ] ) );
            if ( mode == "start" || mode == "jump-start" )
            {
                timing.step_start = true;
            }
            else if ( mode != "end" && mode != "jump-end" )
            {
                return std::nullopt;
            }
        }
        return timing;
    }
    return std::nullopt;
}

// Collects the transition shorthand and longhands in cascade order. A shorthand
// rewrites all four lists; a longhand replaces its own list.
struct TransitionBuilder
{
    bool touched = false;
    std::vector< std::string > properties;
    std::vector< std::string > durations;
    std::vector< std::string > delays;
    std::vector< std::string > timings;

    void setList( std::vector< std::string >& target, std::string_view value )
    {
        touched = true;
        target.clear();
        for ( const std::string_view part : splitCommas( value ) )
        {
            if ( !part.empty() )
            {
                target.emplace_back( part );
            }
        }
    }

    void parseShorthand( std::string_view value )
    {
        touched = true;
        properties.clear();
        durations.clear();
        delays.clear();
        timings.clear();

        if ( trimmed( value ) == "none" )
        {
            return;
        }

        for ( const std::string_view part : splitCommas( value ) )
        {
            std::string property;
            std::string duration;
            std::string delay;
            std::string timing;
            for ( const std::string_view token : splitWhitespace( part ) )
            {
                if ( parseTime( token ) )
                {
                    if ( duration.empty() )
                    {
                        duration = std::string( token );
                    }
                    else if ( delay.empty() )
                    {
                        delay = std::string( token );
                    }
                }
                else if ( parseTiming( token ) )
                {
                    timing = std::string( token );
                }
                else
                {
                    property = std::string( token );
                }
            }
            properties.push_back( property.empty() ? "all" : property );
            // Keep one slot per part, even when a time or a curve is omitted,
            // so the lists stay aligned index by index.
            durations.push_back( std::move( duration ) );
            delays.push_back( std::move( delay ) );
            timings.push_back( std::move( timing ) );
        }
    }

    std::vector< TransitionSpec > build() const
    {
        std::vector< TransitionSpec > specs;
        if ( !touched )
        {
            return specs;
        }

        const std::size_t count = std::max( { properties.size(), durations.size(), delays.size(), timings.size() } );
        for ( std::size_t i = 0; i < count; ++i )
        {
            TransitionSpec spec;
            if ( !properties.empty() )
            {
                spec.property = properties[ i % properties.size() ];
            }
            if ( spec.property == "none" )
            {
                continue;
            }
            if ( !durations.empty() )
            {
                spec.duration = parseTime( durations[ i % durations.size() ] ).value_or( 0 );
            }
            if ( !delays.empty() )
            {
                spec.delay = parseTime( delays[ i % delays.size() ] ).value_or( 0 );
            }
            if ( !timings.empty() )
            {
                const auto timing = parseTiming( timings[ i % timings.size() ] );
                if ( timing )
                {
                    spec.timing = timing->bezier;
                    spec.timing_steps = timing->steps;
                    spec.timing_step_start = timing->step_start;
                }
            }
            specs.push_back( std::move( spec ) );
        }
        return specs;
    }
};

bool
applyEdgeLonghand( Edges& edges, std::string_view side, std::string_view value )
{
    const auto length = Length::parse( value );
    if ( !length )
    {
        return false;
    }
    if ( side == "top" )
    {
        edges.top = *length;
    }
    else if ( side == "right" )
    {
        edges.right = *length;
    }
    else if ( side == "bottom" )
    {
        edges.bottom = *length;
    }
    else if ( side == "left" )
    {
        edges.left = *length;
    }
    else
    {
        return false;
    }
    return true;
}

// `padding` / `margin`: one to four lengths following the CSS shorthand order.
bool
applyEdgeShorthand( Edges& edges, std::string_view value )
{
    const std::vector< std::string_view > tokens = splitWhitespace( value );
    if ( tokens.empty() || tokens.size() > 4 )
    {
        return false;
    }
    std::array< std::optional< Length >, 4 > lengths;
    for ( std::size_t i = 0; i < tokens.size(); ++i )
    {
        lengths[ i ] = Length::parse( tokens[ i ] );
        if ( !lengths[ i ] )
        {
            return false;
        }
    }

    Edges result;
    switch ( tokens.size() )
    {
    case 1:
        result.top = result.right = result.bottom = result.left = lengths[ 0 ];
        break;
    case 2:
        result.top = result.bottom = lengths[ 0 ];
        result.right = result.left = lengths[ 1 ];
        break;
    case 3:
        result.top = lengths[ 0 ];
        result.right = result.left = lengths[ 1 ];
        result.bottom = lengths[ 2 ];
        break;
    default:
        result.top = lengths[ 0 ];
        result.right = lengths[ 1 ];
        result.bottom = lengths[ 2 ];
        result.left = lengths[ 3 ];
        break;
    }
    edges = result;
    return true;
}

std::optional< Display >
parseDisplay( std::string_view value )
{
    const std::string text = lowered( value );
    if ( text == "block" )
    {
        return Display::Block;
    }
    if ( text == "inline" )
    {
        return Display::Inline;
    }
    if ( text == "flex" )
    {
        return Display::Flex;
    }
    if ( text == "inline-flex" )
    {
        return Display::InlineFlex;
    }
    if ( text == "none" )
    {
        return Display::None;
    }
    return std::nullopt;
}

std::optional< FlexDirection >
parseFlexDirection( std::string_view value )
{
    const std::string text = lowered( value );
    if ( text == "row" )
    {
        return FlexDirection::Row;
    }
    if ( text == "row-reverse" )
    {
        return FlexDirection::RowReverse;
    }
    if ( text == "column" )
    {
        return FlexDirection::Column;
    }
    if ( text == "column-reverse" )
    {
        return FlexDirection::ColumnReverse;
    }
    return std::nullopt;
}

std::optional< JustifyContent >
parseJustifyContent( std::string_view value )
{
    const std::string text = lowered( value );
    if ( text == "flex-start" || text == "start" )
    {
        return JustifyContent::FlexStart;
    }
    if ( text == "flex-end" || text == "end" )
    {
        return JustifyContent::FlexEnd;
    }
    if ( text == "center" )
    {
        return JustifyContent::Center;
    }
    if ( text == "space-between" )
    {
        return JustifyContent::SpaceBetween;
    }
    if ( text == "space-around" )
    {
        return JustifyContent::SpaceAround;
    }
    if ( text == "space-evenly" )
    {
        return JustifyContent::SpaceEvenly;
    }
    return std::nullopt;
}

std::optional< AlignItems >
parseAlignItems( std::string_view value )
{
    const std::string text = lowered( value );
    if ( text == "stretch" )
    {
        return AlignItems::Stretch;
    }
    if ( text == "flex-start" || text == "start" )
    {
        return AlignItems::FlexStart;
    }
    if ( text == "flex-end" || text == "end" )
    {
        return AlignItems::FlexEnd;
    }
    if ( text == "center" )
    {
        return AlignItems::Center;
    }
    if ( text == "baseline" )
    {
        return AlignItems::Baseline;
    }
    return std::nullopt;
}

std::optional< FlexWrap >
parseFlexWrap( std::string_view value )
{
    const std::string text = lowered( value );
    if ( text == "nowrap" )
    {
        return FlexWrap::NoWrap;
    }
    if ( text == "wrap" )
    {
        return FlexWrap::Wrap;
    }
    if ( text == "wrap-reverse" )
    {
        return FlexWrap::WrapReverse;
    }
    return std::nullopt;
}

// `box-shadow: [inset] <x> <y> [blur] [spread] <colour>`, comma separated.
bool
applyBoxShadow( std::vector< BoxShadow >& shadows, std::string_view value )
{
    const std::string_view text = trimmed( value );
    if ( lowered( text ) == "none" )
    {
        shadows.clear();
        return true;
    }

    std::vector< BoxShadow > parsed;
    for ( const std::string_view part : splitCommas( text ) )
    {
        BoxShadow shadow;
        std::vector< Length > lengths;
        bool valid = true;
        for ( const std::string_view token : splitWhitespace( part ) )
        {
            if ( lowered( token ) == "inset" )
            {
                shadow.inset = true;
                continue;
            }
            if ( auto color = Color::parse( token ) )
            {
                shadow.color = *color;
                continue;
            }
            if ( auto length = Length::parse( token ) )
            {
                lengths.push_back( *length );
                continue;
            }
            valid = false;
            break;
        }
        if ( !valid || lengths.size() < 2 || lengths.size() > 4 )
        {
            return false;
        }
        shadow.offset_x = lengths[ 0 ];
        shadow.offset_y = lengths[ 1 ];
        if ( lengths.size() >= 3 )
        {
            shadow.blur = lengths[ 2 ];
        }
        if ( lengths.size() == 4 )
        {
            shadow.spread = lengths[ 3 ];
        }
        parsed.push_back( shadow );
    }
    if ( parsed.empty() )
    {
        return false;
    }
    shadows = std::move( parsed );
    return true;
}

// `transform: none | translate()/scale()/rotate()/matrix()` functions.
std::optional< double >
parseAngle( std::string_view text )
{
    text = trimmed( text );
    constexpr double kPi = 3.14159265358979323846;
    double factor = kPi / 180.0;
    if ( text.ends_with( "deg" ) )
    {
        text.remove_suffix( 3 );
    }
    else if ( text.ends_with( "rad" ) )
    {
        factor = 1.0;
        text.remove_suffix( 3 );
    }
    else if ( text.ends_with( "grad" ) )
    {
        factor = kPi / 200.0;
        text.remove_suffix( 4 );
    }
    else if ( text.ends_with( "turn" ) )
    {
        factor = kPi * 2.0;
        text.remove_suffix( 4 );
    }
    const auto number = parseNumber( text );
    if ( !number )
    {
        return std::nullopt;
    }
    return *number * factor;
}

std::vector< std::string_view >
transformArguments( std::string_view inner )
{
    if ( inner.find( ',' ) != std::string_view::npos )
    {
        std::vector< std::string_view > parts = splitCommas( inner );
        for ( std::string_view& part : parts )
        {
            part = trimmed( part );
        }
        return parts;
    }
    return splitWhitespace( inner );
}

bool
parseTransformFunction( std::string_view token, TransformFunction& out )
{
    token = trimmed( token );
    const std::size_t open = token.find( '(' );
    if ( open == std::string_view::npos || !token.ends_with( ')' ) )
    {
        return false;
    }
    const std::string name = lowered( trimmed( token.substr( 0, open ) ) );
    const std::vector< std::string_view > args
        = transformArguments( trimmed( token.substr( open + 1, token.size() - open - 2 ) ) );

    if ( name == "translate" || name == "translatex" || name == "translatey" )
    {
        if ( args.empty() || args.size() > 2 )
        {
            return false;
        }
        const auto x = Length::parse( args[ 0 ] );
        if ( !x )
        {
            return false;
        }
        out.kind = TransformFunction::Kind::Translate;
        out.x = *x;
        out.y = { 0, Length::Unit::Pixels };
        if ( args.size() == 2 )
        {
            const auto y = Length::parse( args[ 1 ] );
            if ( !y )
            {
                return false;
            }
            out.y = *y;
        }
        if ( name == "translatey" )
        {
            out.y = out.x;
            out.x = { 0, Length::Unit::Pixels };
        }
        return true;
    }
    if ( name == "scale" || name == "scalex" || name == "scaley" )
    {
        if ( args.empty() || args.size() > 2 )
        {
            return false;
        }
        const auto x = parseNumber( args[ 0 ] );
        if ( !x )
        {
            return false;
        }
        out.kind = TransformFunction::Kind::Scale;
        out.x = { *x, Length::Unit::None };
        out.y = { *x, Length::Unit::None };
        if ( args.size() == 2 )
        {
            const auto y = parseNumber( args[ 1 ] );
            if ( !y )
            {
                return false;
            }
            out.y = { *y, Length::Unit::None };
        }
        if ( name == "scaley" )
        {
            out.y = out.x;
            out.x = { 1.0, Length::Unit::None };
        }
        return true;
    }
    if ( name == "rotate" )
    {
        if ( args.size() != 1 )
        {
            return false;
        }
        const auto angle = parseAngle( args[ 0 ] );
        if ( !angle )
        {
            return false;
        }
        out.kind = TransformFunction::Kind::Rotate;
        out.angle = *angle;
        return true;
    }
    if ( name == "matrix" )
    {
        if ( args.size() != 6 )
        {
            return false;
        }
        out.kind = TransformFunction::Kind::Matrix;
        for ( std::size_t i = 0; i < 6; ++i )
        {
            const auto number = parseNumber( args[ i ] );
            if ( !number )
            {
                return false;
            }
            out.matrix[ i ] = *number;
        }
        return true;
    }
    return false;
}

bool
applyTransform( std::vector< TransformFunction >& transforms, std::string_view value )
{
    const std::string_view text = trimmed( value );
    if ( lowered( text ) == "none" )
    {
        transforms.clear();
        return true;
    }

    std::vector< TransformFunction > parsed;
    for ( const std::string_view token : splitWhitespace( text ) )
    {
        TransformFunction function;
        if ( !parseTransformFunction( token, function ) )
        {
            return false;
        }
        parsed.push_back( function );
    }
    if ( parsed.empty() )
    {
        return false;
    }
    transforms = std::move( parsed );
    return true;
}

std::optional< Length >
parseOriginComponent( std::string_view token, bool& horizontal, bool& vertical )
{
    const std::string text = lowered( token );
    if ( text == "left" )
    {
        horizontal = true;
        return Length { 0, Length::Unit::Percent };
    }
    if ( text == "right" )
    {
        horizontal = true;
        return Length { 100, Length::Unit::Percent };
    }
    if ( text == "top" )
    {
        vertical = true;
        return Length { 0, Length::Unit::Percent };
    }
    if ( text == "bottom" )
    {
        vertical = true;
        return Length { 100, Length::Unit::Percent };
    }
    if ( text == "center" )
    {
        return Length { 50, Length::Unit::Percent };
    }
    return Length::parse( token );
}

bool
applyTransformOrigin( ComputedStyle& style, std::string_view value )
{
    const std::vector< std::string_view > tokens = splitWhitespace( value );
    if ( tokens.empty() || tokens.size() > 2 )
    {
        return false;
    }

    bool horizontal = false;
    bool vertical = false;
    const auto first = parseOriginComponent( tokens[ 0 ], horizontal, vertical );
    if ( !first )
    {
        return false;
    }

    style.transform_origin_x = Length { 50, Length::Unit::Percent };
    style.transform_origin_y = Length { 50, Length::Unit::Percent };
    if ( tokens.size() == 1 )
    {
        if ( vertical && !horizontal )
        {
            style.transform_origin_y = *first;
        }
        else
        {
            style.transform_origin_x = *first;
        }
        return true;
    }

    bool secondHorizontal = false;
    bool secondVertical = false;
    const auto second = parseOriginComponent( tokens[ 1 ], secondHorizontal, secondVertical );
    if ( !second )
    {
        return false;
    }
    // Keywords may appear in either order, as in `top left`.
    if ( vertical && !horizontal )
    {
        style.transform_origin_y = *first;
        style.transform_origin_x = *second;
        return true;
    }
    style.transform_origin_x = *first;
    style.transform_origin_y = *second;
    return true;
}

// Applies one typed declaration. Returns false when the property is not a
// typed property (transitions, animations and custom properties).
bool
applyTypedProperty( ComputedStyle& style, const std::string& property, std::string_view value )
{
    if ( property == "color" )
    {
        if ( auto color = Color::parse( value ) )
        {
            style.color = *color;
        }
    }
    else if ( property == "background-color" )
    {
        if ( auto color = Color::parse( value ) )
        {
            style.background_color = *color;
        }
    }
    else if ( property == "border-color" )
    {
        if ( auto color = Color::parse( value ) )
        {
            style.border_color = *color;
        }
    }
    else if ( property == "border-radius" )
    {
        if ( auto length = Length::parse( value ) )
        {
            style.border_radius = *length;
        }
    }
    else if ( property == "border-width" )
    {
        if ( auto length = Length::parse( value ) )
        {
            style.border_width = std::max( 0.0, length->resolve() );
        }
        else if ( auto number = parseNumber( value ) )
        {
            style.border_width = std::max( 0.0, *number );
        }
    }
    else if ( property == "font-size" )
    {
        if ( auto length = Length::parse( value ) )
        {
            style.font_size = *length;
        }
    }
    else if ( property == "font-family" )
    {
        style.font_family = unquote( value );
    }
    else if ( property == "font-weight" )
    {
        if ( auto weight = parseFontWeight( value ) )
        {
            style.font_weight = *weight;
        }
    }
    else if ( property == "opacity" )
    {
        if ( auto number = parseNumber( value ) )
        {
            style.opacity = std::clamp( *number, 0.0, 1.0 );
        }
    }
    else if ( property == "padding" )
    {
        applyEdgeShorthand( style.padding, value );
    }
    else if ( property == "margin" )
    {
        applyEdgeShorthand( style.margin, value );
    }
    else if ( property.rfind( "padding-", 0 ) == 0 )
    {
        applyEdgeLonghand( style.padding, property.substr( 8 ), value );
    }
    else if ( property.rfind( "margin-", 0 ) == 0 )
    {
        applyEdgeLonghand( style.margin, property.substr( 7 ), value );
    }
    else if ( property == "width" )
    {
        if ( auto length = Length::parse( value ) )
        {
            style.width = *length;
        }
    }
    else if ( property == "height" )
    {
        if ( auto length = Length::parse( value ) )
        {
            style.height = *length;
        }
    }
    else if ( property == "min-width" )
    {
        if ( auto length = Length::parse( value ) )
        {
            style.min_width = *length;
        }
    }
    else if ( property == "min-height" )
    {
        if ( auto length = Length::parse( value ) )
        {
            style.min_height = *length;
        }
    }
    else if ( property == "max-width" )
    {
        if ( auto length = Length::parse( value ) )
        {
            style.max_width = *length;
        }
    }
    else if ( property == "max-height" )
    {
        if ( auto length = Length::parse( value ) )
        {
            style.max_height = *length;
        }
    }
    else if ( property == "gap" )
    {
        if ( auto length = Length::parse( value ) )
        {
            style.gap = *length;
        }
    }
    else if ( property == "display" )
    {
        if ( auto display = parseDisplay( value ) )
        {
            style.display = *display;
        }
    }
    else if ( property == "flex-direction" )
    {
        if ( auto direction = parseFlexDirection( value ) )
        {
            style.flex_direction = *direction;
        }
    }
    else if ( property == "justify-content" )
    {
        if ( auto justify = parseJustifyContent( value ) )
        {
            style.justify_content = *justify;
        }
    }
    else if ( property == "align-items" )
    {
        if ( auto align = parseAlignItems( value ) )
        {
            style.align_items = *align;
        }
    }
    else if ( property == "flex-wrap" )
    {
        if ( auto wrap = parseFlexWrap( value ) )
        {
            style.flex_wrap = *wrap;
        }
    }
    else if ( property == "box-shadow" )
    {
        applyBoxShadow( style.box_shadows, value );
    }
    else if ( property == "transform" )
    {
        applyTransform( style.transforms, value );
    }
    else if ( property == "transform-origin" )
    {
        applyTransformOrigin( style, value );
    }
    else
    {
        return false;
    }
    return true;
}

bool
isDirection( std::string_view text )
{
    return text == "normal" || text == "reverse" || text == "alternate" || text == "alternate-reverse";
}

bool
isFillMode( std::string_view text )
{
    return text == "none" || text == "forwards" || text == "backwards" || text == "both";
}

// Collects the animation shorthand and longhands in cascade order.
struct AnimationBuilder
{
    bool touched = false;
    std::vector< std::string > names;
    std::vector< std::string > durations;
    std::vector< std::string > delays;
    std::vector< std::string > iterations;
    std::vector< std::string > timings;
    std::vector< std::string > directions;
    std::vector< std::string > fills;

    void setList( std::vector< std::string >& target, std::string_view value )
    {
        touched = true;
        target.clear();
        for ( const std::string_view part : splitCommas( value ) )
        {
            if ( !part.empty() )
            {
                target.emplace_back( part );
            }
        }
    }

    void parseShorthand( std::string_view value )
    {
        touched = true;
        names.clear();
        durations.clear();
        delays.clear();
        iterations.clear();
        timings.clear();
        directions.clear();
        fills.clear();

        if ( trimmed( value ) == "none" )
        {
            return;
        }

        for ( const std::string_view part : splitCommas( value ) )
        {
            std::string name;
            std::string duration;
            std::string delay;
            std::string iteration;
            std::string timing;
            std::string direction;
            std::string fill;
            for ( const std::string_view token : splitWhitespace( part ) )
            {
                const std::string lowered = [ & ]
                {
                    std::string text( token );
                    std::transform( text.begin(), text.end(), text.begin(), []( unsigned char c )
                                    { return static_cast< char >( std::tolower( c ) ); } );
                    return text;
                }( );
                if ( parseTime( token ) )
                {
                    if ( duration.empty() )
                    {
                        duration = std::string( token );
                    }
                    else if ( delay.empty() )
                    {
                        delay = std::string( token );
                    }
                }
                else if ( parseTiming( token ) )
                {
                    timing = std::string( token );
                }
                else if ( lowered == "infinite" || ( parseNumber( token ) && lowered != "none" ) )
                {
                    iteration = std::string( token );
                }
                else if ( isDirection( lowered ) )
                {
                    direction = std::string( token );
                }
                else if ( isFillMode( lowered ) && lowered != "none" )
                {
                    fill = std::string( token );
                }
                else
                {
                    name = std::string( token );
                }
            }
            names.push_back( name );
            durations.push_back( std::move( duration ) );
            delays.push_back( std::move( delay ) );
            iterations.push_back( std::move( iteration ) );
            timings.push_back( std::move( timing ) );
            directions.push_back( std::move( direction ) );
            fills.push_back( std::move( fill ) );
        }
    }

    std::vector< AnimationSpec > build() const
    {
        std::vector< AnimationSpec > specs;
        if ( !touched )
        {
            return specs;
        }

        const std::size_t count = names.size();
        for ( std::size_t i = 0; i < count; ++i )
        {
            AnimationSpec spec;
            spec.name = names[ i ];
            if ( spec.name.empty() || spec.name == "none" )
            {
                continue;
            }
            if ( !durations.empty() && !durations[ i % durations.size() ].empty() )
            {
                spec.duration = parseTime( durations[ i % durations.size() ] ).value_or( 0 );
            }
            if ( !delays.empty() && !delays[ i % delays.size() ].empty() )
            {
                spec.delay = parseTime( delays[ i % delays.size() ] ).value_or( 0 );
            }
            if ( !iterations.empty() && !iterations[ i % iterations.size() ].empty() )
            {
                const std::string& iteration = iterations[ i % iterations.size() ];
                if ( iteration == "infinite" )
                {
                    spec.iterations = std::numeric_limits< double >::infinity();
                }
                else
                {
                    spec.iterations = parseNumber( iteration ).value_or( 1 );
                }
            }
            if ( !timings.empty() && !timings[ i % timings.size() ].empty() )
            {
                const auto timing = parseTiming( timings[ i % timings.size() ] );
                if ( timing )
                {
                    spec.timing = timing->bezier;
                    spec.timing_steps = timing->steps;
                    spec.timing_step_start = timing->step_start;
                }
            }
            const std::string direction
                = directions.empty() || directions[ i % directions.size() ].empty() ? "normal"
                                                                                   : directions[ i % directions.size() ];
            spec.reverse = direction == "reverse" || direction == "alternate-reverse";
            spec.alternate = direction == "alternate" || direction == "alternate-reverse";
            const std::string fill
                = fills.empty() || fills[ i % fills.size() ].empty() ? "none" : fills[ i % fills.size() ];
            spec.fill_backwards = fill == "backwards" || fill == "both";
            spec.fill_forwards = fill == "forwards" || fill == "both";
            specs.push_back( std::move( spec ) );
        }
        return specs;
    }
};

}  // namespace

StyleResolver::StyleResolver( const StyleSheet& sheet,
                              const StyleNode& root,
                              bool reduced_motion,
                              std::map< std::string, std::string > overrides )
    : m_sheet( &sheet )
    , m_dark( root.hasClass( "dark" ) || root.hasState( "dark" ) )
    , m_reduced_motion( reduced_motion )
    , m_overrides( std::move( overrides ) )
{
    std::map< std::string, std::string > declared;
    for ( const auto& [ specificity, rule ] : orderedRules( sheet, root, m_dark, m_reduced_motion ) )
    {
        (void)specificity;
        for ( const Declaration& declaration : rule->declarations )
        {
            if ( isCustomProperty( declaration.property ) )
            {
                declared[ declaration.property ] = declaration.value;
            }
        }
    }
    for ( const auto& [ name, value ] : m_overrides )
    {
        declared[ name ] = value;
    }
    for ( const auto& [ name, value ] : declared )
    {
        std::set< std::string > active { name };
        m_variables[ name ] = resolveValue( value, declared, active, 0 ).value_or( value );
    }
}

std::optional< std::string >
StyleResolver::variable( std::string_view name ) const
{
    const auto found = m_variables.find( std::string( name ) );
    if ( found == m_variables.end() )
    {
        return std::nullopt;
    }
    return found->second;
}

ComputedStyle
StyleResolver::compute( const StyleNode& node ) const
{
    // Custom properties inherit. Walk from the root-most ancestor down,
    // collecting declarations first and resolving them afterwards so that
    // forward references inside one node work.
    std::vector< const StyleNode* > chain;
    for ( const StyleNode* current = &node; current; current = current->parent )
    {
        chain.push_back( current );
    }
    std::reverse( chain.begin(), chain.end() );

    std::map< std::string, std::string > declared = m_variables;
    for ( const StyleNode* current : chain )
    {
        for ( const auto& [ specificity, rule ] : orderedRules( *m_sheet, *current, m_dark, m_reduced_motion ) )
        {
            (void)specificity;
            for ( const Declaration& declaration : rule->declarations )
            {
                if ( isCustomProperty( declaration.property ) )
                {
                    declared[ declaration.property ] = declaration.value;
                }
            }
        }
    }
    // The host's variables stay authoritative even when a node redeclares them.
    for ( const auto& [ name, value ] : m_overrides )
    {
        declared[ name ] = value;
    }

    std::map< std::string, std::string > variables;
    for ( const auto& [ name, value ] : declared )
    {
        std::set< std::string > active { name };
        variables[ name ] = resolveValue( value, declared, active, 0 ).value_or( value );
    }

    ComputedStyle style;
    style.custom_properties = variables;
    TransitionBuilder transitions;
    AnimationBuilder animations;

    for ( const auto& [ specificity, rule ] : orderedRules( *m_sheet, node, m_dark, m_reduced_motion ) )
    {
        (void)specificity;
        for ( const Declaration& declaration : rule->declarations )
        {
            if ( isCustomProperty( declaration.property ) )
            {
                continue;
            }

            std::set< std::string > active;
            const auto value = resolveValue( declaration.value, variables, active, 0 );
            if ( !value )
            {
                continue;
            }

            const std::string& property = declaration.property;
            if ( applyTypedProperty( style, property, *value ) )
            {
                continue;
            }
            if ( property == "transition" )
            {
                transitions.parseShorthand( *value );
            }
            else if ( property == "transition-property" )
            {
                transitions.setList( transitions.properties, *value );
            }
            else if ( property == "transition-duration" )
            {
                transitions.setList( transitions.durations, *value );
            }
            else if ( property == "transition-delay" )
            {
                transitions.setList( transitions.delays, *value );
            }
            else if ( property == "transition-timing-function" )
            {
                transitions.setList( transitions.timings, *value );
            }
            else if ( property == "animation" )
            {
                animations.parseShorthand( *value );
            }
            else if ( property == "animation-name" )
            {
                animations.setList( animations.names, *value );
            }
            else if ( property == "animation-duration" )
            {
                animations.setList( animations.durations, *value );
            }
            else if ( property == "animation-delay" )
            {
                animations.setList( animations.delays, *value );
            }
            else if ( property == "animation-iteration-count" )
            {
                animations.setList( animations.iterations, *value );
            }
            else if ( property == "animation-timing-function" )
            {
                animations.setList( animations.timings, *value );
            }
            else if ( property == "animation-direction" )
            {
                animations.setList( animations.directions, *value );
            }
            else if ( property == "animation-fill-mode" )
            {
                animations.setList( animations.fills, *value );
            }
        }
    }

    style.transitions = transitions.build();
    style.animations = animations.build();
    return style;
}

std::vector< ResolvedKeyframeStep >
StyleResolver::resolveKeyframes( std::string_view name,
                                 const std::map< std::string, std::string >& variables ) const
{
    std::vector< ResolvedKeyframeStep > result;
    if ( !m_sheet )
    {
        return result;
    }
    const Keyframes* frames = m_sheet->keyframes( name );
    if ( !frames )
    {
        return result;
    }

    for ( const KeyframeStep& step : frames->steps )
    {
        ResolvedKeyframeStep resolved;
        resolved.offset = step.offset;
        for ( const Declaration& declaration : step.declarations )
        {
            std::set< std::string > active;
            const auto value = resolveValue( declaration.value, variables, active, 0 );
            if ( !value )
            {
                continue;
            }
            applyTypedProperty( resolved.style, declaration.property, *value );
        }
        result.push_back( std::move( resolved ) );
    }
    return result;
}

}  // namespace Lingmo::render
