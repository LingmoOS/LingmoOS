// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <gtest/gtest.h>

#include "base/file.h"
#include "core/look.h"

using namespace Lingmo;

namespace {

class LookTest : public testing::Test
{
protected:
    void write(const std::string &text)
    {
        ASSERT_TRUE(base::file::writeAtomically(m_path, text));
    }

    base::file::TemporaryDirectory m_directory {"/tmp", "lingmo-look"};
    std::string m_path = m_directory.path() + "/look.json";
};

TEST_F(LookTest, MissingFileIsTheBuiltInLook)
{
    const Look look = readLookFile(m_path);
    EXPECT_EQ(look, Look {});
    EXPECT_FALSE(look.style.controlCenter.radius);
    EXPECT_FALSE(look.style.dock.radius);
}

TEST_F(LookTest, ReadsTheWholePack)
{
    write(R"({
        "dock": {
            "radius": 0.2,
            "shadow": 0.5,
            "material": {"blur": [1, 2, 3], "rim": 0.4, "tint_light": "#11223344"}
        },
        "controlcenter": {
            "radius": 24,
            "modules": "separate",
            "appearance": "dark",
            "module": {"blur": 3},
            "module_radius": 18,
            "details": "from_module",
            "knob": "lens",
            "module_on": "white",
            "icons": "pack",
            "presence": {
                "open": {"stiffness": 20, "duration": 300},
                "close": {"stiffness": 30, "duration": 200},
                "lens": 2,
                "swell": 0.1
            },
            "colors_light": {"ink": "#ff000080"}
        },
        "osd": {"shadow": 0.7, "position": "bar_item"}
    })");
    const Look look = readLookFile(m_path);
    const ShellStyle &style = look.style;

    ASSERT_TRUE(style.dock.radius.has_value());
    EXPECT_EQ(*style.dock.radius, 0.2);
    ASSERT_TRUE(style.dock.shadow.has_value());
    EXPECT_EQ(*style.dock.shadow, 0.5);
    ASSERT_TRUE(style.dock.material.blur.has_value());
    EXPECT_EQ(style.dock.material.blur->clear, 1);
    EXPECT_EQ(style.dock.material.blur->tinted, 3);
    ASSERT_TRUE(style.dock.material.rim.has_value());
    EXPECT_EQ(*style.dock.material.rim, 0.4);
    ASSERT_TRUE(style.dock.material.tintLight.has_value());
    EXPECT_EQ((*style.dock.material.tintLight)[0].alpha, 0x44 / 255.0);

    ASSERT_TRUE(style.controlCenter.radius.has_value());
    EXPECT_EQ(*style.controlCenter.radius, 24);
    EXPECT_EQ(style.controlCenter.modules, ModulesStyle::Separate);
    EXPECT_EQ(style.controlCenter.appearance, PanelAppearance::Dark);
    ASSERT_TRUE(style.controlCenter.module.blur.has_value());
    EXPECT_EQ(*style.controlCenter.module.blur, 3);
    ASSERT_TRUE(style.controlCenter.moduleRadius.has_value());
    EXPECT_EQ(*style.controlCenter.moduleRadius, 18);
    EXPECT_EQ(style.controlCenter.details, DetailsStyle::FromModule);
    EXPECT_EQ(style.controlCenter.knob, KnobStyle::Lens);
    EXPECT_EQ(style.controlCenter.moduleOn, ModuleOnStyle::White);
    EXPECT_EQ(style.controlCenter.iconsDirectory, m_directory.path() + "/icons");
    ASSERT_TRUE(style.controlCenter.presence.has_value());
    EXPECT_EQ(style.controlCenter.presence->open.stiffness, 20);
    EXPECT_EQ(style.controlCenter.presence->open.duration, 300);
    EXPECT_EQ(style.controlCenter.presence->lens, 2);
    EXPECT_EQ(style.controlCenter.presence->swell, 0.1);
    ASSERT_TRUE(style.controlCenter.colorsLight.ink.has_value());
    EXPECT_EQ(style.controlCenter.colorsLight.ink->red, 1);
    EXPECT_EQ(style.controlCenter.colorsLight.ink->alpha, 0x80 / 255.0);

    EXPECT_EQ(style.osd.shadow.value_or(0), 0.7);
    EXPECT_EQ(style.osd.position, OsdPosition::BarItem);
}

TEST_F(LookTest, OutOfRangeValuesKeepTheBuiltInLook)
{
    write(R"({
        "dock": {"radius": 99, "material": {"blur": 9}},
        "controlcenter": {"radius": 3, "appearance": "chartreuse"},
        "osd": {"position": "somewhere"}
    })");
    const Look look = readLookFile(m_path);
    EXPECT_FALSE(look.style.dock.radius);
    EXPECT_FALSE(look.style.dock.material.blur);
    EXPECT_FALSE(look.style.controlCenter.radius);
    EXPECT_EQ(look.style.controlCenter.appearance, PanelAppearance::Follow);
    EXPECT_EQ(look.style.osd.position, OsdPosition::Top);
}

TEST_F(LookTest, InvalidJsonAndIdAreTheBuiltInLook)
{
    write("{ not json");
    EXPECT_EQ(readLookFile(m_path), Look {});
    EXPECT_EQ(readLook("../etc"), Look {});
    EXPECT_EQ(readLook(""), Look {});
}

} // namespace
