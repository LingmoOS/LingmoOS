// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lingmo/graphics/computed_style.h"
#include "lingmo/graphics/style_node.h"
#include "lingmo/graphics/style_sheet.h"

namespace Lingmo::render
{

// A keyframe offset with the typed properties it declares, variables resolved.
struct ResolvedKeyframeStep
{
    double offset = 0;
    ComputedStyle style;
};

// Resolves rules for nodes below one root. Theme variables come from rules
// matching the root node (:root and :root.dark).
class StyleResolver
{
public:
    StyleResolver( const StyleSheet& sheet,
                   const StyleNode& root,
                   bool reduced_motion = false,
                   std::map< std::string, std::string > overrides = {} );

    ComputedStyle compute( const StyleNode& node ) const;

    std::optional< std::string > variable( std::string_view name ) const;
    const std::map< std::string, std::string >& variables() const { return m_variables; }
    bool reducedMotion() const { return m_reduced_motion; }

    // The typed properties of one @keyframes rule, with variables substituted.
    std::vector< ResolvedKeyframeStep > resolveKeyframes(
        std::string_view name, const std::map< std::string, std::string >& variables ) const;

private:
    const StyleSheet* m_sheet = nullptr;
    bool m_dark = false;
    bool m_reduced_motion = false;
    std::map< std::string, std::string > m_variables;
    // Host-provided variables (for example the system accent) that win over
    // the sheet's own :root declarations.
    std::map< std::string, std::string > m_overrides;
};

}  // namespace Lingmo::render
