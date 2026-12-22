// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "registrycontent.h"

#include <cctype>

namespace Registry {
namespace {

bool isText(const std::vector<uint8_t>& contents)
{
    for (size_t i = 0; i < contents.size();) {
        const uint8_t first = contents[i];
        if (first == 0)
            return false;
        if (first <= 0x7f) {
            ++i;
            continue;
        }

        size_t length = 0;
        uint32_t codePoint = 0;
        uint32_t minimum = 0;
        if (first >= 0xc2 && first <= 0xdf) {
            length = 2;
            codePoint = first & 0x1f;
            minimum = 0x80;
        } else if (first >= 0xe0 && first <= 0xef) {
            length = 3;
            codePoint = first & 0x0f;
            minimum = 0x800;
        } else if (first >= 0xf0 && first <= 0xf4) {
            length = 4;
            codePoint = first & 0x07;
            minimum = 0x10000;
        } else {
            return false;
        }
        if (i + length > contents.size())
            return false;
        for (size_t j = 1; j < length; ++j) {
            const uint8_t next = contents[i + j];
            if ((next & 0xc0) != 0x80)
                return false;
            codePoint = (codePoint << 6) | (next & 0x3f);
        }
        if (codePoint < minimum || codePoint > 0x10ffff
            || (codePoint >= 0xd800 && codePoint <= 0xdfff))
            return false;
        i += length;
    }
    return true;
}

int hexDigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

} // namespace

EditorText formatForEditor(const std::vector<uint8_t>& contents)
{
    if (isText(contents)) {
        const std::string text = contents.empty()
                                     ? std::string()
                                     : std::string(reinterpret_cast<const char*>(contents.data()), contents.size());
        return {text, false};
    }

    static constexpr char digits[] = "0123456789abcdef";
    std::string text;
    text.reserve(contents.size() * 3);
    for (size_t i = 0; i < contents.size(); ++i) {
        if (i % 16 == 0 && i != 0)
            text.push_back('\n');
        else if (i % 16 != 0)
            text.push_back(' ');
        text.push_back(digits[contents[i] >> 4]);
        text.push_back(digits[contents[i] & 0x0f]);
    }
    return {std::move(text), true};
}

std::optional<std::vector<uint8_t>> parseEditorText(std::string_view text, bool hexadecimal)
{
    if (!hexadecimal)
        return std::vector<uint8_t>(text.begin(), text.end());

    std::vector<uint8_t> contents;
    contents.reserve(text.size() / 3);
    int highNibble = -1;
    for (const char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)))
            continue;
        const int digit = hexDigit(c);
        if (digit < 0)
            return std::nullopt;
        if (highNibble < 0)
            highNibble = digit;
        else {
            contents.push_back(static_cast<uint8_t>((highNibble << 4) | digit));
            highNibble = -1;
        }
    }
    if (highNibble >= 0)
        return std::nullopt;
    return contents;
}

} // namespace Registry
