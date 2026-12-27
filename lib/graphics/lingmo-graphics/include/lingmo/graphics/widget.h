// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lingmo/graphics/computed_style.h"
#include "lingmo/graphics/rect.h"

namespace Lingmo::render
{

class Canvas;
class StyleContext;

// The reference widget tree. It deliberately stays small: layout is explicit
// bounds, styles come from the engine, and painting goes to a Canvas.
class Widget
{
public:
    virtual ~Widget() = default;

    void setStyleType( std::string type );
    const std::string& styleType() const { return m_styleType; }

    void setStyleId( std::string id );
    const std::string& styleId() const { return m_styleId; }

    void addStyleClass( std::string name );
    void setStyleClasses( std::vector< std::string > classes );
    const std::vector< std::string >& styleClasses() const { return m_styleClasses; }

    // Attributes feed attribute selectors such as `[disabled]`.
    void setAttribute( std::string name, std::string value = { } );
    void removeAttribute( std::string_view name );
    bool hasAttribute( std::string_view name ) const;
    const std::map< std::string, std::string >& attributes() const { return m_attributes; }

    void setState( std::string_view state, bool enabled );
    bool hasState( std::string_view state ) const;

    void setBounds( const Rect& bounds );
    const Rect& bounds() const { return m_bounds; }

    void addChild( std::unique_ptr< Widget > child );
    const std::vector< std::unique_ptr< Widget > >& children() const { return m_children; }

    void setContext( const StyleContext* context );
    const StyleContext* context() const { return m_context; }

    const ComputedStyle& style() const;

    // Advances `transition` animations by the wall time since the last call.
    // The widget and its children are updated; call it once per rendered frame.
    void advance( double seconds );
    bool isAnimating() const;

    // A state's transition weight: 0 when off, 1 when on, eased while the
    // widget's transition runs. Controls use it for movement that CSS cannot
    // express, such as a switch thumb crossing its track.
    double stateWeight( std::string_view state ) const;

    virtual void paint( Canvas& canvas ) const;

protected:
    virtual void paintSelf( Canvas& canvas ) const { (void)canvas; }

    Color themeColor( std::string_view name, Color fallback ) const;
    double themeLength( std::string_view name, double fallback ) const;
    double fontSize() const;
    void paintFocusRing( Canvas& canvas, const Rect& rect, double radius, double thickness = 2.0 ) const;

private:
    struct PropertyRun
    {
        std::string property;
        double duration = 0;
        double delay = 0;
        double elapsed = 0;
        std::array< double, 4 > timing { 0.25, 0.1, 0.25, 1.0 };
        int steps = 0;
        bool step_start = false;
    };

    struct StateRun
    {
        double value = 0;
        double from = 0;
        double to = 0;
        double elapsed = 0;
        double duration = 0;
        std::array< double, 4 > timing { 0.25, 0.1, 0.25, 1.0 };
        int steps = 0;
        bool step_start = false;
        bool running = false;
    };

    struct AnimationRun
    {
        AnimationSpec spec;
        std::vector< std::pair< double, ComputedStyle > > steps;
        double elapsed = 0;
    };

    void invalidateStyle();
    void invalidateSubtree();
    void propagateContext();
    void startPropertyRuns( const ComputedStyle& from, const ComputedStyle& to ) const;
    const TransitionSpec* stateTransition() const;
    void syncAnimations( const ComputedStyle& target ) const;
    void applyAnimations( ComputedStyle& style ) const;

    std::string m_styleType = "Widget";
    std::string m_styleId;
    std::vector< std::string > m_styleClasses;
    std::map< std::string, std::string > m_attributes;
    std::vector< std::string > m_states;
    Rect m_bounds;
    std::vector< std::unique_ptr< Widget > > m_children;
    Widget* m_parent = nullptr;
    const StyleContext* m_context = nullptr;

    mutable ComputedStyle m_style;
    mutable ComputedStyle m_targetStyle;
    mutable ComputedStyle m_fromStyle;
    mutable std::vector< PropertyRun > m_runs;
    mutable std::vector< AnimationRun > m_animationRuns;
    mutable bool m_hasComputedStyle = false;
    mutable bool m_styleValid = false;
    mutable std::uint64_t m_styleGeneration = 0;
    std::map< std::string, StateRun > m_stateRuns;
};

}  // namespace Lingmo::render
