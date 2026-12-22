// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Registry {

struct EditorText
{
    std::string text;
    bool hexadecimal = false;
};

EditorText formatForEditor(const std::vector<uint8_t>& contents);
std::optional<std::vector<uint8_t>> parseEditorText(std::string_view text, bool hexadecimal);

} // namespace Registry
