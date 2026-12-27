// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingspage.h"

#include "musicwindow.h"

#include "base/i18n.h"
#include "base/strings.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/row_combo_box.h"
#include "ui/segmented_control.h"
#include "ui/switch.h"
#include "ui/theme.h"

using Lingmo::I18n::tr;

namespace music {

namespace {

constexpr double kRowHeight = 44;

} // namespace

SettingsPage::SettingsPage(MusicWindow& window)
    : Page(window)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();

    m_deviceLabel = addChild<Lingmo::ui::Label>(tr("Output device"));
    m_device = addChild<Lingmo::ui::RowComboBox>();
    m_device->onActivated = [this](int index) {
        if (index < 0 || index >= int(m_deviceItems.size()))
            return;
        appWindow().settingsStore().settings().audioDevice = m_deviceItems[size_t(index)].first;
        appWindow().playback().player().setAudioDevice(m_deviceItems[size_t(index)].first);
        appWindow().saveSettings();
    };

    m_playModeLabel = addChild<Lingmo::ui::Label>(tr("Play mode"));
    m_playMode = addChild<Lingmo::ui::RowComboBox>();
    m_playMode->setItems({tr("In order"), tr("Repeat all"), tr("Repeat one"), tr("Shuffle")});
    m_playMode->onActivated = [this](int index) { appWindow().setPlayMode(index); };

    m_autoplayLabel = addChild<Lingmo::ui::Label>(tr("Autoplay on launch"));
    m_autoplay = addChild<Lingmo::ui::Switch>();
    m_autoplay->onToggled = [this](bool on) {
        appWindow().settingsStore().settings().autoplayOnLaunch = on;
        appWindow().saveSettings();
    };

    m_themeLabel = addChild<Lingmo::ui::Label>(tr("Theme mode"));
    m_theme = addChild<Lingmo::ui::TabBar>();
    m_theme->setItems({tr("Follow system"), tr("Light"), tr("Dark")});
    m_theme->onCurrentChanged = [this](int index) {
        appWindow().applyThemeMode(index);
        appWindow().saveSettings();
    };

    m_devicesHint = addChild<Lingmo::ui::Label>();
    m_devicesHint->setFontSize(theme.smallFontSize());
    m_devicesHint->setColor(Lingmo::ui::ColorId::DisabledText);
}

void SettingsPage::activate()
{
    const PlayerSettings& settings = appWindow().settingsStore().settings();
    m_playMode->setCurrentIndex(settings.playMode);
    m_autoplay->setChecked(settings.autoplayOnLaunch);
    m_theme->setCurrentIndex(settings.themeMode);
    rebuildDeviceItems();
}

void SettingsPage::rebuildDeviceItems()
{
    const auto devices = appWindow().playback().player().audioDevices();
    const std::string current = appWindow().settingsStore().settings().audioDevice;
    m_deviceItems.clear();
    std::vector<std::string> labels;
    int currentIndex = -1;
    for (const auto& device : devices) {
        const std::string label = device.description.empty() ? device.name : device.description;
        m_deviceItems.push_back({device.name, label});
        labels.push_back(label);
        if (device.name == current)
            currentIndex = int(m_deviceItems.size()) - 1;
    }
    if (labels.empty()) {
        labels.push_back(tr("Default device"));
        m_devicesHint->setText(std::string());
    } else {
        m_devicesHint->setText(
            Lingmo::I18n::format(tr("{n} devices found"), {{"n", Lingmo::base::strings::number(labels.size())}}));
    }
    m_device->setItems(labels);
    m_device->setCurrentIndex(currentIndex < 0 ? 0 : currentIndex);
}

void SettingsPage::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    // The same centred column as the Now Playing page.
    const double rowWidth = std::min(rect.width - 64, 560.0);
    const double left = (rect.width - rowWidth) / 2;
    double y = 24;
    m_deviceLabel->setGeometry({left + 16, y + (kRowHeight - 18) / 2, 220, 18});
    const Lingmo::ui::SizeF deviceHint = m_device->sizeHint();
    m_device->setGeometry({left + rowWidth - 200 - 16, y + (kRowHeight - deviceHint.height) / 2, 200,
                           deviceHint.height});
    y += kRowHeight;
    m_playModeLabel->setGeometry({left + 16, y + (kRowHeight - 18) / 2, 220, 18});
    const Lingmo::ui::SizeF modeHint = m_playMode->sizeHint();
    m_playMode->setGeometry({left + rowWidth - 200 - 16, y + (kRowHeight - modeHint.height) / 2, 200,
                             modeHint.height});
    y += kRowHeight;
    m_autoplayLabel->setGeometry({left + 16, y + (kRowHeight - 18) / 2, 220, 18});
    const Lingmo::ui::SizeF autoplayHint = m_autoplay->sizeHint();
    m_autoplay->setGeometry({left + rowWidth - autoplayHint.width - 16,
                             y + (kRowHeight - autoplayHint.height) / 2, autoplayHint.width,
                             autoplayHint.height});
    y += kRowHeight + 24;
    m_themeLabel->setGeometry({left + 16, y + (kRowHeight - 18) / 2, 220, 18});
    m_theme->setGeometry({left + rowWidth - 280 - 16, y + (kRowHeight - 32) / 2, 280, 32});
    y += kRowHeight;
    m_devicesHint->setGeometry({left + 16, y + 6, rowWidth, 16});
}

void SettingsPage::paint(Lingmo::ui::Painter& painter)
{
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    const double rowWidth = std::min(localRect().width - 64, 560.0);
    const double left = (localRect().width - rowWidth) / 2;
    // Three playback rows, then one appearance row, each in a lit plate.
    painter.fillRoundedRect({left, 24, rowWidth, kRowHeight * 3}, theme.bigRadius, theme.secondBackground);
    painter.fillRoundedRect({left, 24 + kRowHeight * 3 + 24, rowWidth, kRowHeight}, theme.bigRadius,
                            theme.secondBackground);
}

} // namespace music
