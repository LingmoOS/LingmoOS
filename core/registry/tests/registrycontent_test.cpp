// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "registrycontent.h"

using namespace Registry;

TEST(RegistryContent, KeepsUtf8TextAndLineEndings)
{
    const std::vector<uint8_t> bytes{'a', '\r', '\n', 0xe4, 0xb8, 0xad};
    const EditorText formatted = formatForEditor(bytes);
    ASSERT_FALSE(formatted.hexadecimal);
    EXPECT_EQ(formatted.text, std::string("a\r\n中"));
    EXPECT_EQ(parseEditorText(formatted.text, false), bytes);
}

TEST(RegistryContent, FormatsAndParsesArbitraryBytes)
{
    const std::vector<uint8_t> bytes{0x00, 0x01, 0x7f, 0x80, 0xff, '\n'};
    const EditorText formatted = formatForEditor(bytes);
    ASSERT_TRUE(formatted.hexadecimal);
    EXPECT_EQ(parseEditorText(formatted.text, true), bytes);
}

TEST(RegistryContent, RejectsInvalidHexadecimalContent)
{
    EXPECT_FALSE(parseEditorText("f", true));
    EXPECT_FALSE(parseEditorText("0g", true));
    EXPECT_EQ(parseEditorText("00\n ff\t10", true), (std::vector<uint8_t>{0, 0xff, 0x10}));
}
