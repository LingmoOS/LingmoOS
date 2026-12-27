// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lingmo/graphics/color.h"
#include "lingmo/graphics/length.h"

namespace Lingmo::render
{

// One entry of the `transition` property. Durations and delays are in seconds;
// timing holds the cubic-bezier control points of the CSS timing function.
struct TransitionSpec
{
    std::string property = "all";
    double duration = 0;
    double delay = 0;
    std::array< double, 4 > timing { 0.25, 0.1, 0.25, 1.0 };
    // When positive, the timing function is steps(count, step_start).
    int timing_steps = 0;
    bool timing_step_start = false;
};

// One entry of the `animation` property. Iterations may be infinite.
struct AnimationSpec
{
    std::string name;
    double duration = 0;
    double delay = 0;
    double iterations = 1;
    std::array< double, 4 > timing { 0.25, 0.1, 0.25, 1.0 };
    int timing_steps = 0;
    bool timing_step_start = false;
    bool alternate = false;
    bool reverse = false;
    bool fill_backwards = false;
    bool fill_forwards = false;
};

// One layer of `box-shadow`. Offsets, blur and spread are lengths; when a
// layer omits its colour the engine uses a translucent black because it has no
// `currentColor` context here.
struct BoxShadow
{
    bool inset = false;
    Length offset_x { 0, Length::Unit::Pixels };
    Length offset_y { 0, Length::Unit::Pixels };
    Length blur { 0, Length::Unit::Pixels };
    Length spread { 0, Length::Unit::Pixels };
    Color color { 0, 0, 0, 0x40 };
};

enum class Display
{
    Block,
    Inline,
    Flex,
    InlineFlex,
    None,
};

enum class FlexDirection
{
    Row,
    RowReverse,
    Column,
    ColumnReverse,
};

enum class JustifyContent
{
    FlexStart,
    FlexEnd,
    Center,
    SpaceBetween,
    SpaceAround,
    SpaceEvenly,
};

enum class AlignItems
{
    Stretch,
    FlexStart,
    FlexEnd,
    Center,
    Baseline,
};

enum class FlexWrap
{
    NoWrap,
    Wrap,
    WrapReverse,
};

// One entry of the `transform` property. Translate lengths resolve against
// the element's bounds; scale stores unitless factors in `x`/`y` values and
// rotate stores radians in `angle`.
struct TransformFunction
{
    enum class Kind
    {
        Translate,
        Scale,
        Rotate,
        Matrix,
    };

    Kind kind = Kind::Translate;
    Length x { 0, Length::Unit::Pixels };
    Length y { 0, Length::Unit::Pixels };
    double angle = 0;
    std::array< double, 6 > matrix { 1, 0, 0, 1, 0, 0 };
};

// The four edges of a padding or margin box.
struct Edges
{
    std::optional< Length > top;
    std::optional< Length > right;
    std::optional< Length > bottom;
    std::optional< Length > left;
};

// The properties the engine understands. Anything else in a style sheet is
// kept for forward compatibility but ignored by the resolver.
struct ComputedStyle
{
    std::optional< Color > color;
    std::optional< Color > background_color;
    std::optional< Color > border_color;
    std::optional< Length > border_radius;
    std::optional< double > border_width;
    std::optional< Length > font_size;
    std::optional< std::string > font_family;
    std::optional< int > font_weight;
    std::optional< double > opacity;

    // Box model. The reference widgets apply padding to their content box;
    // margins and explicit widths are exposed to hosts, but the reference
    // layout stays an explicit bounds tree and does not run a flex engine.
    Edges padding;
    Edges margin;
    std::optional< Length > width;
    std::optional< Length > height;
    std::optional< Length > min_width;
    std::optional< Length > min_height;
    std::optional< Length > max_width;
    std::optional< Length > max_height;
    std::optional< Length > gap;

    std::optional< Display > display;
    std::optional< FlexDirection > flex_direction;
    std::optional< JustifyContent > justify_content;
    std::optional< AlignItems > align_items;
    std::optional< FlexWrap > flex_wrap;

    // `box-shadow` layers in declaration order; the first layer paints on top,
    // as in CSS. `display: none` skips painting.
    std::vector< BoxShadow > box_shadows;

    // `transform` functions applied left to right around `transform-origin`
    // (percentages resolve against the element's bounds).
    std::vector< TransformFunction > transforms;
    std::optional< Length > transform_origin_x;
    std::optional< Length > transform_origin_y;

    // Transitions and animations that apply to this node, in declaration order.
    std::vector< TransitionSpec > transitions;
    std::vector< AnimationSpec > animations;

    // Custom properties declared on this node.
    std::map< std::string, std::string > custom_properties;
};

}  // namespace Lingmo::render
