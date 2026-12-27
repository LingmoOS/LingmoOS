// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settings.h"

#include "base/json.h"
#include "base/paths.h"

#include <filesystem>
#include <fstream>

namespace music {

LoopMode loopForPlayMode(int playMode)
{
    switch (playMode) {
    case 1:
        return LoopMode::Playlist;
    case 2:
        return LoopMode::Track;
    default:
        return LoopMode::None;
    }
}

SettingsStore::SettingsStore()
{
    const std::filesystem::path dir = std::filesystem::path(Lingmo::base::paths::stateHome()) / "lingmo-music-player";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    m_path = (dir / "settings.json").string();
}

bool SettingsStore::save() const
{
    Lingmo::base::json::Value root = Lingmo::base::json::Value::object();
    root.insert("playMode", m_settings.playMode);
    root.insert("audioDevice", m_settings.audioDevice);
    root.insert("autoplayOnLaunch", m_settings.autoplayOnLaunch);
    root.insert("themeMode", m_settings.themeMode);
    root.insert("volume", m_settings.volume);
    std::ofstream file(m_path, std::ios::trunc);
    if (!file)
        return false;
    file << root.serialize();
    return bool(file);
}

bool SettingsStore::load()
{
    std::ifstream file(m_path);
    if (!file)
        return false;
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const auto root = Lingmo::base::json::Value::parse(text);
    if (!root || !root->isObject())
        return false;
    m_settings.playMode = int(root->operator[]("playMode").toInt(0));
    m_settings.audioDevice = root->operator[]("audioDevice").toString("auto");
    m_settings.autoplayOnLaunch = root->operator[]("autoplayOnLaunch").toBool(false);
    m_settings.themeMode = int(root->operator[]("themeMode").toInt(0));
    m_settings.volume = root->operator[]("volume").toDouble(100);
    return true;
}

} // namespace music
