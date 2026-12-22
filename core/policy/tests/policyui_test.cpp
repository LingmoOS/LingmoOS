// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <iostream>
#include <string>

#include "policywindow.h"
#include "ui/application.h"

using namespace Lingmo::ui;
using namespace PolicyUI;

namespace {

View *findNamed(View *root, const std::string &name)
{
    if (root->name() == name)
        return root;
    for (const auto &child : root->children()) {
        if (View *found = findNamed(child.get(), name))
            return found;
    }
    return nullptr;
}

} // namespace

TEST(PolicyWindow, DisplaysNavigationAndContentAtMinimumWidth)
{
    int argc = 1;
    char name[] = "lingmo-policy-ui-tests";
    char *argv[] = {name, nullptr};
    Application app(argc, argv, Application::Platform::Headless);
    app.setApplicationId("lingmo-policy-test");

    PolicyWindow window;
    window.window().resize({780, 560});
    window.show();
    window.window().grab();

    const std::string layout = window.window().layoutDump();
    EXPECT_NE(layout.find("\"policy:nav:computer\""), std::string::npos);
    EXPECT_NE(layout.find("\"policy:nav:user\""), std::string::npos);
    EXPECT_NE(layout.find("\"policy:nav:gpos\""), std::string::npos);
    EXPECT_NE(layout.find("\"policy:nav:features\""), std::string::npos);
    EXPECT_NE(layout.find("\"policy:nav:report\""), std::string::npos);
    EXPECT_NE(layout.find("\"policy:local-menu\""), std::string::npos);
    EXPECT_NE(layout.find("\"policy:sidebar\""), std::string::npos);
    EXPECT_NE(layout.find("\"policy:body\""), std::string::npos);
    EXPECT_NE(layout.find("\"policy:status\""), std::string::npos);

    View *computer = findNamed(window.window().contentView(), "policy:nav:computer");
    View *report = findNamed(window.window().contentView(), "policy:nav:report");
    ASSERT_NE(computer, nullptr);
    ASSERT_NE(report, nullptr);
    const PointF computerBottom = computer->mapToWindow(
            {computer->geometry().width, computer->geometry().height});
    const PointF reportTop = report->mapToWindow({});
    EXPECT_LE(computerBottom.y, reportTop.y);
    EXPECT_LE(report->mapToWindow({report->geometry().width, report->geometry().height}).x,
              window.window().contentView()->geometry().width);
}
