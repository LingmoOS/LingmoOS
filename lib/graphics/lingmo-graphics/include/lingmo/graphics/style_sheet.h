// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lingmo/graphics/selector.h"

namespace Lingmo::render
{

struct Declaration
{
    std::string property;
    std::string value;
};

// The media features the engine evaluates. Unsupported queries set `never`, so
// their rules are parsed but never match.
struct MediaCondition
{
    bool never = false;
    std::optional< bool > dark;
    std::optional< bool > reduced_motion;

    bool matches( bool is_dark, bool is_reduced_motion ) const
    {
        if ( never )
        {
            return false;
        }
        if ( dark && *dark != is_dark )
        {
            return false;
        }
        if ( reduced_motion && *reduced_motion != is_reduced_motion )
        {
            return false;
        }
        return true;
    }
};

struct Rule
{
    std::vector< Selector > selectors;
    std::vector< Declaration > declarations;
    MediaCondition media;
    // False when the rule sits inside an @supports block the engine cannot
    // satisfy; such rules are parsed but never applied.
    bool supported = true;
    std::size_t order = 0;
};

// One offset of an @keyframes rule: `from`, `to` or a percentage.
struct KeyframeStep
{
    double offset = 0;
    std::vector< Declaration > declarations;
};

struct Keyframes
{
    std::string name;
    std::vector< KeyframeStep > steps;
};

struct ParseErrorCode
{
    enum Value
    {
        None,
        InputTooLarge,
        TooManyRules,
        TooManyDeclarations,
        UnterminatedComment,
        UnterminatedRule,
        ExpectedBlock,
        UnsupportedAtRule,
        UnexpectedBrace,
        EmptySelector,
        UnsupportedSelector,
        InvalidDeclaration,
        InvalidProperty,
        EmptyValue,
        InvalidKeyframes,
        ImportFailed,
    };
};

struct ParseError
{
    ParseErrorCode::Value code = ParseErrorCode::None;
    std::size_t line = 1;
    std::size_t column = 1;
    std::string message;
};

struct ParseOptions
{
    // Guards against pathological input in a theme file.
    std::size_t maxInputSize = 4 * 1024 * 1024;
    std::size_t maxRules = 20000;
    std::size_t maxDeclarations = 65536;
    // How deep @import chains may nest; cycles are reported as errors.
    std::size_t maxImportDepth = 16;
};

struct ParseResult;

// A parsed style sheet. Parsing never throws on malformed input: it reports
// errors and keeps the rules it could understand.
class StyleSheet
{
public:
    StyleSheet() = default;

    static ParseResult parse( std::string_view text, const ParseOptions& options = { } );

    // Like parse(), but resolves @import rules relative to the file's folder.
    // Imports inside plain parse() calls are reported and skipped.
    static ParseResult parseFile( const std::string& path, const ParseOptions& options = { } );

    const std::vector< Rule >& rules() const { return m_rules; }
    const std::vector< Keyframes >& keyframes() const { return m_keyframes; }
    // The last @keyframes rule with this name, as in CSS.
    const Keyframes* keyframes( std::string_view name ) const;
    bool empty() const { return m_rules.empty(); }

private:
    explicit StyleSheet( std::vector< Rule > rules, std::vector< Keyframes > keyframes = { } )
        : m_rules( std::move( rules ) )
        , m_keyframes( std::move( keyframes ) )
    {
    }

    std::vector< Rule > m_rules;
    std::vector< Keyframes > m_keyframes;

    friend ParseResult parseStyleSheet( std::string_view text, const ParseOptions& options );
};

struct ParseResult
{
    StyleSheet sheet;
    std::vector< ParseError > errors;

    bool ok() const { return errors.empty(); }
};

}  // namespace Lingmo::render
