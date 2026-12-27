// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window's menu entries and the single command layer behind the global
// menu, the fallback menu and the in-window controls. No D-Bus needed: the
// entries are plain values and the commands act on the controller directly.

#include "musicwindow.h"

#include "ui/application.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

using namespace music;

namespace {

void require(bool value, const char* message)
{
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

using Entries = std::vector<GlobalMenu::Entry>;

const GlobalMenu::Entry* find(const Entries& entries, const std::string& label)
{
    for (const GlobalMenu::Entry& entry : entries) {
        if (entry.label == label)
            return &entry;
        if (const GlobalMenu::Entry* child = find(entry.children, label))
            return child;
    }
    return nullptr;
}

} // namespace

int main(int argc, char** argv)
{
    // An isolated state directory, so the real library and settings are
    // untouched; the stores do not follow XDG environment variables.
    const std::filesystem::path state =
        std::filesystem::temp_directory_path() / "music-menu-entries-test";
    std::filesystem::remove_all(state);
    std::filesystem::create_directories(state);

    Lingmo::ui::Application app(argc, argv, Lingmo::ui::Application::Platform::Headless);
    MusicWindow window({}, state.string());
    window.show();

    Entries entries = window.menuEntries();
    require(entries.size() == 5, "five menu groups");
    require(entries[0].label == "Music Player", "application menu first");
    require(entries[1].label == "File", "file menu");
    require(entries[2].label == "Playback", "playback menu");
    require(entries[3].label == "View", "view menu");
    require(entries[4].label == "Help", "help menu last");
    require(find(entries, "About Music Player") != nullptr, "about in the menus");
    require(find(entries, "Import Files…") != nullptr, "file import exported");
    require(find(entries, "Import Folder…") != nullptr, "folder import exported");
    require(find(entries, "Play") != nullptr, "play while not playing");
    require(find(entries, "Next") != nullptr && find(entries, "Previous") != nullptr, "transport exported");
    require(find(entries, "Shuffle") != nullptr, "shuffle exported");
    require(find(entries, "Off") != nullptr && find(entries, "All Tracks") != nullptr
                && find(entries, "One Track") != nullptr,
            "repeat choices exported");
    require(find(entries, "Full Screen") != nullptr, "full screen exported");

    // The sidebar owns page navigation: no destinations duplicated in the
    // menus, the view group carries only what the sidebar cannot do.
    require(find(entries, "Now Playing") == nullptr && find(entries, "Music Library") == nullptr,
            "no sidebar destinations duplicated in the menus");
    require(find(entries, "Playlists") == nullptr && find(entries, "Settings") == nullptr,
            "no playlists or settings destinations in the menus");

    // The play mode is one choice behind every control: shuffle and the
    // repeat radios are its projections.
    window.setPlayMode(3);
    require(window.playback().shuffle(), "shuffle mode applies to the controller");
    entries = window.menuEntries();
    require(find(entries, "Shuffle")->checked, "shuffle checked in shuffle mode");
    require(find(entries, "Off")->checked, "loop off in shuffle mode");
    window.setPlayMode(1);
    require(!window.playback().shuffle() && window.playback().loop() == LoopMode::Playlist,
            "playlist loop applies to the controller");
    entries = window.menuEntries();
    require(!find(entries, "Shuffle")->checked && find(entries, "All Tracks")->checked,
            "repeat all checked in playlist loop mode");
    window.setLoopMode(LoopMode::Track);
    require(window.settingsStore().settings().playMode == 2, "track loop persists as play mode 2");
    entries = window.menuEntries();
    require(find(entries, "One Track")->checked, "repeat one checked");
    window.toggleShuffle();
    require(window.settingsStore().settings().playMode == 3, "shuffle toggles on from any mode");
    window.toggleShuffle();
    require(window.settingsStore().settings().playMode == 0 && !window.playback().shuffle(),
            "shuffle toggles back to order");
    window.cycleLoopMode();
    require(window.playback().loop() == LoopMode::Playlist, "cycle: order to playlist loop");
    window.cycleLoopMode();
    require(window.playback().loop() == LoopMode::Track, "cycle: playlist loop to track loop");
    window.cycleLoopMode();
    require(window.playback().loop() == LoopMode::None, "cycle: track loop back to order");

    window.setFullscreen(true);
    require(window.menuEntries().size() == 5 && find(window.menuEntries(), "Full Screen")->checked,
            "full screen checked while the overlay is up");
    window.setFullscreen(false);
    require(!find(window.menuEntries(), "Full Screen")->checked, "full screen unchecked afterwards");

    std::filesystem::remove_all(state);
    std::cout << "Music menu entries and command layer passed\n";
    return 0;
}
