// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/style_sheet.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <system_error>

#include "lingmo/graphics/value.h"

namespace Lingmo::render
{

namespace
{

constexpr std::size_t kNpos = std::string_view::npos;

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

void
addError( std::vector< ParseError >& errors,
          std::string_view text,
          std::size_t offset,
          ParseErrorCode::Value code,
          std::string message )
{
    ParseError error;
    error.code = code;
    error.message = std::move( message );
    const std::size_t limit = std::min( offset, text.size() );
    for ( std::size_t i = 0; i < limit; ++i )
    {
        if ( text[ i ] == '\n' )
        {
            ++error.line;
            error.column = 1;
        }
        else
        {
            ++error.column;
        }
    }
    errors.push_back( std::move( error ) );
}

// Returns the offset just past a comment, or kNpos when it never closes.
std::size_t
skipComment( std::string_view text, std::size_t offset )
{
    const std::size_t end = text.find( "*/", offset + 2 );
    return end == kNpos ? kNpos : end + 2;
}

// Returns the offset just past a quoted string, or kNpos when it never closes.
std::size_t
skipString( std::string_view text, std::size_t offset )
{
    const char quote = text[ offset ];
    for ( std::size_t i = offset + 1; i < text.size(); ++i )
    {
        if ( text[ i ] == '\\' )
        {
            ++i;
            continue;
        }
        if ( text[ i ] == quote )
        {
            return i + 1;
        }
    }
    return kNpos;
}

std::size_t
skipSpaceAndComments( std::string_view text, std::size_t offset, std::vector< ParseError >& errors )
{
    while ( offset < text.size() )
    {
        if ( isSpace( text[ offset ] ) )
        {
            ++offset;
            continue;
        }
        if ( text[ offset ] == '/' && offset + 1 < text.size() && text[ offset + 1 ] == '*' )
        {
            const std::size_t next = skipComment( text, offset );
            if ( next == kNpos )
            {
                addError( errors, text, offset, ParseErrorCode::UnterminatedComment, "Unterminated comment" );
                return text.size();
            }
            offset = next;
            continue;
        }
        break;
    }
    return offset;
}

// Finds the first occurrence of `target` outside comments, strings and
// parentheses.
std::size_t
findTopLevel( std::string_view text, std::size_t offset, char target )
{
    int parentheses = 0;
    for ( std::size_t i = offset; i < text.size(); )
    {
        if ( text[ i ] == '/' && i + 1 < text.size() && text[ i + 1 ] == '*' )
        {
            const std::size_t next = skipComment( text, i );
            if ( next == kNpos )
            {
                return kNpos;
            }
            i = next;
            continue;
        }
        if ( text[ i ] == '"' || text[ i ] == '\'' )
        {
            const std::size_t next = skipString( text, i );
            if ( next == kNpos )
            {
                return kNpos;
            }
            i = next;
            continue;
        }
        if ( text[ i ] == '(' )
        {
            ++parentheses;
        }
        else if ( text[ i ] == ')' )
        {
            --parentheses;
        }
        else if ( text[ i ] == target && parentheses <= 0 )
        {
            return i;
        }
        ++i;
    }
    return kNpos;
}

std::size_t
findClosingBrace( std::string_view text, std::size_t open )
{
    int depth = 1;
    for ( std::size_t i = open + 1; i < text.size(); )
    {
        if ( text[ i ] == '/' && i + 1 < text.size() && text[ i + 1 ] == '*' )
        {
            const std::size_t next = skipComment( text, i );
            if ( next == kNpos )
            {
                return kNpos;
            }
            i = next;
            continue;
        }
        if ( text[ i ] == '"' || text[ i ] == '\'' )
        {
            const std::size_t next = skipString( text, i );
            if ( next == kNpos )
            {
                return kNpos;
            }
            i = next;
            continue;
        }
        if ( text[ i ] == '{' )
        {
            ++depth;
            if ( depth > 256 )
            {
                return kNpos;
            }
        }
        else if ( text[ i ] == '}' )
        {
            --depth;
            if ( depth == 0 )
            {
                return i;
            }
        }
        ++i;
    }
    return kNpos;
}

struct Part
{
    std::string_view text;
    std::size_t offset = 0;
};

std::vector< Part >
splitTopLevel( std::string_view text, std::size_t base, char separator )
{
    std::vector< Part > parts;
    std::size_t begin = 0;
    int parentheses = 0;
    for ( std::size_t i = 0; i < text.size(); )
    {
        if ( text[ i ] == '/' && i + 1 < text.size() && text[ i + 1 ] == '*' )
        {
            const std::size_t next = skipComment( text, i );
            if ( next == kNpos )
            {
                break;
            }
            i = next;
            continue;
        }
        if ( text[ i ] == '"' || text[ i ] == '\'' )
        {
            const std::size_t next = skipString( text, i );
            if ( next == kNpos )
            {
                break;
            }
            i = next;
            continue;
        }
        if ( text[ i ] == '(' )
        {
            ++parentheses;
        }
        else if ( text[ i ] == ')' )
        {
            --parentheses;
        }
        else if ( text[ i ] == separator && parentheses <= 0 )
        {
            parts.push_back( { text.substr( begin, i - begin ), base + begin } );
            begin = i + 1;
        }
        ++i;
    }
    parts.push_back( { text.substr( begin ), base + begin } );
    return parts;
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

bool
validPropertyName( std::string_view name )
{
    if ( name.empty() )
    {
        return false;
    }
    if ( name.rfind( "--", 0 ) == 0 )
    {
        return name.size() > 2;
    }
    for ( char c : name )
    {
        if ( !std::isalnum( static_cast< unsigned char >( c ) ) && c != '-' )
        {
            return false;
        }
    }
    return std::isalpha( static_cast< unsigned char >( name.front() ) ) || name.front() == '-';
}

std::string_view
stripImportant( std::string_view value )
{
    value = trimmed( value );
    constexpr std::string_view important = "!important";
    if ( value.size() >= important.size() && lower( value.substr( value.size() - important.size() ) ) == important )
    {
        value.remove_suffix( important.size() );
    }
    return trimmed( value );
}

// Replaces complete comments with spaces, keeping newlines so error offsets and
// line numbers still match the original file. Unterminated comments are left
// for the parser to report.
std::string
blankComments( std::string_view text )
{
    std::string result( text );
    for ( std::size_t i = 0; i < result.size(); )
    {
        if ( result[ i ] == '"' || result[ i ] == '\'' )
        {
            const std::size_t next = skipString( result, i );
            if ( next == kNpos )
            {
                break;
            }
            i = next;
            continue;
        }
        if ( result[ i ] == '/' && i + 1 < result.size() && result[ i + 1 ] == '*' )
        {
            const std::size_t end = result.find( "*/", i + 2 );
            if ( end == kNpos )
            {
                break;
            }
            for ( std::size_t j = i; j < end + 2; ++j )
            {
                if ( result[ j ] != '\n' )
                {
                    result[ j ] = ' ';
                }
            }
            i = end + 2;
            continue;
        }
        ++i;
    }
    return result;
}

bool
parseDeclarations( std::string_view text,
                   std::string_view body,
                   std::size_t bodyOffset,
                   std::vector< Declaration >& declarations,
                   std::vector< ParseError >& errors,
                   std::size_t& declarationCount,
                   const ParseOptions& options )
{
    for ( const Part& part : splitTopLevel( body, bodyOffset, ';' ) )
    {
        const std::string_view declaration = trimmed( part.text );
        if ( declaration.empty() )
        {
            continue;
        }
        if ( declarationCount >= options.maxDeclarations )
        {
            addError( errors,
                      text,
                      part.offset,
                      ParseErrorCode::TooManyDeclarations,
                      "Style sheet has more declarations than the configured limit" );
            break;
        }
        ++declarationCount;
        const std::size_t colon = findTopLevel( declaration, 0, ':' );
        if ( colon == kNpos )
        {
            addError( errors, text, part.offset, ParseErrorCode::InvalidDeclaration, "Expected ':' in declaration" );
            continue;
        }
        const std::string rawProperty( trimmed( declaration.substr( 0, colon ) ) );
        const std::string property = rawProperty.rfind( "--", 0 ) == 0 ? rawProperty : lower( rawProperty );
        const std::string_view value = stripImportant( declaration.substr( colon + 1 ) );
        if ( !validPropertyName( property ) )
        {
            addError( errors, text, part.offset, ParseErrorCode::InvalidProperty, "Invalid property name" );
            continue;
        }
        if ( value.empty() )
        {
            addError( errors, text, part.offset, ParseErrorCode::EmptyValue, "Empty value" );
            continue;
        }
        declarations.push_back( { property, std::string( value ) } );
    }
    return !declarations.empty();
}

std::optional< double >
parseKeyframeOffset( std::string_view text )
{
    text = trimmed( text );
    const std::string lowered = lower( text );
    if ( lowered == "from" )
    {
        return 0.0;
    }
    if ( lowered == "to" )
    {
        return 1.0;
    }
    if ( text.ends_with( '%' ) )
    {
        const auto number = parseNumber( trimmed( text.substr( 0, text.size() - 1 ) ) );
        if ( !number )
        {
            return std::nullopt;
        }
        return std::clamp( *number / 100.0, 0.0, 1.0 );
    }
    return std::nullopt;
}

MediaCondition
parseMediaPrelude( std::string_view text )
{
    MediaCondition condition;
    const std::string lowered = lower( trimmed( text ) );
    if ( lowered.empty() )
    {
        return condition;
    }
    if ( lowered.find( ',' ) != std::string::npos || lowered.find( "not " ) != std::string::npos )
    {
        condition.never = true;
        return condition;
    }

    const std::size_t firstParen = lowered.find( '(' );
    std::string type( trimmed( firstParen == std::string::npos ? std::string_view( lowered )
                                                               : std::string_view( lowered ).substr( 0, firstParen ) ) );
    if ( type.rfind( "only ", 0 ) == 0 )
    {
        type = trimmed( type.substr( 5 ) );
    }
    if ( type.ends_with( "and" ) )
    {
        type = trimmed( type.substr( 0, type.size() - 3 ) );
    }
    if ( !type.empty() && type != "all" && type != "screen" )
    {
        condition.never = true;
        return condition;
    }

    std::size_t pos = 0;
    while ( true )
    {
        const std::size_t open = lowered.find( '(', pos );
        if ( open == std::string::npos )
        {
            break;
        }
        const std::size_t close = lowered.find( ')', open );
        if ( close == std::string::npos )
        {
            condition.never = true;
            break;
        }

        const std::string feature( trimmed( lowered.substr( open + 1, close - open - 1 ) ) );
        const std::size_t colon = feature.find( ':' );
        const std::string name( trimmed( feature.substr( 0, colon ) ) );
        const std::string value
            = colon == std::string::npos ? std::string() : std::string( trimmed( feature.substr( colon + 1 ) ) );

        if ( name == "prefers-color-scheme" )
        {
            if ( value == "dark" )
            {
                condition.dark = true;
            }
            else if ( value == "light" )
            {
                condition.dark = false;
            }
            else
            {
                condition.never = true;
            }
        }
        else if ( name == "prefers-reduced-motion" )
        {
            if ( value == "reduce" )
            {
                condition.reduced_motion = true;
            }
            else if ( value == "no-preference" )
            {
                condition.reduced_motion = false;
            }
            else
            {
                condition.never = true;
            }
        }
        else
        {
            condition.never = true;
        }
        pos = close + 1;
    }
    return condition;
}

// The declaration names the resolver understands. @supports is evaluated
// against this list so a theme can guard a newer declaration.
bool
isSupportedProperty( std::string_view property )
{
    static constexpr std::string_view kProperties[] = {
        "color",
        "background-color",
        "border-color",
        "border-radius",
        "border-width",
        "font-size",
        "font-family",
        "font-weight",
        "opacity",
        "padding",
        "padding-top",
        "padding-right",
        "padding-bottom",
        "padding-left",
        "margin",
        "margin-top",
        "margin-right",
        "margin-bottom",
        "margin-left",
        "width",
        "height",
        "min-width",
        "min-height",
        "max-width",
        "max-height",
        "gap",
        "display",
        "flex-direction",
        "justify-content",
        "align-items",
        "flex-wrap",
        "box-shadow",
        "transform",
        "transform-origin",
        "transition",
        "transition-property",
        "transition-duration",
        "transition-delay",
        "transition-timing-function",
        "animation",
        "animation-name",
        "animation-duration",
        "animation-delay",
        "animation-iteration-count",
        "animation-timing-function",
        "animation-direction",
        "animation-fill-mode",
    };
    if ( property.rfind( "--", 0 ) == 0 )
    {
        return true;
    }
    return std::find( std::begin( kProperties ), std::end( kProperties ), property ) != std::end( kProperties );
}

// Evaluates an @supports prelude: `(property: value)` conditions joined with
// `and`/`or` and negated with `not`. Unknown properties and unsupported values
// (such as `display: grid`) are reported as not supported.
class SupportsParser
{
public:
    explicit SupportsParser( std::string_view text )
        : m_text( text )
    {
    }

    bool matches()
    {
        const std::optional< bool > result = parseOr();
        skipSpace();
        return result.value_or( false ) && m_pos == m_text.size();
    }

private:
    void skipSpace()
    {
        while ( m_pos < m_text.size() && isSpace( m_text[ m_pos ] ) )
        {
            ++m_pos;
        }
    }

    std::optional< bool > parseOr()
    {
        auto left = parseAnd();
        if ( !left )
        {
            return std::nullopt;
        }
        while ( true )
        {
            skipSpace();
            if ( !consumeKeyword( "or" ) )
            {
                return left;
            }
            const auto right = parseAnd();
            if ( !right )
            {
                return std::nullopt;
            }
            *left = *left || *right;
        }
    }

    std::optional< bool > parseAnd()
    {
        auto left = parseUnary();
        if ( !left )
        {
            return std::nullopt;
        }
        while ( true )
        {
            skipSpace();
            if ( !consumeKeyword( "and" ) )
            {
                return left;
            }
            const auto right = parseUnary();
            if ( !right )
            {
                return std::nullopt;
            }
            *left = *left && *right;
        }
    }

    std::optional< bool > parseUnary()
    {
        skipSpace();
        if ( m_pos >= m_text.size() )
        {
            return std::nullopt;
        }
        if ( consumeKeyword( "not" ) )
        {
            const auto value = parseUnary();
            if ( !value )
            {
                return std::nullopt;
            }
            return !*value;
        }
        if ( m_text[ m_pos ] != '(' )
        {
            return std::nullopt;
        }
        const std::size_t close = matchingParen( m_pos );
        if ( close == kNpos )
        {
            return std::nullopt;
        }
        const std::string_view inner = trimmed( m_text.substr( m_pos + 1, close - m_pos - 1 ) );
        m_pos = close + 1;
        if ( inner.rfind( "selector(", 0 ) == 0 || inner.rfind( "font-tech(", 0 ) == 0
             || inner.rfind( "font-format(", 0 ) == 0 )
        {
            return false;
        }
        return supportsDeclaration( inner );
    }

    bool consumeKeyword( std::string_view keyword )
    {
        if ( m_text.size() - m_pos < keyword.size() )
        {
            return false;
        }
        if ( lower( m_text.substr( m_pos, keyword.size() ) ) != keyword )
        {
            return false;
        }
        const std::size_t next = m_pos + keyword.size();
        if ( next < m_text.size()
             && ( std::isalnum( static_cast< unsigned char >( m_text[ next ] ) ) || m_text[ next ] == '-'
                  || m_text[ next ] == '_' ) )
        {
            return false;
        }
        m_pos = next;
        return true;
    }

    std::size_t matchingParen( std::size_t open ) const
    {
        int depth = 1;
        for ( std::size_t i = open + 1; i < m_text.size(); ++i )
        {
            if ( m_text[ i ] == '(' )
            {
                ++depth;
            }
            else if ( m_text[ i ] == ')' )
            {
                --depth;
                if ( depth == 0 )
                {
                    return i;
                }
            }
        }
        return kNpos;
    }

    static bool supportsDeclaration( std::string_view declaration )
    {
        const std::size_t colon = declaration.find( ':' );
        const std::string name = lower( trimmed( declaration.substr( 0, colon ) ) );
        if ( !isSupportedProperty( name ) )
        {
            return false;
        }
        if ( colon == kNpos )
        {
            return true;
        }
        const std::string value = lower( trimmed( declaration.substr( colon + 1 ) ) );
        if ( value.empty() )
        {
            return false;
        }
        if ( name == "display" )
        {
            return value == "block" || value == "inline" || value == "flex" || value == "inline-flex"
                || value == "none";
        }
        return true;
    }

    std::string_view m_text;
    std::size_t m_pos = 0;
};

// Extracts the target from an @import prelude: `url(...)` or a quoted string.
// A trailing media query is ignored.
std::string
parseImportTarget( std::string_view prelude )
{
    prelude = trimmed( prelude );
    if ( prelude.empty() )
    {
        return { };
    }
    if ( prelude.size() >= 4 && lower( prelude.substr( 0, 4 ) ) == "url(" )
    {
        const std::size_t close = prelude.find( ')' );
        if ( close == kNpos )
        {
            return { };
        }
        return unquote( trimmed( prelude.substr( 4, close - 4 ) ) );
    }
    if ( prelude.front() == '"' || prelude.front() == '\'' )
    {
        const std::size_t close = prelude.find( prelude.front(), 1 );
        if ( close == kNpos )
        {
            return { };
        }
        return std::string( prelude.substr( 1, close - 1 ) );
    }
    return { };
}

// Parses the rule list inside an @media or @supports block.
void
parseNestedRules( std::string_view text,
                  std::size_t cursor,
                  std::size_t close,
                  const MediaCondition& media,
                  bool supported,
                  const ParseOptions& options,
                  std::vector< Rule >& rules,
                  std::vector< ParseError >& errors,
                  std::size_t& declarationCount )
{
    while ( true )
    {
        cursor = skipSpaceAndComments( text, cursor, errors );
        if ( cursor >= close )
        {
            break;
        }
        if ( rules.size() >= options.maxRules )
        {
            addError( errors,
                      text,
                      cursor,
                      ParseErrorCode::TooManyRules,
                      "Style sheet has more rules than the configured limit" );
            break;
        }
        if ( text[ cursor ] == '@' )
        {
            addError( errors, text, cursor, ParseErrorCode::UnsupportedAtRule, "Nested at-rules are not supported" );
            const std::size_t nestedOpen = findTopLevel( text, cursor, '{' );
            if ( nestedOpen == kNpos )
            {
                break;
            }
            const std::size_t nestedClose = findClosingBrace( text, nestedOpen );
            if ( nestedClose == kNpos || nestedClose > close )
            {
                break;
            }
            cursor = nestedClose + 1;
            continue;
        }

        const std::size_t ruleOpen = findTopLevel( text, cursor, '{' );
        if ( ruleOpen == kNpos || ruleOpen > close )
        {
            addError( errors, text, cursor, ParseErrorCode::ExpectedBlock, "Expected '{'" );
            break;
        }
        const std::size_t ruleClose = findClosingBrace( text, ruleOpen );
        if ( ruleClose == kNpos || ruleClose > close )
        {
            addError( errors, text, ruleOpen, ParseErrorCode::UnterminatedRule, "Unterminated rule" );
            break;
        }

        std::vector< Selector > selectors;
        bool valid = true;
        for ( const Part& part : splitTopLevel( text.substr( cursor, ruleOpen - cursor ), cursor, ',' ) )
        {
            const auto selector = Selector::parse( trimmed( part.text ) );
            if ( !selector )
            {
                addError( errors, text, part.offset, ParseErrorCode::UnsupportedSelector, "Unsupported selector" );
                valid = false;
                break;
            }
            selectors.push_back( *selector );
        }

        if ( valid && !selectors.empty() )
        {
            std::vector< Declaration > declarations;
            parseDeclarations( text,
                               text.substr( ruleOpen + 1, ruleClose - ruleOpen - 1 ),
                               ruleOpen + 1,
                               declarations,
                               errors,
                               declarationCount,
                               options );
            if ( !declarations.empty() )
            {
                Rule rule;
                rule.selectors = std::move( selectors );
                rule.declarations = std::move( declarations );
                rule.media = media;
                rule.supported = supported;
                rule.order = rules.size();
                rules.push_back( std::move( rule ) );
            }
        }
        cursor = ruleClose + 1;
    }
}

void parseInto( std::string_view text,
                const ParseOptions& options,
                const std::filesystem::path* baseDirectory,
                std::size_t depth,
                std::set< std::string >& imported,
                std::vector< Rule >& rules,
                std::vector< Keyframes >& keyframes,
                std::vector< ParseError >& errors,
                std::size_t& declarationCount );

}  // namespace

ParseResult
parseStyleSheet( std::string_view text, const ParseOptions& options )
{
    std::vector< Rule > rules;
    std::vector< Keyframes > keyframes;
    std::vector< ParseError > errors;
    std::size_t declarationCount = 0;
    std::set< std::string > imported;
    parseInto( text, options, nullptr, 0, imported, rules, keyframes, errors, declarationCount );
    return { StyleSheet( std::move( rules ), std::move( keyframes ) ), std::move( errors ) };
}

namespace
{

void
parseInto( std::string_view text,
           const ParseOptions& options,
           const std::filesystem::path* baseDirectory,
           std::size_t depth,
           std::set< std::string >& imported,
           std::vector< Rule >& rules,
           std::vector< Keyframes >& keyframes,
           std::vector< ParseError >& errors,
           std::size_t& declarationCount )
{
    std::size_t offset = 0;

    if ( text.size() > options.maxInputSize )
    {
        addError( errors, text, 0, ParseErrorCode::InputTooLarge, "Style sheet is larger than the configured limit" );
        return;
    }

    const std::string sanitized = blankComments( text );
    text = sanitized;

    while ( true )
    {
        offset = skipSpaceAndComments( text, offset, errors );
        if ( offset >= text.size() )
        {
            break;
        }
        if ( rules.size() >= options.maxRules )
        {
            addError( errors,
                      text,
                      offset,
                      ParseErrorCode::TooManyRules,
                      "Style sheet has more rules than the configured limit" );
            break;
        }
        if ( text[ offset ] == '}' )
        {
            addError( errors, text, offset, ParseErrorCode::UnexpectedBrace, "Unexpected '}'" );
            ++offset;
            continue;
        }

        if ( text[ offset ] == '@' )
        {
            const bool isKeyframes
                = text.size() - offset >= 10 && lower( text.substr( offset, 10 ) ) == "@keyframes"
                  && ( offset + 10 >= text.size() || isSpace( text[ offset + 10 ] ) || text[ offset + 10 ] == '{' );
            if ( isKeyframes )
            {
                const std::size_t open = findTopLevel( text, offset, '{' );
                if ( open == kNpos )
                {
                    addError( errors, text, offset, ParseErrorCode::InvalidKeyframes, "Expected '{' after @keyframes" );
                    break;
                }
                const std::size_t close = findClosingBrace( text, open );
                if ( close == kNpos )
                {
                    addError( errors, text, offset, ParseErrorCode::InvalidKeyframes, "Unterminated @keyframes" );
                    break;
                }

                Keyframes frames;
                frames.name = std::string( trimmed( text.substr( offset + 10, open - offset - 10 ) ) );
                if ( frames.name.empty() )
                {
                    addError( errors, text, offset, ParseErrorCode::InvalidKeyframes, "@keyframes needs a name" );
                }

                std::size_t cursor = open + 1;
                while ( true )
                {
                    cursor = skipSpaceAndComments( text, cursor, errors );
                    if ( cursor >= close )
                    {
                        break;
                    }
                    const std::size_t stepOpen = findTopLevel( text, cursor, '{' );
                    if ( stepOpen == kNpos || stepOpen > close )
                    {
                        addError( errors, text, cursor, ParseErrorCode::InvalidKeyframes, "Expected '{' in @keyframes" );
                        break;
                    }
                    const std::size_t stepClose = findClosingBrace( text, stepOpen );
                    if ( stepClose == kNpos || stepClose > close )
                    {
                        addError( errors, text, stepOpen, ParseErrorCode::InvalidKeyframes, "Unterminated keyframe" );
                        break;
                    }

                    const std::string_view stepBody = text.substr( stepOpen + 1, stepClose - stepOpen - 1 );
                    for ( const Part& selectorPart :
                          splitTopLevel( text.substr( cursor, stepOpen - cursor ), cursor, ',' ) )
                    {
                        const auto stepOffset = parseKeyframeOffset( selectorPart.text );
                        if ( !stepOffset )
                        {
                            addError( errors, text, cursor, ParseErrorCode::InvalidKeyframes, "Invalid keyframe offset" );
                            continue;
                        }
                        KeyframeStep step;
                        step.offset = *stepOffset;
                        parseDeclarations( text,
                                           stepBody,
                                           stepOpen + 1,
                                           step.declarations,
                                           errors,
                                           declarationCount,
                                           options );
                        frames.steps.push_back( std::move( step ) );
                    }
                    cursor = stepClose + 1;
                }

                std::stable_sort( frames.steps.begin(),
                                  frames.steps.end(),
                                  []( const KeyframeStep& a, const KeyframeStep& b )
                                  { return a.offset < b.offset; } );
                keyframes.push_back( std::move( frames ) );
                offset = close + 1;
                continue;
            }

            const bool isMedia
                = text.size() - offset >= 6 && lower( text.substr( offset, 6 ) ) == "@media"
                  && ( offset + 6 >= text.size() || isSpace( text[ offset + 6 ] ) || text[ offset + 6 ] == '('
                       || text[ offset + 6 ] == '{' );
            if ( isMedia )
            {
                const std::size_t open = findTopLevel( text, offset, '{' );
                if ( open == kNpos )
                {
                    addError( errors, text, offset, ParseErrorCode::ExpectedBlock, "Expected '{' after @media" );
                    break;
                }
                const std::size_t close = findClosingBrace( text, open );
                if ( close == kNpos )
                {
                    addError( errors, text, open, ParseErrorCode::UnterminatedRule, "Unterminated @media" );
                    break;
                }

                const MediaCondition media = parseMediaPrelude( text.substr( offset + 6, open - offset - 6 ) );
                parseNestedRules(
                    text, open + 1, close, media, true, options, rules, errors, declarationCount );
                offset = close + 1;
                continue;
            }

            const bool isSupports
                = text.size() - offset >= 9 && lower( text.substr( offset, 9 ) ) == "@supports"
                  && ( offset + 9 >= text.size() || isSpace( text[ offset + 9 ] ) || text[ offset + 9 ] == '(' );
            if ( isSupports )
            {
                const std::size_t open = findTopLevel( text, offset, '{' );
                if ( open == kNpos )
                {
                    addError( errors, text, offset, ParseErrorCode::ExpectedBlock, "Expected '{' after @supports" );
                    break;
                }
                const std::size_t close = findClosingBrace( text, open );
                if ( close == kNpos )
                {
                    addError( errors, text, open, ParseErrorCode::UnterminatedRule, "Unterminated @supports" );
                    break;
                }

                SupportsParser supports( trimmed( text.substr( offset + 9, open - offset - 9 ) ) );
                parseNestedRules(
                    text, open + 1, close, MediaCondition { }, supports.matches(), options, rules, errors, declarationCount );
                offset = close + 1;
                continue;
            }

            const bool isImport
                = text.size() - offset >= 7 && lower( text.substr( offset, 7 ) ) == "@import"
                  && ( offset + 7 >= text.size() || isSpace( text[ offset + 7 ] ) || text[ offset + 7 ] == '"'
                       || text[ offset + 7 ] == '\'' );
            if ( isImport )
            {
                const std::size_t semicolon = findTopLevel( text, offset, ';' );
                if ( semicolon == kNpos )
                {
                    addError( errors, text, offset, ParseErrorCode::ImportFailed, "Expected ';' after @import" );
                    break;
                }
                const std::string target = parseImportTarget( text.substr( offset + 7, semicolon - offset - 7 ) );
                if ( target.empty() )
                {
                    addError( errors, text, offset, ParseErrorCode::ImportFailed, "@import needs a path" );
                }
                else if ( !baseDirectory )
                {
                    addError( errors,
                              text,
                              offset,
                              ParseErrorCode::ImportFailed,
                              "@import is only resolved by StyleSheet::parseFile" );
                }
                else if ( depth >= options.maxImportDepth )
                {
                    addError( errors,
                              text,
                              offset,
                              ParseErrorCode::ImportFailed,
                              "Import chain is deeper than the configured limit" );
                }
                else
                {
                    std::filesystem::path path( target );
                    if ( path.is_relative() )
                    {
                        path = *baseDirectory / path;
                    }
                    std::error_code error;
                    std::filesystem::path canonical = std::filesystem::weakly_canonical( path, error );
                    if ( error )
                    {
                        canonical = path.lexically_normal();
                    }
                    const std::string key = canonical.string();
                    if ( imported.contains( key ) )
                    {
                        addError( errors, text, offset, ParseErrorCode::ImportFailed, "Import cycle at " + key );
                    }
                    else
                    {
                        std::ifstream file( key, std::ios::binary );
                        if ( !file )
                        {
                            addError( errors,
                                      text,
                                      offset,
                                      ParseErrorCode::ImportFailed,
                                      "Cannot open imported style sheet " + key );
                        }
                        else
                        {
                            std::ostringstream buffer;
                            buffer << file.rdbuf();
                            const std::filesystem::path directory = canonical.parent_path();
                            imported.insert( key );
                            parseInto( buffer.str(),
                                       options,
                                       &directory,
                                       depth + 1,
                                       imported,
                                       rules,
                                       keyframes,
                                       errors,
                                       declarationCount );
                        }
                    }
                }
                offset = semicolon + 1;
                continue;
            }

            const std::size_t semicolon = findTopLevel( text, offset, ';' );
            const std::size_t open = findTopLevel( text, offset, '{' );
            if ( semicolon != kNpos && ( open == kNpos || semicolon < open ) )
            {
                addError( errors, text, offset, ParseErrorCode::UnsupportedAtRule, "At-rules are not supported" );
                offset = semicolon + 1;
                continue;
            }
            if ( open == kNpos )
            {
                addError( errors, text, offset, ParseErrorCode::UnsupportedAtRule, "At-rules are not supported" );
                break;
            }
            const std::size_t close = findClosingBrace( text, open );
            addError( errors, text, offset, ParseErrorCode::UnsupportedAtRule, "At-rules are not supported" );
            if ( close == kNpos )
            {
                break;
            }
            offset = close + 1;
            continue;
        }

        const std::size_t selectorOffset = offset;
        const std::size_t open = findTopLevel( text, offset, '{' );
        if ( open == kNpos )
        {
            addError( errors, text, offset, ParseErrorCode::ExpectedBlock, "Expected '{'" );
            break;
        }
        const std::size_t close = findClosingBrace( text, open );
        if ( close == kNpos )
        {
            addError( errors, text, open, ParseErrorCode::UnterminatedRule, "Unterminated rule" );
        }

        const std::string_view selectorText = text.substr( offset, open - offset );
        const std::string_view body
            = close == kNpos ? text.substr( open + 1 ) : text.substr( open + 1, close - open - 1 );
        const std::size_t bodyOffset = open + 1;
        offset = close == kNpos ? text.size() : close + 1;

        std::vector< Selector > selectors;
        for ( const Part& part : splitTopLevel( selectorText, selectorOffset, ',' ) )
        {
            const std::string_view candidate = trimmed( part.text );
            if ( candidate.empty() )
            {
                addError( errors, text, part.offset, ParseErrorCode::EmptySelector, "Empty selector" );
                continue;
            }
            const auto selector = Selector::parse( candidate );
            if ( !selector )
            {
                addError( errors, text, part.offset, ParseErrorCode::UnsupportedSelector, "Unsupported selector" );
                continue;
            }
            selectors.push_back( *selector );
        }
        if ( selectors.empty() )
        {
            if ( close == kNpos )
            {
                break;
            }
            continue;
        }

        std::vector< Declaration > declarations;
        parseDeclarations( text, body, bodyOffset, declarations, errors, declarationCount, options );

        if ( declarations.empty() )
        {
            if ( close == kNpos )
            {
                break;
            }
            continue;
        }

        Rule rule;
        rule.selectors = std::move( selectors );
        rule.declarations = std::move( declarations );
        rule.order = rules.size();
        rules.push_back( std::move( rule ) );

        if ( close == kNpos )
        {
            break;
        }
    }
}

}  // namespace

ParseResult
StyleSheet::parse( std::string_view text, const ParseOptions& options )
{
    return parseStyleSheet( text, options );
}

ParseResult
StyleSheet::parseFile( const std::string& path, const ParseOptions& options )
{
    ParseResult result;
    std::ifstream file( path, std::ios::binary );
    if ( !file )
    {
        ParseError error;
        error.code = ParseErrorCode::ImportFailed;
        error.message = "Cannot open style sheet " + path;
        result.errors.push_back( std::move( error ) );
        return result;
    }

    std::ostringstream buffer;
    buffer << file.rdbuf();

    std::error_code ec;
    std::filesystem::path canonical = std::filesystem::weakly_canonical( std::filesystem::path( path ), ec );
    if ( ec )
    {
        canonical = std::filesystem::path( path ).lexically_normal();
    }

    std::vector< Rule > rules;
    std::vector< Keyframes > keyframes;
    std::vector< ParseError > errors;
    std::size_t declarationCount = 0;
    std::set< std::string > imported { canonical.string() };

    const std::filesystem::path directory = canonical.parent_path();
    parseInto( buffer.str(), options, &directory, 1, imported, rules, keyframes, errors, declarationCount );

    return { StyleSheet( std::move( rules ), std::move( keyframes ) ), std::move( errors ) };
}

const Keyframes*
StyleSheet::keyframes( std::string_view name ) const
{
    for ( auto it = m_keyframes.rbegin(); it != m_keyframes.rend(); ++it )
    {
        if ( it->name == name )
        {
            return &*it;
        }
    }
    return nullptr;
}

}  // namespace Lingmo::render
