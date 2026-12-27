// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace Lingmo::render
{

// Parses a plain decimal number, rejecting trailing garbage.
std::optional< double > parseNumber( std::string_view text );

// Parses a font weight written as a number or as a keyword.
std::optional< int > parseFontWeight( std::string_view text );

// Removes one pair of single or double quotes from a value.
std::string unquote( std::string_view text );

}  // namespace Lingmo::render
