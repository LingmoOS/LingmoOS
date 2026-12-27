// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Validates theme files: exits non-zero when a sheet has errors.

#include <iostream>
#include <string>

#include "lingmo/graphics/style_sheet.h"

namespace render = Lingmo::render;

namespace
{

const char*
codeName( render::ParseErrorCode::Value code )
{
    switch ( code )
    {
    case render::ParseErrorCode::None:
        return "none";
    case render::ParseErrorCode::InputTooLarge:
        return "input-too-large";
    case render::ParseErrorCode::TooManyRules:
        return "too-many-rules";
    case render::ParseErrorCode::TooManyDeclarations:
        return "too-many-declarations";
    case render::ParseErrorCode::UnterminatedComment:
        return "unterminated-comment";
    case render::ParseErrorCode::UnterminatedRule:
        return "unterminated-rule";
    case render::ParseErrorCode::ExpectedBlock:
        return "expected-block";
    case render::ParseErrorCode::UnsupportedAtRule:
        return "unsupported-at-rule";
    case render::ParseErrorCode::UnexpectedBrace:
        return "unexpected-brace";
    case render::ParseErrorCode::EmptySelector:
        return "empty-selector";
    case render::ParseErrorCode::UnsupportedSelector:
        return "unsupported-selector";
    case render::ParseErrorCode::InvalidDeclaration:
        return "invalid-declaration";
    case render::ParseErrorCode::InvalidProperty:
        return "invalid-property";
    case render::ParseErrorCode::EmptyValue:
        return "empty-value";
    case render::ParseErrorCode::ImportFailed:
        return "import-failed";
    }
    return "unknown";
}

}  // namespace

int
main( int argc, char** argv )
{
    if ( argc < 2 )
    {
        std::cerr << "Usage: lingmo-graphics-validate <theme.css>...\n";
        return 2;
    }

    bool failed = false;
    for ( int i = 1; i < argc; ++i )
    {
        const std::string path = argv[ i ];
        const render::ParseResult parsed = render::StyleSheet::parseFile( path );
        for ( const render::ParseError& error : parsed.errors )
        {
            std::cerr << path << ":" << error.line << ":" << error.column << ": [" << codeName( error.code ) << "] "
                      << error.message << "\n";
        }
        if ( !parsed.ok() )
        {
            failed = true;
            continue;
        }
        std::size_t declarations = 0;
        for ( const render::Rule& rule : parsed.sheet.rules() )
        {
            declarations += rule.declarations.size();
        }
        std::cout << path << ": " << parsed.sheet.rules().size() << " rule(s), " << declarations << " declaration(s)\n";
    }
    return failed ? 1 : 0;
}
