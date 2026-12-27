// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Headless preview: renders every page of the music player around a few
// audio files and writes PNGs, so the layouts can be looked at without a
// session. libmpv needs no audio output to load a file's metadata headless.

#include "musicwindow.h"
#include "pages/fullscreenoverlay.h"

#include "ui/application.h"
#include "ui/theme.h"
#include "ui/window.h"

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
    if (argc < 2)
        return 1;
    const std::string outDir = argv[1];
    std::filesystem::create_directories(outDir);

    // An isolated state directory: the preview never touches the real
    // library, settings or cover cache. The stores resolve the user's home
    // from the account database, so this goes through the window's own hook
    // rather than environment variables.
    const std::filesystem::path state = std::filesystem::temp_directory_path() / "music-capture-state";
    std::filesystem::remove_all(state);
    std::filesystem::create_directories(state);

    std::vector<std::string> files;
    for (int i = 2; i < argc; ++i)
        files.push_back(argv[i]);
    if (files.empty()) {
        files = {"/usr/share/code/resources/app/out/vs/platform/accessibilitySignal/browser/media/diffLineModified.mp3",
                 "/usr/share/code/resources/app/out/vs/platform/accessibilitySignal/browser/media/progress.mp3",
                 "/usr/share/code/resources/app/out/vs/platform/accessibilitySignal/browser/media/terminalBell.mp3"};
    }

    const char* pages[] = {"now-playing", "library", "playlists", "local-files", "settings"};
    const char* names[] = {"now-playing", "library", "playlists", "local-files", "settings"};

    int result = 0;
    for (int themeIndex = 0; themeIndex < 2; ++themeIndex) {
        Lingmo::ui::Application app(argc, argv, Lingmo::ui::Application::Platform::Headless);
        Lingmo::ui::Theme::setCurrent(themeIndex == 0 ? Lingmo::ui::Theme::light()
                                                      : Lingmo::ui::Theme::dark());
        const std::string suffix = themeIndex == 0 ? "-light" : "-dark";

        music::MusicWindow window(files, state.string());
        window.window().setScale(1.0);
        window.show();

        for (int page = 0; page < 5; ++page) {
            window.navigate(pages[page]);
            auto& w = window.window();
            for (int i = 0; i < 8; ++i)
                w.grab();
            if (!w.grab().savePng(outDir + "/music-" + names[page] + suffix + ".png") && result == 0)
                result = 2;
        }

        // The full-screen overlay with its lyrics view.
        window.navigate("now-playing");
        window.setFullscreen(true);
        auto& fw = window.window();
        for (int i = 0; i < 8; ++i)
            fw.grab();
        if (!fw.grab().savePng(outDir + "/music-fullscreen" + suffix + ".png") && result == 0)
            result = 3;
    }

    return result;
}
