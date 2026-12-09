// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/accessibility.h"

#include "ui/button.h"
#include "ui/check_box.h"
#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/view.h"

#include <gtest/gtest.h>
#include <string>

using namespace Lingmo::ui;

TEST(Accessibility, RolesAndNamesComeFromTheControls)
{
    View root;
    auto* install = root.addChild<Button>("Install");
    auto* description = root.addChild<Label>("A sample application");
    auto* verify = root.addChild<CheckBox>("Verify the written data");
    auto* screenshot = root.addChild<ImageView>();

    EXPECT_EQ(accessibleRole(*install), AccessibleRole::Button);
    EXPECT_EQ(accessibleName(*install), "Install");
    EXPECT_EQ(accessibleRole(*description), AccessibleRole::Label);
    EXPECT_EQ(accessibleName(*description), "A sample application");
    EXPECT_EQ(accessibleRole(*verify), AccessibleRole::CheckBox);
    EXPECT_EQ(accessibleName(*verify), "Verify the written data");
    EXPECT_EQ(accessibleRole(*screenshot), AccessibleRole::Image);

    // A control without text carries an explicit name instead.
    screenshot->setAccessibleName("Screenshot 1");
    EXPECT_EQ(accessibleName(*screenshot), "Screenshot 1");
    screenshot->setAccessibleDescription("The first screenshot of the application");
    EXPECT_EQ(screenshot->accessibleDescription(), "The first screenshot of the application");
}

TEST(Accessibility, TreeReportsStateAndFoldsButtonLabels)
{
    View root;
    root.setGeometry({0, 0, 400, 300});
    auto* install = root.addChild<Button>("Install");
    install->setName("install");
    install->setGeometry({10, 20, 120, 32});
    auto* verify = root.addChild<CheckBox>("Verify the written data");
    verify->setGeometry({10, 60, 220, 24});
    verify->setChecked(true);
    auto* hidden = root.addChild<Button>("Hidden");
    hidden->setVisible(false);

    const std::string tree = accessibilityTree(root);
    EXPECT_NE(tree.find("\"role\":\"push button\""), std::string::npos);
    EXPECT_NE(tree.find("\"name\":\"Install\""), std::string::npos);
    EXPECT_NE(tree.find("\"role\":\"check box\""), std::string::npos);
    EXPECT_NE(tree.find("\"checked\":true"), std::string::npos);
    EXPECT_NE(tree.find("\"bounds\":[10.00,20.00,120.00,32.00]"), std::string::npos);
    EXPECT_NE(tree.find("\"focused\":"), std::string::npos);
    EXPECT_NE(tree.find("\"enabled\":true"), std::string::npos);
    // The hidden control is left out.
    EXPECT_EQ(tree.find("\"name\":\"Hidden\""), std::string::npos);
    // The button's own label is folded into it, so the name appears once.
    const std::string needle = "\"name\":\"Install\"";
    EXPECT_EQ(tree.find(needle), tree.rfind(needle));
}

TEST(Accessibility, DisabledControlsAreReportedDisabled)
{
    View root;
    auto* install = root.addChild<Button>("Install");
    install->setEnabled(false);
    const std::string tree = accessibilityTree(root);
    EXPECT_NE(tree.find("\"enabled\":false"), std::string::npos);
}

TEST(Accessibility, RolesMapToTheAtSpiIds)
{
    View root;
    auto* install = root.addChild<Button>("Install");
    auto* verify = root.addChild<CheckBox>("Verify");
    auto* screenshot = root.addChild<ImageView>();
    EXPECT_EQ(atspiRole(accessibleRole(*install)), 43);   // ATSPI_ROLE_BUTTON
    EXPECT_EQ(atspiRole(accessibleRole(*verify)), 7);     // ATSPI_ROLE_CHECK_BOX
    EXPECT_EQ(atspiRole(accessibleRole(*screenshot)), 27); // ATSPI_ROLE_IMAGE
    EXPECT_EQ(atspiRole(AccessibleRole::Switch), 130);    // ATSPI_ROLE_SWITCH
    EXPECT_EQ(atspiRole(AccessibleRole::Unknown), 67);    // ATSPI_ROLE_UNKNOWN
}

TEST(Accessibility, StateBitsMatchAtSpi)
{
    View root;
    auto* verify = root.addChild<CheckBox>("Verify the written data");
    verify->setChecked(true);
    const AccessibleStates states = atspiStates(*verify);
    EXPECT_TRUE(states.first & (1u << 8));  // ENABLED
    EXPECT_TRUE(states.first & (1u << 24)); // SENSITIVE
    EXPECT_TRUE(states.first & (1u << 4));  // CHECKED
    EXPECT_TRUE(states.first & (1u << 30)); // VISIBLE

    auto* disabled = root.addChild<Button>("Disabled");
    disabled->setEnabled(false);
    const AccessibleStates off = atspiStates(*disabled);
    EXPECT_FALSE(off.first & (1u << 8));   // ENABLED
    EXPECT_FALSE(off.first & (1u << 24));  // SENSITIVE
}
