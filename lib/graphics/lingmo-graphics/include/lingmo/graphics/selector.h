// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lingmo/graphics/style_node.h"

namespace Lingmo::render
{

class Selector;

// [name], [name=value], [name~=value], [name^=value], [name$=value] or
// [name*=value].
struct AttributeSelector
{
    enum class Match
    {
        Exists,
        Equals,
        Includes,
        Prefix,
        Suffix,
        Substring,
    };

    std::string name;
    Match match = Match::Exists;
    std::string value;
};

// One argument list of :is()/:where()/:not(): every selector in it is tried,
// and any match counts.
struct SelectorGroup
{
    bool where = false;
    std::vector< Selector > selectors;
};

enum class Combinator
{
    None,
    Descendant,
    Child,
    Adjacent,
    Sibling,
};

// One compound selector in a complex selector. `combinator` describes how it
// relates to the compound on its left.
struct SelectorPart
{
    Combinator combinator = Combinator::None;
    std::string type;
    std::string id;
    std::vector< std::string > classes;
    std::vector< std::string > states;
    std::vector< AttributeSelector > attributes;
    std::vector< SelectorGroup > matches;
    std::vector< SelectorGroup > negations;

    bool empty() const;
    bool matchesNode( const StyleNode& node ) const;
    int specificity() const;
};

// A complex selector: compounds joined by descendant (space) or child (>) 
// combinators. Attribute selectors, :is()/:where()/:not() and pseudo-class
// states are supported; sibling combinators and pseudo-elements are not.
class Selector
{
public:
    Selector() = default;

    static std::optional< Selector > parse( std::string_view text );

    bool matches( const StyleNode& node ) const;

    // Sum of the compounds; id > class/state/attribute > type.
    int specificity() const;

    const std::vector< SelectorPart >& parts() const { return m_parts; }

    // The right-most compound, kept for single-compound callers and tests.
    const std::string& type() const { return m_parts.empty() ? m_empty : m_parts.back().type; }
    const std::string& id() const { return m_parts.empty() ? m_empty : m_parts.back().id; }
    const std::vector< std::string >& classes() const;
    const std::vector< std::string >& states() const;
    const std::vector< AttributeSelector >& attributes() const;
    const std::vector< SelectorGroup >& matches_groups() const;
    const std::vector< SelectorGroup >& negation_groups() const;

private:
    static std::optional< Selector > parse( std::string_view text, int depth );
    static std::optional< SelectorPart > parsePart( std::string_view text, int depth );

    bool matchesFrom( const StyleNode& node, std::size_t index ) const;

    std::vector< SelectorPart > m_parts;
    std::string m_empty;
};

}  // namespace Lingmo::render
