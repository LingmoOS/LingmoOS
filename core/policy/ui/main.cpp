// SPDX-FileCopyrightText: 2026 Lingmo OS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "policywindow.h"

#include "base/i18n.h"
#include "ui/application.h"

#include <cstdio>
#include <string>

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--help" || argument == "-h") {
            std::puts("Usage: lingmo-policy-ui");
            return 0;
        }
        std::fprintf(stderr, "Unknown option: %s\n", argv[i]);
        return 1;
    }

    Lingmo::ui::Application app(argc, argv);
    app.setApplicationId("lingmo-policy");
    Lingmo::i18n::setDomain("lingmo-core");
    PolicyUI::PolicyWindow window;
    window.show();
    return app.run();
}
