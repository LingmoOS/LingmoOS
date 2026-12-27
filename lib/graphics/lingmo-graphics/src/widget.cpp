// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/widget.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <utility>

#include "lingmo/graphics/canvas.h"
#include "lingmo/graphics/style_context.h"

namespace Lingmo::render
{

namespace
{

constexpr Color kTransparent { 0, 0, 0, 0 };

using AffineMatrix = std::array< double, 6 >;

// Composition of two CSS matrices: applies `right` first, then `left`.
AffineMatrix
multiplyMatrix( const AffineMatrix& left, const AffineMatrix& right )
{
    return { left[ 0 ] * right[ 0 ] + left[ 2 ] * right[ 1 ],
             left[ 1 ] * right[ 0 ] + left[ 3 ] * right[ 1 ],
             left[ 0 ] * right[ 2 ] + left[ 2 ] * right[ 3 ],
             left[ 1 ] * right[ 2 ] + left[ 3 ] * right[ 3 ],
             left[ 0 ] * right[ 4 ] + left[ 2 ] * right[ 5 ] + left[ 4 ],
             left[ 1 ] * right[ 4 ] + left[ 3 ] * right[ 5 ] + left[ 5 ] };
}

// The composed `transform` around `transform-origin` (default: bounds centre).
AffineMatrix
transformMatrix( const ComputedStyle& style, const Rect& bounds )
{
    const double originX = bounds.x
        + ( style.transform_origin_x ? style.transform_origin_x->resolve( bounds.width ) : bounds.width / 2.0 );
    const double originY = bounds.y
        + ( style.transform_origin_y ? style.transform_origin_y->resolve( bounds.height ) : bounds.height / 2.0 );

    AffineMatrix combined { 1, 0, 0, 1, 0, 0 };
    for ( const TransformFunction& function : style.transforms )
    {
        AffineMatrix step { 1, 0, 0, 1, 0, 0 };
        switch ( function.kind )
        {
        case TransformFunction::Kind::Translate:
            step[ 4 ] = function.x.resolve( bounds.width );
            step[ 5 ] = function.y.resolve( bounds.height );
            break;
        case TransformFunction::Kind::Scale:
            step[ 0 ] = function.x.value;
            step[ 3 ] = function.y.value;
            break;
        case TransformFunction::Kind::Rotate:
            step[ 0 ] = std::cos( function.angle );
            step[ 1 ] = std::sin( function.angle );
            step[ 2 ] = -std::sin( function.angle );
            step[ 3 ] = std::cos( function.angle );
            break;
        case TransformFunction::Kind::Matrix:
            step = function.matrix;
            break;
        }
        combined = multiplyMatrix( combined, step );
    }

    const AffineMatrix toOrigin { 1, 0, 0, 1, originX, originY };
    const AffineMatrix fromOrigin { 1, 0, 0, 1, -originX, -originY };
    return multiplyMatrix( multiplyMatrix( toOrigin, combined ), fromOrigin );
}

bool
isIdentity( const AffineMatrix& matrix )
{
    return std::abs( matrix[ 0 ] - 1.0 ) < 1e-9 && std::abs( matrix[ 1 ] ) < 1e-9 && std::abs( matrix[ 2 ] ) < 1e-9
        && std::abs( matrix[ 3 ] - 1.0 ) < 1e-9 && std::abs( matrix[ 4 ] ) < 1e-6 && std::abs( matrix[ 5 ] ) < 1e-6;
}

Color
mixColor( Color from, Color to, double t )
{
    const auto mix = [ t ]( std::uint8_t a, std::uint8_t b )
    {
        return std::uint8_t( std::lround( double( a ) + ( double( b ) - double( a ) ) * t ) );
    };
    return { mix( from.red, to.red ), mix( from.green, to.green ), mix( from.blue, to.blue ), mix( from.alpha, to.alpha ) };
}

Length
mixLength( Length from, Length to, double t )
{
    if ( from.unit != to.unit )
    {
        return t < 1.0 ? from : to;
    }
    return { from.value + ( to.value - from.value ) * t, to.unit };
}

bool
sameTransforms( const std::vector< TransformFunction >& a, const std::vector< TransformFunction >& b )
{
    if ( a.size() != b.size() )
    {
        return false;
    }
    for ( std::size_t i = 0; i < a.size(); ++i )
    {
        if ( a[ i ].kind != b[ i ].kind )
        {
            return false;
        }
        switch ( a[ i ].kind )
        {
        case TransformFunction::Kind::Translate:
            if ( a[ i ].x != b[ i ].x || a[ i ].y != b[ i ].y )
            {
                return false;
            }
            break;
        case TransformFunction::Kind::Scale:
            if ( a[ i ].x.value != b[ i ].x.value || a[ i ].y.value != b[ i ].y.value )
            {
                return false;
            }
            break;
        case TransformFunction::Kind::Rotate:
            if ( a[ i ].angle != b[ i ].angle )
            {
                return false;
            }
            break;
        case TransformFunction::Kind::Matrix:
            if ( a[ i ].matrix != b[ i ].matrix )
            {
                return false;
            }
            break;
        }
    }
    return true;
}

// The identity value of each function, used when a transition starts or ends
// at `none` (CSS interpolates towards the identity transform).
std::vector< TransformFunction >
identityTransforms( const std::vector< TransformFunction >& source )
{
    std::vector< TransformFunction > result;
    result.reserve( source.size() );
    for ( const TransformFunction& function : source )
    {
        TransformFunction identity;
        identity.kind = function.kind;
        switch ( function.kind )
        {
        case TransformFunction::Kind::Translate:
            identity.x = { 0, function.x.unit };
            identity.y = { 0, function.y.unit };
            break;
        case TransformFunction::Kind::Scale:
            identity.x = { 1, Length::Unit::None };
            identity.y = { 1, Length::Unit::None };
            break;
        case TransformFunction::Kind::Rotate:
            identity.angle = 0;
            break;
        case TransformFunction::Kind::Matrix:
            identity.matrix = { 1, 0, 0, 1, 0, 0 };
            break;
        }
        result.push_back( identity );
    }
    return result;
}

std::vector< TransformFunction >
mixTransforms( const std::vector< TransformFunction >& from,
               const std::vector< TransformFunction >& to,
               double t )
{
    if ( from.empty() && to.empty() )
    {
        return { };
    }

    const std::vector< TransformFunction > fromIdentity = from.empty() ? identityTransforms( to ) : from;
    const std::vector< TransformFunction > toIdentity = to.empty() ? identityTransforms( from ) : to;
    if ( fromIdentity.size() != toIdentity.size() )
    {
        return t < 1.0 ? from : to;
    }

    std::vector< TransformFunction > result;
    result.reserve( fromIdentity.size() );
    for ( std::size_t i = 0; i < fromIdentity.size(); ++i )
    {
        const TransformFunction& start = fromIdentity[ i ];
        const TransformFunction& end = toIdentity[ i ];
        if ( start.kind != end.kind )
        {
            return t < 1.0 ? from : to;
        }

        TransformFunction step;
        step.kind = start.kind;
        switch ( start.kind )
        {
        case TransformFunction::Kind::Translate:
            step.x = mixLength( start.x, end.x, t );
            step.y = mixLength( start.y, end.y, t );
            break;
        case TransformFunction::Kind::Scale:
            step.x = { start.x.value + ( end.x.value - start.x.value ) * t, Length::Unit::None };
            step.y = { start.y.value + ( end.y.value - start.y.value ) * t, Length::Unit::None };
            break;
        case TransformFunction::Kind::Rotate:
            step.angle = start.angle + ( end.angle - start.angle ) * t;
            break;
        case TransformFunction::Kind::Matrix:
            for ( std::size_t j = 0; j < step.matrix.size(); ++j )
            {
                step.matrix[ j ] = start.matrix[ j ] + ( end.matrix[ j ] - start.matrix[ j ] ) * t;
            }
            break;
        }
        result.push_back( step );
    }
    return result;
}

double
bezierCoordinate( double p1, double p2, double t )
{
    const double u = 1.0 - t;
    return 3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t;
}

// Solves the timing function's x for t, then returns its y.
double
cubicBezier( const std::array< double, 4 >& points, double x )
{
    if ( x <= 0 )
    {
        return 0;
    }
    if ( x >= 1 )
    {
        return 1;
    }

    double low = 0;
    double high = 1;
    double t = x;
    for ( int i = 0; i < 24; ++i )
    {
        const double current = bezierCoordinate( points[ 0 ], points[ 2 ], t );
        if ( std::abs( current - x ) < 1e-5 )
        {
            break;
        }
        if ( current < x )
        {
            low = t;
        }
        else
        {
            high = t;
        }
        t = ( low + high ) / 2.0;
    }
    return bezierCoordinate( points[ 1 ], points[ 3 ], t );
}

double
easeValue( const std::array< double, 4 >& points, int steps, bool stepStart, double t )
{
    if ( steps > 0 )
    {
        if ( t <= 0 )
        {
            return stepStart ? 1.0 / steps : 0.0;
        }
        if ( t >= 1 )
        {
            return 1.0;
        }
        const double value
            = stepStart ? std::floor( t * steps + 1.0 ) / steps : std::floor( t * steps ) / steps;
        return std::clamp( value, 0.0, 1.0 );
    }
    return cubicBezier( points, t );
}

bool
sameColor( const std::optional< Color >& a, const std::optional< Color >& b )
{
    return a.value_or( kTransparent ) == b.value_or( kTransparent );
}

bool
sameLength( const std::optional< Length >& a, const std::optional< Length >& b )
{
    if ( a.has_value() != b.has_value() )
    {
        return false;
    }
    return !a || *a == *b;
}

bool
sameNumber( const std::optional< double >& a, const std::optional< double >& b )
{
    return a.value_or( 0 ) == b.value_or( 0 );
}

bool
propertyChanged( const std::string& property, const ComputedStyle& from, const ComputedStyle& to )
{
    if ( property == "color" )
    {
        return !sameColor( from.color, to.color );
    }
    if ( property == "background-color" )
    {
        return !sameColor( from.background_color, to.background_color );
    }
    if ( property == "border-color" )
    {
        return !sameColor( from.border_color, to.border_color );
    }
    if ( property == "border-radius" )
    {
        return !sameLength( from.border_radius, to.border_radius );
    }
    if ( property == "border-width" )
    {
        return !sameNumber( from.border_width, to.border_width );
    }
    if ( property == "font-size" )
    {
        return !sameLength( from.font_size, to.font_size );
    }
    if ( property == "font-weight" )
    {
        return from.font_weight != to.font_weight;
    }
    if ( property == "opacity" )
    {
        return from.opacity.value_or( 1.0 ) != to.opacity.value_or( 1.0 );
    }
    if ( property == "transform" )
    {
        return !sameTransforms( from.transforms, to.transforms );
    }
    return false;
}

bool
hasTargetValue( const std::string& property, const ComputedStyle& to )
{
    if ( property == "color" )
    {
        return to.color.has_value();
    }
    if ( property == "background-color" )
    {
        return to.background_color.has_value();
    }
    if ( property == "border-color" )
    {
        return to.border_color.has_value();
    }
    if ( property == "border-radius" )
    {
        return to.border_radius.has_value();
    }
    if ( property == "border-width" )
    {
        return to.border_width.has_value();
    }
    if ( property == "font-size" )
    {
        return to.font_size.has_value();
    }
    if ( property == "font-weight" )
    {
        return to.font_weight.has_value();
    }
    if ( property == "opacity" )
    {
        return to.opacity.has_value();
    }
    if ( property == "transform" )
    {
        // A transition back to `none` animates towards the identity matrix, so
        // a missing target transform still runs.
        return true;
    }
    return false;
}

void
applyProperty( ComputedStyle& out,
               const std::string& property,
               const ComputedStyle& from,
               const ComputedStyle& to,
               double t )
{
    if ( property == "color" )
    {
        out.color = mixColor( from.color.value_or( kTransparent ), to.color.value_or( kTransparent ), t );
    }
    else if ( property == "background-color" )
    {
        out.background_color
            = mixColor( from.background_color.value_or( kTransparent ), to.background_color.value_or( kTransparent ), t );
    }
    else if ( property == "border-color" )
    {
        out.border_color
            = mixColor( from.border_color.value_or( kTransparent ), to.border_color.value_or( kTransparent ), t );
    }
    else if ( property == "border-radius" )
    {
        const Length target = to.border_radius.value_or( Length { } );
        const Length source = from.border_radius.value_or( Length { 0, target.unit } );
        out.border_radius = mixLength( source, target, t );
    }
    else if ( property == "border-width" )
    {
        const double source = from.border_width.value_or( 0 );
        out.border_width = source + ( to.border_width.value_or( source ) - source ) * t;
    }
    else if ( property == "font-size" )
    {
        const Length target = to.font_size.value_or( Length { } );
        const Length source = from.font_size.value_or( Length { 0, target.unit } );
        out.font_size = mixLength( source, target, t );
    }
    else if ( property == "font-weight" )
    {
        const int source = from.font_weight.value_or( to.font_weight.value_or( 400 ) );
        const int target = to.font_weight.value_or( source );
        out.font_weight = int( std::lround( source + ( target - source ) * t ) );
    }
    else if ( property == "opacity" )
    {
        const double source = from.opacity.value_or( 1.0 );
        const double target = to.opacity.value_or( source );
        out.opacity = source + ( target - source ) * t;
    }
    else if ( property == "transform" )
    {
        out.transforms = mixTransforms( from.transforms, to.transforms, t );
    }
}

constexpr const char* kAnimatableProperties[] = {
    "color",       "background-color", "border-color", "border-radius", "border-width",
    "font-size",   "font-weight",      "opacity",      "transform",
};

}  // namespace

void
Widget::setStyleType( std::string type )
{
    m_styleType = std::move( type );
    invalidateSubtree();
}

void
Widget::setStyleId( std::string id )
{
    m_styleId = std::move( id );
    invalidateSubtree();
}

void
Widget::addStyleClass( std::string name )
{
    m_styleClasses.push_back( std::move( name ) );
    invalidateSubtree();
}

void
Widget::setStyleClasses( std::vector< std::string > classes )
{
    m_styleClasses = std::move( classes );
    invalidateSubtree();
}

void
Widget::setAttribute( std::string name, std::string value )
{
    m_attributes[ std::move( name ) ] = std::move( value );
    invalidateSubtree();
}

void
Widget::removeAttribute( std::string_view name )
{
    m_attributes.erase( std::string( name ) );
    invalidateSubtree();
}

bool
Widget::hasAttribute( std::string_view name ) const
{
    return m_attributes.contains( std::string( name ) );
}

void
Widget::setState( std::string_view state, bool enabled )
{
    const std::string name( state );
    const auto found = std::find( m_states.begin(), m_states.end(), name );
    if ( enabled == ( found != m_states.end() ) )
    {
        return;
    }
    if ( enabled )
    {
        m_states.push_back( name );
    }
    else
    {
        m_states.erase( found );
    }
    // Disabled is reflected as an attribute, as in the DOM, so ported themes
    // that use [disabled] keep working.
    if ( name == "disabled" )
    {
        if ( enabled )
        {
            m_attributes[ "disabled" ] = std::string();
        }
        else
        {
            m_attributes.erase( "disabled" );
        }
    }
    invalidateSubtree();

    // Animate the state's weight with the widget's own transition. Controls
    // read it for movement CSS cannot express.
    StateRun& run = m_stateRuns[ name ];
    run.from = run.value;
    run.to = enabled ? 1.0 : 0.0;
    run.elapsed = 0;
    run.running = false;
    if ( const TransitionSpec* transition = stateTransition() )
    {
        run.duration = transition->duration;
        run.timing = transition->timing;
        run.steps = transition->timing_steps;
        run.step_start = transition->timing_step_start;
        run.running = run.duration > 0 && run.from != run.to;
    }
    if ( !run.running )
    {
        run.value = run.to;
    }
}

const TransitionSpec*
Widget::stateTransition() const
{
    const ComputedStyle& computed = style();
    const TransitionSpec* result = nullptr;
    for ( const TransitionSpec& transition : computed.transitions )
    {
        if ( transition.duration <= 0 )
        {
            continue;
        }
        if ( !result || transition.duration > result->duration )
        {
            result = &transition;
        }
    }
    return result;
}

double
Widget::stateWeight( std::string_view state ) const
{
    const auto found = m_stateRuns.find( std::string( state ) );
    if ( found != m_stateRuns.end() )
    {
        return found->second.value;
    }
    return hasState( state ) ? 1.0 : 0.0;
}

bool
Widget::hasState( std::string_view state ) const
{
    return std::find( m_states.begin(), m_states.end(), state ) != m_states.end();
}

void
Widget::setBounds( const Rect& bounds )
{
    m_bounds = bounds;
}

void
Widget::addChild( std::unique_ptr< Widget > child )
{
    if ( !child )
    {
        return;
    }
    child->m_parent = this;
    child->setContext( m_context );
    m_children.push_back( std::move( child ) );
}

void
Widget::setContext( const StyleContext* context )
{
    m_context = context;
    invalidateStyle();
    for ( const std::unique_ptr< Widget >& child : m_children )
    {
        child->setContext( context );
    }
}

const ComputedStyle&
Widget::style() const
{
    if ( !m_context )
    {
        m_style = { };
        m_targetStyle = { };
        m_fromStyle = { };
        m_runs.clear();
        m_animationRuns.clear();
        m_hasComputedStyle = false;
        m_styleValid = true;
        m_styleGeneration = 0;
        return m_style;
    }

    if ( m_styleValid && m_styleGeneration == m_context->generation() )
    {
        return m_style;
    }

    // Custom properties inherit and sibling combinators need left neighbours,
    // so build the node and its ancestors/preceding siblings while the resolver
    // reads them. A deque keeps the references stable.
    std::deque< StyleNode > arena;
    std::map< const Widget*, StyleNode* > built;
    std::function< StyleNode&( const Widget* ) > build = [ & ]( const Widget* widget ) -> StyleNode&
    {
        const auto found = built.find( widget );
        if ( found != built.end() )
        {
            return *found->second;
        }

        arena.emplace_back();
        StyleNode* node = &arena.back();
        built[ widget ] = node;
        node->type = widget->m_styleType;
        node->id = widget->m_styleId;
        node->classes = widget->m_styleClasses;
        node->attributes = widget->m_attributes;
        for ( const std::string& state : widget->m_states )
        {
            node->states.insert( state );
        }

        if ( widget->m_parent )
        {
            node->parent = &build( widget->m_parent );
            const Widget* previous = nullptr;
            for ( const std::unique_ptr< Widget >& sibling : widget->m_parent->m_children )
            {
                if ( sibling.get() == widget )
                {
                    break;
                }
                previous = sibling.get();
            }
            if ( previous )
            {
                node->previous_sibling = &build( previous );
            }
        }
        return *node;
    };
    StyleNode& self = build( this );

    const ComputedStyle previous = m_hasComputedStyle ? m_style : ComputedStyle { };
    m_targetStyle = m_context->resolver().compute( self );
    m_runs.clear();
    if ( m_hasComputedStyle )
    {
        startPropertyRuns( previous, m_targetStyle );
    }
    syncAnimations( m_targetStyle );

    if ( m_runs.empty() )
    {
        m_style = m_targetStyle;
    }
    else
    {
        // Start at the old values; advance() walks towards the target.
        m_fromStyle = previous;
        m_style = previous;
        m_style.custom_properties = m_targetStyle.custom_properties;
        m_style.transitions = m_targetStyle.transitions;
        m_style.animations = m_targetStyle.animations;
    }
    applyAnimations( m_style );

    m_hasComputedStyle = true;
    m_styleGeneration = m_context->generation();
    m_styleValid = true;
    return m_style;
}

void
Widget::syncAnimations( const ComputedStyle& target ) const
{
    m_animationRuns.clear();
    if ( !m_context )
    {
        return;
    }

    for ( const AnimationSpec& spec : target.animations )
    {
        if ( spec.name.empty() || spec.name == "none" || spec.duration <= 0 )
        {
            continue;
        }
        std::vector< ResolvedKeyframeStep > steps
            = m_context->resolver().resolveKeyframes( spec.name, target.custom_properties );
        if ( steps.empty() )
        {
            continue;
        }

        AnimationRun run;
        run.spec = spec;
        for ( ResolvedKeyframeStep& step : steps )
        {
            run.steps.emplace_back( step.offset, std::move( step.style ) );
        }
        m_animationRuns.push_back( std::move( run ) );
    }
}

void
Widget::applyAnimations( ComputedStyle& style ) const
{
    for ( const AnimationRun& run : m_animationRuns )
    {
        const AnimationSpec& spec = run.spec;
        double local = run.elapsed - spec.delay;
        if ( local < 0 )
        {
            if ( !spec.fill_backwards )
            {
                continue;
            }
            local = 0;
        }

        const double duration = std::max( spec.duration, 1e-9 );
        double position = local / duration;
        if ( std::isfinite( spec.iterations ) && position >= spec.iterations )
        {
            if ( !spec.fill_forwards )
            {
                continue;
            }
            position = spec.iterations;
        }

        double iteration = std::floor( position );
        double fraction = position - iteration;
        if ( std::isfinite( spec.iterations ) && iteration >= spec.iterations )
        {
            iteration = std::max( 0.0, spec.iterations - 1.0 );
            fraction = 1.0;
        }

        const bool odd = std::fmod( iteration, 2.0 ) >= 1.0;
        if ( spec.reverse != ( spec.alternate && odd ) )
        {
            fraction = 1.0 - fraction;
        }
        const double eased = easeValue( spec.timing, spec.timing_steps, spec.timing_step_start, fraction );

        for ( const char* property : kAnimatableProperties )
        {
            const std::pair< double, ComputedStyle >* before = nullptr;
            const std::pair< double, ComputedStyle >* after = nullptr;
            for ( const auto& step : run.steps )
            {
                if ( !hasTargetValue( property, step.second ) )
                {
                    continue;
                }
                if ( step.first <= eased + 1e-9 )
                {
                    before = &step;
                }
                else
                {
                    after = &step;
                    break;
                }
            }
            if ( !before && !after )
            {
                continue;
            }
            if ( !before )
            {
                applyProperty( style, property, after->second, after->second, 0 );
                continue;
            }
            if ( !after )
            {
                applyProperty( style, property, before->second, before->second, 0 );
                continue;
            }
            const double span = std::max( after->first - before->first, 1e-9 );
            const double t = std::clamp( ( eased - before->first ) / span, 0.0, 1.0 );
            applyProperty( style, property, before->second, after->second, t );
        }
    }
}

void
Widget::startPropertyRuns( const ComputedStyle& from, const ComputedStyle& to ) const
{
    for ( const TransitionSpec& transition : to.transitions )
    {
        if ( transition.duration <= 0 || transition.property == "none" )
        {
            continue;
        }
        for ( const char* property : kAnimatableProperties )
        {
            if ( transition.property != "all" && transition.property != property )
            {
                continue;
            }
            const bool alreadyRunning = std::any_of( m_runs.begin(),
                                                     m_runs.end(),
                                                     [ property ]( const PropertyRun& run )
                                                     { return run.property == property; } );
            if ( alreadyRunning || !hasTargetValue( property, to ) || !propertyChanged( property, from, to ) )
            {
                continue;
            }
            PropertyRun run;
            run.property = property;
            run.duration = transition.duration;
            run.delay = transition.delay;
            run.timing = transition.timing;
            run.steps = transition.timing_steps;
            run.step_start = transition.timing_step_start;
            m_runs.push_back( std::move( run ) );
        }
    }
}

void
Widget::advance( double seconds )
{
    // Make sure a pending state change has set up its runs.
    (void)style();

    if ( !m_runs.empty() )
    {
        for ( PropertyRun& run : m_runs )
        {
            run.elapsed += seconds;
        }

        m_style = m_targetStyle;
        for ( const PropertyRun& run : m_runs )
        {
            const double local = run.elapsed - run.delay;
            const double fraction
                = local <= 0 ? 0.0 : ( run.duration <= 0 ? 1.0 : std::clamp( local / run.duration, 0.0, 1.0 ) );
            applyProperty(
                m_style, run.property, m_fromStyle, m_targetStyle, easeValue( run.timing, run.steps, run.step_start, fraction ) );
        }

        m_runs.erase( std::remove_if( m_runs.begin(),
                                      m_runs.end(),
                                      []( const PropertyRun& run )
                                      { return run.elapsed >= run.delay + run.duration; } ),
                      m_runs.end() );
        if ( m_runs.empty() )
        {
            m_style = m_targetStyle;
        }
    }

    for ( AnimationRun& run : m_animationRuns )
    {
        run.elapsed += seconds;
    }
    if ( !m_animationRuns.empty() )
    {
        if ( m_runs.empty() )
        {
            m_style = m_targetStyle;
        }
        applyAnimations( m_style );
    }

    for ( auto& [ name, run ] : m_stateRuns )
    {
        (void)name;
        if ( !run.running )
        {
            continue;
        }
        run.elapsed += seconds;
        const double fraction = run.duration > 0 ? std::clamp( run.elapsed / run.duration, 0.0, 1.0 ) : 1.0;
        run.value = run.from + ( run.to - run.from ) * easeValue( run.timing, run.steps, run.step_start, fraction );
        if ( fraction >= 1.0 )
        {
            run.value = run.to;
            run.running = false;
        }
    }

    for ( const std::unique_ptr< Widget >& child : m_children )
    {
        child->advance( seconds );
    }
}

bool
Widget::isAnimating() const
{
    if ( !m_runs.empty() )
    {
        return true;
    }
    for ( const AnimationRun& run : m_animationRuns )
    {
        if ( std::isinf( run.spec.iterations )
             || run.elapsed < run.spec.delay + run.spec.duration * run.spec.iterations )
        {
            return true;
        }
    }
    for ( const auto& [ name, run ] : m_stateRuns )
    {
        (void)name;
        if ( run.running )
        {
            return true;
        }
    }
    for ( const std::unique_ptr< Widget >& child : m_children )
    {
        if ( child->isAnimating() )
        {
            return true;
        }
    }
    return false;
}

void
Widget::paint( Canvas& canvas ) const
{
    const ComputedStyle& computed = style();
    // `display: none` hides the subtree, as in CSS.
    if ( computed.display == Display::None )
    {
        return;
    }

    // A non-identity transform renders the subtree offscreen and blits it back
    // with the composed matrix, so children and shadows transform together.
    if ( !computed.transforms.empty() )
    {
        const AffineMatrix matrix = transformMatrix( computed, m_bounds );
        if ( !isIdentity( matrix ) )
        {
            double margin = 8.0;
            for ( const BoxShadow& shadow : computed.box_shadows )
            {
                margin = std::max( margin,
                                   std::abs( shadow.offset_x.resolve( m_bounds.width ) )
                                           + std::abs( shadow.offset_y.resolve( m_bounds.height ) )
                                           + std::abs( shadow.blur.resolve( m_bounds.height ) )
                                           + std::abs( shadow.spread.resolve( m_bounds.height ) ) + 4.0 );
            }
            const Rect region { m_bounds.x - margin,
                                m_bounds.y - margin,
                                m_bounds.width + margin * 2.0,
                                m_bounds.height + margin * 2.0 };
            if ( region.width > 0.0 && region.height > 0.0 )
            {
                Canvas offscreen( int( std::ceil( region.width ) ),
                                  int( std::ceil( region.height ) ),
                                  canvas.supersample(),
                                  canvas.renderScale() );
                offscreen.setOrigin( region.x, region.y );
                paintSelf( offscreen );
                for ( const std::unique_ptr< Widget >& child : m_children )
                {
                    child->paint( offscreen );
                }
                canvas.drawImageTransformed( offscreen.image(), region, matrix );
                return;
            }
        }
    }

    paintSelf( canvas );
    for ( const std::unique_ptr< Widget >& child : m_children )
    {
        child->paint( canvas );
    }
}

Color
Widget::themeColor( std::string_view name, Color fallback ) const
{
    if ( !m_context )
    {
        return fallback;
    }
    return m_context->theme().color( name ).value_or( fallback );
}

double
Widget::themeLength( std::string_view name, double fallback ) const
{
    if ( !m_context )
    {
        return fallback;
    }
    const auto length = m_context->theme().length( name );
    if ( !length )
    {
        return fallback;
    }
    return length->resolve( m_bounds.height, 14 );
}

double
Widget::fontSize() const
{
    if ( const auto& size = style().font_size )
    {
        return size->resolve( m_bounds.height, 14 );
    }
    return themeLength( "--font-size", 14 );
}

void
Widget::paintFocusRing( Canvas& canvas, const Rect& rect, double radius, double thickness ) const
{
    if ( !hasState( "focus" ) || thickness <= 0 )
    {
        return;
    }

    const Color outer = themeColor( "--colorStrokeFocus1", themeColor( "--focus-ring-color", { 0xFF, 0xFF, 0xFF } ) );
    const Color inner = themeColor( "--colorStrokeFocus2", themeColor( "--focus-ring-color", { 0x00, 0x00, 0x00 } ) );

    const Rect outerRect {
        rect.x - thickness * 2, rect.y - thickness * 2, rect.width + thickness * 4, rect.height + thickness * 4
    };
    canvas.strokeRoundedRect( outerRect, radius + thickness * 2, thickness, outer );

    const Rect innerRect {
        rect.x - thickness, rect.y - thickness, rect.width + thickness * 2, rect.height + thickness * 2
    };
    canvas.strokeRoundedRect( innerRect, radius + thickness, thickness, inner );
}

void
Widget::invalidateStyle()
{
    m_styleValid = false;
}

void
Widget::invalidateSubtree()
{
    invalidateStyle();
    for ( const std::unique_ptr< Widget >& child : m_children )
    {
        child->invalidateSubtree();
    }
}

}  // namespace Lingmo::render
