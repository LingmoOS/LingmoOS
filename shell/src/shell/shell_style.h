// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef LINGMO_SHELL_SHELL_STYLE_H_
#define LINGMO_SHELL_SHELL_STYLE_H_

#include <cstdint>

#include "core/look.h"
#include "render/glass.h"

namespace Lingmo::Shell {

enum class ShellComponent {
    DockTooltip,
    MenubarPanel,
    ControlCenter,
    Osd,
};

// The active look's styles; the shell sets them from its theme.
const ShellStyle &shellStyle();
void setShellStyle(const ShellStyle &style);
// Counts the styles set, for caches of what a style decides.
uint64_t shellStyleGeneration();

// Under Reduce Transparency the look's materials are left aside and the
// built-in glass stays. Set from the shell's theme follower.
void setReduceTransparency(bool reduce);
bool reduceTransparency();

// The look's material over a component's built-in glass, where it sets a
// value; under Reduce Transparency the built-in glass stays.
render::GlassParams componentGlass(ShellComponent component, const render::GlassParams &builtIn, bool dark);
// A separate Control Center module's glass: the look's module material over
// the Control Center's own.
render::GlassParams moduleGlass(const render::GlassParams &builtIn, bool dark);
// The media module's: the look's media material over that.
render::GlassParams mediaGlass(const render::GlassParams &builtIn, bool dark);
double componentRadius(ShellComponent component, double builtIn);

} // namespace Lingmo::Shell

#endif // LINGMO_SHELL_SHELL_STYLE_H_
