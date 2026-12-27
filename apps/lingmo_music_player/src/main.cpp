// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "musicwindow.h"

#include "base/i18n.h"
#include "ui/application.h"

#include <cstdio>
#include <string>

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--version") {
            std::puts("Lingmo Music Player " MUSIC_PLAYER_VERSION);
            return 0;
        }
        if (arg == "--help" || arg == "-h") {
            std::puts("Usage: lingmo-music-player [AUDIO-FILE ...]");
            return 0;
        }
    }

    Lingmo::ui::Application app(argc, argv);
    app.setApplicationId("lingmo-music-player");
    Lingmo::I18n::setDomain("lingmo-music-player");

    std::vector<std::string> files;
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '-')
            files.push_back(argv[i]);
    }

    music::MusicWindow window(files);
    window.show();
    return app.run();
}
