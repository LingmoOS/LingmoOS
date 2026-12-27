// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Installing a font for the current user: copy the file into the user's font
// directory and refresh fontconfig. A user install needs no privileges; it is
// what the viewer's "Install" button and the file manager's preview do.

#pragma once

#include <optional>
#include <string>

namespace font {

enum class InstallResult {
    Installed,
    AlreadyInstalled, // a byte-identical file is already there
    Failed,
};

// Installs the font at `path` for the current user. The file is checked to be
// a readable font, copied atomically into ~/.local/share/fonts (created if
// absent) and fontconfig is refreshed. A different font with an existing file
// name is installed beside it under a free name. Returns the outcome and, on
// failure, a message.
InstallResult installForUser(const std::string& path, std::string* error = nullptr);

// Removes a font installed for the current user. Refuses paths outside the
// user font directory, so a system font can never be deleted by mistake.
bool removeUserFont(const std::string& path, std::string* error = nullptr);

// The user font directory, as the copy destination: ~/.local/share/fonts.
std::string userFontDirectory();

} // namespace font
