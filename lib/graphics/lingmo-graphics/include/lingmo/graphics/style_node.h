// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Lingmo::render
{

// The part of a widget the style engine can see. An adapter fills this in for
// each widget; the engine never depends on a toolkit's own view type.
struct StyleNode
{
    std::string type;
    std::string id;
    std::vector< std::string > classes;
    std::set< std::string > states;
    std::map< std::string, std::string > attributes;
    const StyleNode* parent = nullptr;
    const StyleNode* previous_sibling = nullptr;

    bool hasClass( std::string_view name ) const;
    bool hasState( std::string_view name ) const;
    bool hasAttribute( std::string_view name ) const;

    // A node matching :root. Add the "dark" class for the dark variant.
    static StyleNode root( bool dark = false );
};

}  // namespace Lingmo::render
