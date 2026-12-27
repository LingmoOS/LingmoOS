// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lingmo/graphics/length.h"

#include <cctype>
#include <string>

#include "lingmo/graphics/value.h"

namespace Lingmo::render
{

namespace
{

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

struct CalcValue
{
    double value = 0;
    Length::Unit unit = Length::Unit::None;
};

// Evaluates the subset of calc() that can be reduced to one length: +, -, *,
// /, parentheses, numbers and px/%/em/rem terms with matching units.
class CalcParser
{
public:
    explicit CalcParser( std::string_view text )
        : m_text( text )
    {
    }

    std::optional< CalcValue > parse()
    {
        const auto value = expression();
        skipSpace();
        if ( !value || m_pos != m_text.size() || value->unit == Length::Unit::None )
        {
            return std::nullopt;
        }
        return value;
    }

private:
    void skipSpace()
    {
        while ( m_pos < m_text.size() && std::isspace( static_cast< unsigned char >( m_text[ m_pos ] ) ) )
        {
            ++m_pos;
        }
    }

    std::optional< CalcValue > expression()
    {
        auto left = term();
        if ( !left )
        {
            return std::nullopt;
        }
        while ( true )
        {
            skipSpace();
            if ( m_pos >= m_text.size() || ( m_text[ m_pos ] != '+' && m_text[ m_pos ] != '-' ) )
            {
                return left;
            }
            const char op = m_text[ m_pos++ ];
            const auto right = term();
            if ( !right )
            {
                return std::nullopt;
            }
            if ( left->unit != right->unit && left->unit != Length::Unit::None && right->unit != Length::Unit::None )
            {
                return std::nullopt;
            }
            left->value += ( op == '+' ? right->value : -right->value );
            if ( left->unit == Length::Unit::None )
            {
                left->unit = right->unit;
            }
        }
    }

    std::optional< CalcValue > term()
    {
        auto left = factor();
        if ( !left )
        {
            return std::nullopt;
        }
        while ( true )
        {
            skipSpace();
            if ( m_pos >= m_text.size() || ( m_text[ m_pos ] != '*' && m_text[ m_pos ] != '/' ) )
            {
                return left;
            }
            const char op = m_text[ m_pos++ ];
            const auto right = factor();
            if ( !right )
            {
                return std::nullopt;
            }
            if ( op == '*' )
            {
                if ( left->unit != Length::Unit::None && right->unit != Length::Unit::None )
                {
                    return std::nullopt;
                }
                left->value *= right->value;
                if ( left->unit == Length::Unit::None )
                {
                    left->unit = right->unit;
                }
            }
            else
            {
                if ( right->unit != Length::Unit::None || right->value == 0 )
                {
                    return std::nullopt;
                }
                left->value /= right->value;
            }
        }
    }

    std::optional< CalcValue > factor()
    {
        skipSpace();
        if ( m_pos >= m_text.size() )
        {
            return std::nullopt;
        }

        if ( m_text[ m_pos ] == '(' )
        {
            ++m_pos;
            auto value = expression();
            skipSpace();
            if ( !value || m_pos >= m_text.size() || m_text[ m_pos ] != ')' )
            {
                return std::nullopt;
            }
            ++m_pos;
            return value;
        }

        if ( m_text[ m_pos ] == '+' || m_text[ m_pos ] == '-' )
        {
            const bool negative = m_text[ m_pos ] == '-';
            ++m_pos;
            auto value = factor();
            if ( !value )
            {
                return std::nullopt;
            }
            if ( negative )
            {
                value->value = -value->value;
            }
            return value;
        }

        const std::size_t start = m_pos;
        bool digits = false;
        while ( m_pos < m_text.size()
                && ( std::isdigit( static_cast< unsigned char >( m_text[ m_pos ] ) ) || m_text[ m_pos ] == '.' ) )
        {
            digits = true;
            ++m_pos;
        }
        if ( m_pos < m_text.size() && ( m_text[ m_pos ] == 'e' || m_text[ m_pos ] == 'E' ) )
        {
            std::size_t lookahead = m_pos + 1;
            if ( lookahead < m_text.size() && ( m_text[ lookahead ] == '+' || m_text[ lookahead ] == '-' ) )
            {
                ++lookahead;
            }
            if ( lookahead < m_text.size() && std::isdigit( static_cast< unsigned char >( m_text[ lookahead ] ) ) )
            {
                m_pos = lookahead;
                while ( m_pos < m_text.size() && std::isdigit( static_cast< unsigned char >( m_text[ m_pos ] ) ) )
                {
                    ++m_pos;
                }
            }
        }
        if ( !digits )
        {
            return std::nullopt;
        }
        const auto number = parseNumber( m_text.substr( start, m_pos - start ) );
        if ( !number )
        {
            return std::nullopt;
        }

        CalcValue value;
        value.value = *number;
        if ( m_text.substr( m_pos ).starts_with( "rem" ) )
        {
            value.unit = Length::Unit::Rem;
            m_pos += 3;
        }
        else if ( m_text.substr( m_pos ).starts_with( "em" ) )
        {
            value.unit = Length::Unit::Em;
            m_pos += 2;
        }
        else if ( m_text.substr( m_pos ).starts_with( "px" ) )
        {
            value.unit = Length::Unit::Pixels;
            m_pos += 2;
        }
        else if ( m_text.substr( m_pos ).starts_with( "%" ) )
        {
            value.unit = Length::Unit::Percent;
            m_pos += 1;
        }
        return value;
    }

    std::string_view m_text;
    std::size_t m_pos = 0;
};

}  // namespace

std::optional< Length >
Length::parse( std::string_view text )
{
    text = trimmed( text );
    if ( text.empty() )
    {
        return std::nullopt;
    }

    if ( text.size() > 6 && text.starts_with( "calc(" ) && text.back() == ')' )
    {
        CalcParser parser( text.substr( 5, text.size() - 6 ) );
        const auto value = parser.parse();
        if ( !value )
        {
            return std::nullopt;
        }
        Length length;
        length.value = value->value;
        length.unit = value->unit;
        return length;
    }

    Length length;
    if ( text.ends_with( "px" ) )
    {
        length.unit = Unit::Pixels;
        text.remove_suffix( 2 );
    }
    else if ( text.ends_with( "%" ) )
    {
        length.unit = Unit::Percent;
        text.remove_suffix( 1 );
    }
    else if ( text.ends_with( "rem" ) )
    {
        length.unit = Unit::Rem;
        text.remove_suffix( 3 );
    }
    else if ( text.ends_with( "em" ) )
    {
        length.unit = Unit::Em;
        text.remove_suffix( 2 );
    }

    const auto number = parseNumber( trimmed( text ) );
    if ( !number )
    {
        return std::nullopt;
    }
    length.value = *number;
    return length;
}

double
Length::resolve( double basis, double fontSize ) const
{
    switch ( unit )
    {
    case Unit::Percent:
        return basis * value / 100.0;
    case Unit::Em:
    case Unit::Rem:
        return fontSize * value;
    case Unit::None:
    case Unit::Pixels:
        break;
    }
    return value;
}

}  // namespace Lingmo::render
