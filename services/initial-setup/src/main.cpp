// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "oobestate.h"
#include "oobewindow.h"

#include <cstdlib>
#include <string>

#include "base/paths.h"
#include "base/i18n.h"
#include "ui/application.h"

int main(int argc, char** argv)
{
    Lingmo::ui::Application application(argc, argv);
    Lingmo::I18n::setDomain("lingmo-initial-setup");
    application.setApplicationId("lingmo-initial-setup");

    // Only the dedicated setup session, whose desktop file sets this, runs the
    // app. The Live session and regular desktops autostart the same entry and
    // must not get a fullscreen setup window over them.
    const char* initialSetup = std::getenv("LINGMO_INITIAL_SETUP");
    if (initialSetup == nullptr || std::string(initialSetup) != "1")
        return 0;

    if (oobe::isComplete(Lingmo::base::paths::home()))
        return 0;

    OobeWindow window;
    window.show();
    return application.run();
}
