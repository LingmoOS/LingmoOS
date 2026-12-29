// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Lingmo::Accounts {

// The pictures every account can pick from, sorted by file name.
std::vector<std::string> presetPictures(const std::string& directory = "/usr/share/lingmo/avatars");

// One of the presets at random, empty when none is installed.
std::string randomPresetPicture(const std::string& directory = "/usr/share/lingmo/avatars");

// The colour, as 0xRRGGBB, an account without a picture shows: chosen from a
// small palette by the user name, so every surface shows the same one.
uint32_t pictureColor(const std::string& userName);

} // namespace Lingmo::Accounts
