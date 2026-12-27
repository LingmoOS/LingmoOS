// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The player's own settings, next to the library's state file: the play
// mode, the output device, autoplay on launch and the theme override.

#pragma once

#include "audioplayer.h"

#include <string>

namespace music {

struct PlayerSettings
{
    // The play mode as the settings page shows it: order, playlist loop,
    // single-track loop, shuffle.
    int playMode = 0; // 0 order, 1 playlist, 2 track, 3 shuffle
    std::string audioDevice = "auto";
    bool autoplayOnLaunch = false;
    int themeMode = 0; // 0 follow system, 1 light, 2 dark
    double volume = 100;
};

class SettingsStore
{
public:
    SettingsStore();

    const PlayerSettings& settings() const { return m_settings; }
    PlayerSettings& settings() { return m_settings; }

    bool save() const;
    bool load();

    // A test hook: store the settings somewhere else than the user's.
    void setPath(const std::string& path) { m_path = path; }

private:
    PlayerSettings m_settings;
    std::string m_path;
};

// The LoopMode a play-mode index stands for; shuffle is handled beside it.
LoopMode loopForPlayMode(int playMode);

} // namespace music
