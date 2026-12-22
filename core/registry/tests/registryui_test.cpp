// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include <iostream>
#include <string>

#include "registrywindow.h"
#include "ui/application.h"

using namespace Lingmo::ui;
using namespace Registry;

namespace {

View* findNamed(View* root, const std::string& name)
{
    if (root->name() == name)
        return root;
    for (const auto& child : root->children()) {
        if (View* found = findNamed(child.get(), name))
            return found;
    }
    return nullptr;
}

} // namespace

TEST(RegistryWindow, DisplaysFileBrowserAndEditorAtMinimumWidth)
{
    int argc = 1;
    char name[] = "lingmo-registry-ui-tests";
    char* argv[] = {name, nullptr};
    Application app(argc, argv, Application::Platform::Headless);
    app.setApplicationId("lingmo-registry-test");

    RegistryWindow registry;
    registry.window().resize({640, 600});
    registry.show();
    registry.window().grab();

    const std::string layout = registry.window().layoutDump();
    std::cerr << layout << '\n';
    EXPECT_NE(layout.find("\"registry:filter\""), std::string::npos);
    EXPECT_NE(layout.find("\"registry:file-list\""), std::string::npos);
    EXPECT_NE(layout.find("\"registry:editor\""), std::string::npos);
    EXPECT_NE(layout.find("\"registry:save\""), std::string::npos);
    EXPECT_NE(layout.find("\"registry:rollback\""), std::string::npos);
    EXPECT_NE(layout.find("\"registry:local-menu\""), std::string::npos);
    EXPECT_NE(layout.find("\"registry:authorization-note\""), std::string::npos);

    View* filter = findNamed(registry.window().contentView(), "registry:filter");
    View* refresh = findNamed(registry.window().contentView(), "registry:refresh");
    ASSERT_NE(filter, nullptr);
    ASSERT_NE(refresh, nullptr);
    const PointF filterEnd = filter->mapToWindow({filter->geometry().width, filter->geometry().height});
    const PointF refreshStart = refresh->mapToWindow({});
    const PointF refreshEnd = refresh->mapToWindow({refresh->geometry().width, refresh->geometry().height});
    EXPECT_LE(filterEnd.x, refreshStart.x);
    EXPECT_LE(refreshEnd.x, registry.window().size().width);
}
