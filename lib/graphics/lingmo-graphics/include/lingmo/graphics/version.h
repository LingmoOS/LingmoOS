// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// The ABI follows the major version. Minor releases only add API.
#define LINGMO_GRAPHICS_VERSION_MAJOR 0
#define LINGMO_GRAPHICS_VERSION_MINOR 4
#define LINGMO_GRAPHICS_VERSION_PATCH 1
#define LINGMO_GRAPHICS_VERSION_STRING "0.4.1"

namespace Lingmo::render
{

inline constexpr const char* versionString = LINGMO_GRAPHICS_VERSION_STRING;

}  // namespace Lingmo::render
