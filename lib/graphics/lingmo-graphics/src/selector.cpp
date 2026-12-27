// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/selector.h"

#include <algorithm>
#include <cctype>

#include "lingmo/graphics/value.h"

namespace Lingmo::render
{

namespace
{

constexpr std::size_t kNpos = std::string_view::npos;

std::string_view
trimmed( std::string_view text )
{
    while ( !text.empty() && std::isspace( static_cast< unsigned char >( text.front() ) ) )
    {
        text.remove_prefix( 1 );
    }
    while ( !text.empty() && std::isspace( static_cast< unsigned char >( text.back() ) ) )
    {
        text.remove_suffix( 1 );
    }
    return text;
}

bool
identifierCharacter( char c )
{
    return std::isalnum( static_cast< unsigned char >( c ) ) || c == '_' || c == '-';
}

bool
identifierStart( char c )
{
    return std::isalpha( static_cast< unsigned char >( c ) ) || c == '_' || c == '-';
}

std::string
lower( std::string_view text )
{
    std::string result( text );
    std::transform( result.begin(),
                    result.end(),
                    result.begin(),
                    []( unsigned char c ) { return static_cast< char >( std::tolower( c ) ); } );
    return result;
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

std::size_t
matchingParen( std::string_view text, std::size_t open )
{
    int depth = 0;
    for ( std::size_t i = open; i < text.size(); ++i )
    {
        if ( text[ i ] == '(' )
        {
            ++depth;
        }
        else if ( text[ i ] == ')' )
        {
            if ( --depth == 0 )
            {
                return i;
            }
        }
    }
    return kNpos;
}

std::optional< AttributeSelector >
parseAttribute( std::string_view text )
{
    text = trimmed( text );
    if ( text.empty() )
    {
        return std::nullopt;
    }

    const std::size_t operatorPos = text.find_first_of( "~^$*|=" );
    if ( operatorPos == kNpos )
    {
        for ( const char c : text )
        {
            if ( !identifierCharacter( c ) )
            {
                return std::nullopt;
            }
        }
        AttributeSelector attribute;
        attribute.name = std::string( text );
        return attribute;
    }

    const std::string_view name = trimmed( text.substr( 0, operatorPos ) );
    if ( name.empty() )
    {
        return std::nullopt;
    }
    for ( const char c : name )
    {
        if ( !identifierCharacter( c ) )
        {
            return std::nullopt;
        }
    }

    std::string_view op;
    if ( text[ operatorPos ] == '=' )
    {
        op = text.substr( operatorPos, 1 );
    }
    else if ( operatorPos + 1 < text.size() && text[ operatorPos + 1 ] == '=' )
    {
        op = text.substr( operatorPos, 2 );
    }
    else
    {
        return std::nullopt;
    }

    AttributeSelector attribute;
    attribute.name = std::string( name );
    if ( op == "=" )
    {
        attribute.match = AttributeSelector::Match::Equals;
    }
    else if ( op == "~=" )
    {
        attribute.match = AttributeSelector::Match::Includes;
    }
    else if ( op == "^=" )
    {
        attribute.match = AttributeSelector::Match::Prefix;
    }
    else if ( op == "$=" )
    {
        attribute.match = AttributeSelector::Match::Suffix;
    }
    else if ( op == "*=" )
    {
        attribute.match = AttributeSelector::Match::Substring;
    }
    else
    {
        return std::nullopt;
    }
    attribute.value = unquote( trimmed( text.substr( operatorPos + op.size() ) ) );
    return attribute;
}

bool
groupMatches( const std::vector< SelectorGroup >& groups, const StyleNode& node )
{
    return std::all_of( groups.begin(),
                        groups.end(),
                        [ &node ]( const SelectorGroup& group )
                        {
                            return std::any_of( group.selectors.begin(),
                                                group.selectors.end(),
                                                [ &node ]( const Selector& selector )
                                                { return selector.matches( node ); } );
                        } );
}

bool
groupNoneMatches( const std::vector< SelectorGroup >& groups, const StyleNode& node )
{
    return std::none_of( groups.begin(),
                         groups.end(),
                         [ &node ]( const SelectorGroup& group )
                         {
                             return std::any_of( group.selectors.begin(),
                                                 group.selectors.end(),
                                                 [ &node ]( const Selector& selector )
                                                 { return selector.matches( node ); } );
                         } );
}

bool
attributeMatches( const AttributeSelector& attribute, const StyleNode& node )
{
    const auto found = node.attributes.find( attribute.name );
    if ( found == node.attributes.end() )
    {
        return false;
    }

    const std::string& value = found->second;
    switch ( attribute.match )
    {
    case AttributeSelector::Match::Exists:
        return true;
    case AttributeSelector::Match::Equals:
        return value == attribute.value;
    case AttributeSelector::Match::Prefix:
        return value.rfind( attribute.value, 0 ) == 0;
    case AttributeSelector::Match::Suffix:
        return value.size() >= attribute.value.size() && !attribute.value.empty()
               && value.compare( value.size() - attribute.value.size(), attribute.value.size(), attribute.value ) == 0;
    case AttributeSelector::Match::Substring:
        return !attribute.value.empty() && value.find( attribute.value ) != std::string::npos;
    case AttributeSelector::Match::Includes:
    {
        if ( attribute.value.empty() )
        {
            return false;
        }
        std::size_t cursor = 0;
        while ( cursor < value.size() )
        {
            while ( cursor < value.size() && std::isspace( static_cast< unsigned char >( value[ cursor ] ) ) )
            {
                ++cursor;
            }
            const std::size_t begin = cursor;
            while ( cursor < value.size() && !std::isspace( static_cast< unsigned char >( value[ cursor ] ) ) )
            {
                ++cursor;
            }
            if ( value.substr( begin, cursor - begin ) == attribute.value )
            {
                return true;
            }
        }
        return false;
    }
    }
    return false;
}

int
groupSpecificity( const std::vector< SelectorGroup >& groups )
{
    int result = 0;
    for ( const SelectorGroup& group : groups )
    {
        if ( group.where )
        {
            continue;
        }
        int best = 0;
        for ( const Selector& selector : group.selectors )
        {
            best = std::max( best, selector.specificity() );
        }
        result += best;
    }
    return result;
}

}  // namespace

bool
SelectorPart::empty() const
{
    return type.empty() && id.empty() && classes.empty() && states.empty() && attributes.empty() && matches.empty()
           && negations.empty();
}

bool
SelectorPart::matchesNode( const StyleNode& node ) const
{
    if ( !type.empty() && type != node.type )
    {
        return false;
    }
    if ( !id.empty() && id != node.id )
    {
        return false;
    }
    for ( const std::string& name : classes )
    {
        if ( !node.hasClass( name ) )
        {
            return false;
        }
    }
    for ( const std::string& state : states )
    {
        if ( !node.hasState( state ) )
        {
            return false;
        }
    }
    for ( const AttributeSelector& attribute : attributes )
    {
        if ( !attributeMatches( attribute, node ) )
        {
            return false;
        }
    }
    return groupMatches( matches, node ) && groupNoneMatches( negations, node );
}

int
SelectorPart::specificity() const
{
    int result = 100 * !id.empty() + 10 * int( classes.size() + states.size() + attributes.size() ) + !type.empty();
    result += groupSpecificity( matches );
    result += groupSpecificity( negations );
    return result;
}

std::optional< Selector >
Selector::parse( std::string_view text )
{
    return parse( text, 0 );
}

std::optional< Selector >
Selector::parse( std::string_view text, int depth )
{
    text = trimmed( text );
    if ( text.empty() || depth > 16 )
    {
        return std::nullopt;
    }

    struct CompoundText
    {
        Combinator combinator = Combinator::None;
        std::string_view text;
    };

    std::vector< CompoundText > compounds;
    Combinator next = Combinator::None;
    std::size_t begin = 0;
    while ( begin < text.size() && std::isspace( static_cast< unsigned char >( text[ begin ] ) ) )
    {
        ++begin;
    }
    std::size_t i = begin;
    int parentheses = 0;
    int brackets = 0;
    bool expectingChild = false;

    const auto flush = [ & ]( std::size_t end ) -> bool
    {
        const std::string_view part = trimmed( text.substr( begin, end - begin ) );
        if ( part.empty() )
        {
            return false;
        }
        compounds.push_back( { next, part } );
        expectingChild = false;
        return true;
    };

    while ( i < text.size() )
    {
        const char c = text[ i ];
        if ( c == '(' )
        {
            ++parentheses;
        }
        else if ( c == ')' )
        {
            --parentheses;
        }
        else if ( c == '[' )
        {
            ++brackets;
        }
        else if ( c == ']' )
        {
            --brackets;
        }
        else if ( parentheses == 0 && brackets == 0 && std::isspace( static_cast< unsigned char >( c ) ) )
        {
            std::size_t j = i;
            while ( j < text.size() && std::isspace( static_cast< unsigned char >( text[ j ] ) ) )
            {
                ++j;
            }
            if ( j >= text.size() )
            {
                if ( !flush( i ) )
                {
                    return std::nullopt;
                }
                i = j;
                begin = j;
                break;
            }
            if ( text[ j ] == '>' || text[ j ] == '+' || text[ j ] == '~' )
            {
                if ( !flush( i ) )
                {
                    return std::nullopt;
                }
                next = text[ j ] == '>' ? Combinator::Child
                       : text[ j ] == '+' ? Combinator::Adjacent
                                          : Combinator::Sibling;
                i = j + 1;
                while ( i < text.size() && std::isspace( static_cast< unsigned char >( text[ i ] ) ) )
                {
                    ++i;
                }
                begin = i;
                expectingChild = true;
                continue;
            }
            if ( !flush( i ) )
            {
                return std::nullopt;
            }
            next = Combinator::Descendant;
            i = j;
            begin = j;
            continue;
        }
        else if ( parentheses == 0 && brackets == 0 && c == '>' )
        {
            if ( !flush( i ) )
            {
                return std::nullopt;
            }
            next = Combinator::Child;
            ++i;
            while ( i < text.size() && std::isspace( static_cast< unsigned char >( text[ i ] ) ) )
            {
                ++i;
            }
            begin = i;
            expectingChild = true;
            continue;
        }
        else if ( parentheses == 0 && brackets == 0 && ( c == '+' || c == '~' ) )
        {
            if ( !flush( i ) )
            {
                return std::nullopt;
            }
            next = c == '+' ? Combinator::Adjacent : Combinator::Sibling;
            ++i;
            while ( i < text.size() && std::isspace( static_cast< unsigned char >( text[ i ] ) ) )
            {
                ++i;
            }
            begin = i;
            expectingChild = true;
            continue;
        }
        ++i;
    }

    if ( begin < text.size() )
    {
        if ( !flush( text.size() ) )
        {
            return std::nullopt;
        }
    }
    if ( expectingChild )
    {
        return std::nullopt;
    }

    Selector selector;
    for ( const CompoundText& compound : compounds )
    {
        auto part = parsePart( compound.text, depth );
        if ( !part )
        {
            return std::nullopt;
        }
        part->combinator = compound.combinator;
        selector.m_parts.push_back( std::move( *part ) );
    }
    if ( selector.m_parts.empty() )
    {
        return std::nullopt;
    }
    return selector;
}

std::optional< SelectorPart >
Selector::parsePart( std::string_view text, int depth )
{
    text = trimmed( text );
    if ( text.empty() || depth > 16 )
    {
        return std::nullopt;
    }

    SelectorPart part;
    std::size_t i = 0;

    if ( text[ i ] == '*' )
    {
        ++i;
    }
    else if ( identifierStart( text[ i ] ) )
    {
        const std::size_t begin = i;
        while ( i < text.size() && identifierCharacter( text[ i ] ) )
        {
            ++i;
        }
        part.type = std::string( text.substr( begin, i - begin ) );
    }

    while ( i < text.size() )
    {
        const char marker = text[ i ];
        if ( marker == '[' )
        {
            const std::size_t close = text.find( ']', i + 1 );
            if ( close == kNpos )
            {
                return std::nullopt;
            }
            const auto attribute = parseAttribute( text.substr( i + 1, close - i - 1 ) );
            if ( !attribute )
            {
                return std::nullopt;
            }
            part.attributes.push_back( *attribute );
            i = close + 1;
            continue;
        }
        if ( marker != '.' && marker != '#' && marker != ':' )
        {
            return std::nullopt;
        }
        ++i;
        const std::size_t begin = i;
        while ( i < text.size() && identifierCharacter( text[ i ] ) )
        {
            ++i;
        }
        if ( i == begin )
        {
            return std::nullopt;
        }

        const std::string name( text.substr( begin, i - begin ) );
        if ( marker == '.' )
        {
            part.classes.push_back( name );
        }
        else if ( marker == '#' )
        {
            part.id = name;
        }
        else if ( i < text.size() && text[ i ] == '(' )
        {
            const std::size_t close = matchingParen( text, i );
            if ( close == kNpos )
            {
                return std::nullopt;
            }

            const std::string functional = lower( name );
            if ( functional != "is" && functional != "where" && functional != "not" )
            {
                return std::nullopt;
            }

            SelectorGroup group;
            group.where = functional == "where";
            for ( const std::string_view argument : splitCommas( text.substr( i + 1, close - i - 1 ) ) )
            {
                const auto inner = parse( argument, depth + 1 );
                if ( !inner )
                {
                    return std::nullopt;
                }
                group.selectors.push_back( *inner );
            }
            if ( group.selectors.empty() )
            {
                return std::nullopt;
            }

            if ( functional == "not" )
            {
                part.negations.push_back( std::move( group ) );
            }
            else
            {
                part.matches.push_back( std::move( group ) );
            }
            i = close + 1;
        }
        else
        {
            part.states.push_back( name );
        }
    }

    if ( part.empty() )
    {
        return std::nullopt;
    }
    return part;
}

bool
Selector::matches( const StyleNode& node ) const
{
    return !m_parts.empty() && matchesFrom( node, m_parts.size() - 1 );
}

bool
Selector::matchesFrom( const StyleNode& node, std::size_t index ) const
{
    if ( !m_parts[ index ].matchesNode( node ) )
    {
        return false;
    }
    if ( index == 0 )
    {
        return true;
    }

    const Combinator combinator = m_parts[ index ].combinator;
    if ( combinator == Combinator::Child )
    {
        return node.parent && matchesFrom( *node.parent, index - 1 );
    }
    if ( combinator == Combinator::Adjacent )
    {
        return node.previous_sibling && matchesFrom( *node.previous_sibling, index - 1 );
    }
    if ( combinator == Combinator::Sibling )
    {
        for ( const StyleNode* sibling = node.previous_sibling; sibling; sibling = sibling->previous_sibling )
        {
            if ( matchesFrom( *sibling, index - 1 ) )
            {
                return true;
            }
        }
        return false;
    }
    for ( const StyleNode* parent = node.parent; parent; parent = parent->parent )
    {
        if ( matchesFrom( *parent, index - 1 ) )
        {
            return true;
        }
    }
    return false;
}

int
Selector::specificity() const
{
    int result = 0;
    for ( const SelectorPart& part : m_parts )
    {
        result += part.specificity();
    }
    return result;
}

const std::vector< std::string >&
Selector::classes() const
{
    static const std::vector< std::string > empty;
    return m_parts.empty() ? empty : m_parts.back().classes;
}

const std::vector< std::string >&
Selector::states() const
{
    static const std::vector< std::string > empty;
    return m_parts.empty() ? empty : m_parts.back().states;
}

const std::vector< AttributeSelector >&
Selector::attributes() const
{
    static const std::vector< AttributeSelector > empty;
    return m_parts.empty() ? empty : m_parts.back().attributes;
}

const std::vector< SelectorGroup >&
Selector::matches_groups() const
{
    static const std::vector< SelectorGroup > empty;
    return m_parts.empty() ? empty : m_parts.back().matches;
}

const std::vector< SelectorGroup >&
Selector::negation_groups() const
{
    static const std::vector< SelectorGroup > empty;
    return m_parts.empty() ? empty : m_parts.back().negations;
}

}  // namespace Lingmo::render
