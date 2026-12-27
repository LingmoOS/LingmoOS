// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The settings page: the output device, the play mode, autoplay on launch
// and the theme mode. Controls are the toolkit's own; values persist through
// SettingsStore and take effect at once.

#pragma once

#include "page.h"

namespace Lingmo::ui {
class Label;
class Painter;
class RowComboBox;
class SegmentedControl;
class Switch;
}

namespace music {

class MusicWindow;

class SettingsPage : public Page
{
public:
    explicit SettingsPage(MusicWindow& window);

    std::string title() const override { return Lingmo::I18n::tr("Settings"); }
    void activate() override;

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;

private:
    void rebuildDeviceItems();

    Lingmo::ui::RowComboBox* m_device = nullptr;
    Lingmo::ui::RowComboBox* m_playMode = nullptr;
    Lingmo::ui::Switch* m_autoplay = nullptr;
    Lingmo::ui::SegmentedControl* m_theme = nullptr;
    Lingmo::ui::Label* m_deviceLabel = nullptr;
    Lingmo::ui::Label* m_playModeLabel = nullptr;
    Lingmo::ui::Label* m_autoplayLabel = nullptr;
    Lingmo::ui::Label* m_themeLabel = nullptr;
    Lingmo::ui::Label* m_devicesHint = nullptr;
    std::vector<std::pair<std::string, std::string>> m_deviceItems; // mpv name, display label
};

} // namespace music
