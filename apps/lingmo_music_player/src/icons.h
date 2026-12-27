// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The player's own single-colour glyphs, registered into the toolkit at
// startup so Icon, RoundImageButton, menus and the sidebar all draw them
// tinted like the built-in ones.

#pragma once

namespace music {
namespace icons {

// Registers every glyph the player uses; call once after Application exists.
void registerAll();

} // namespace icons
} // namespace music
