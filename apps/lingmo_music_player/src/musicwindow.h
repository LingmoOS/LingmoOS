// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The music player window: the glass sidebar with the primary destinations,
// the opaque page pane with the current page and the mini player bar at its
// bottom, the navigation history with back and forward, and the full-screen
// now-playing overlay with lyrics. Everything plays through the
// libmpv-backed PlaybackController and is exposed through MPRIS.

#pragma once

#include "globalmenu.h"
#include "library.h"
#include "playback.h"
#include "settings.h"

#include "base/signal.h"
#include "ui/geometry.h"
#include "ui/theme.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Lingmo::ui {
class HeaderButton;
class Label;
class Menu;
class NavigationButtons;
class SidebarList;
class View;
class Window;
class WindowHeader;
class AboutDialog;
}

namespace music {

class Minibar;
class MprisServer;
class Page;
class FullscreenOverlay;

class MusicWindow
{
public:
    // `stateDirectory` redirects the library and the settings stores, for
    // tests and previews; empty means the user's own state directory.
    explicit MusicWindow(std::vector<std::string> files = {}, const std::string& stateDirectory = {});
    ~MusicWindow();

    MusicWindow(const MusicWindow&) = delete;
    MusicWindow& operator=(const MusicWindow&) = delete;

    void show();
    void showAbout();
    void layoutContent(const Lingmo::ui::RectF& area);

    Lingmo::ui::Window& window() const { return *m_window; }

    // The services the pages work with.
    MusicLibrary& library() { return m_library; }
    PlaybackController& playback() { return m_playback; }
    SettingsStore& settingsStore() { return m_settings; }

    // Navigation: first-level ids are the sidebar destinations
    // ("now-playing", "library", "playlists", "local-files", "settings"),
    // second-level ones carry a parameter ("playlist:<id>", "artist:<name>",
    // "genre:<name>"). navigate() pushes onto the history, back and forward
    // walk it.
    void navigate(const std::string& id);
    void goBack();
    void goForward();
    bool canGoBack() const;
    bool canGoForward() const;
    std::string currentPageId() const;
    std::string pageTitleFor(const std::string& id) const;

    // The choices the ⋯ menus offer: every playlist's id and display name.
    std::vector<std::pair<uint64_t, std::string>> playlistChoices() const;

    // The full-screen now-playing overlay with lyrics.
    void setFullscreen(bool fullscreen);
    bool isFullscreen() const { return m_fullscreen; }
    // The theme override from the settings page: 0 system, 1 light, 2 dark.
    void applyThemeMode(int mode);
    void saveSettings();

    // The single command layer behind the global menu, the compact fallback
    // menu and the in-window controls. The play mode is the settings' single
    // choice: order, playlist loop, track loop or shuffle.
    std::vector<GlobalMenu::Entry> menuEntries();
    void updateMenus();
    void chooseImportFiles();
    void chooseImportFolder();
    void toggleShuffle();
    void cycleLoopMode();
    void setLoopMode(LoopMode mode);
    void setPlayMode(int mode); // 0 order, 1 playlist loop, 2 track loop, 3 shuffle

    // The view pages place their content into, for tests and dumps.
    Lingmo::ui::View* pageHost() const { return m_pageHost; }

    // Fan-out of the controller's single slots, for the pages and the
    // overlay; MusicWindow owns the controller wiring itself.
    Lingmo::base::Signal<> playbackStateChanged;
    Lingmo::base::Signal<double, double> playbackPosition;  // position, duration
    Lingmo::base::Signal<uint64_t> trackChanged;
    Lingmo::base::Signal<> queueChanged;
    Lingmo::base::Signal<> libraryChanged;

private:
    void wirePlayback();
    void applySettings();
    void applyPlaybackMode();
    void showMenu();
    Page* pageFor(const std::string& id);
    void showPage(const std::string& id);
    void refreshMinibar();

    std::vector<std::string> m_files;
    MusicLibrary m_library;
    SettingsStore m_settings;
    PlaybackController m_playback;
    std::unique_ptr<MprisServer> m_mpris;

    std::unique_ptr<Lingmo::ui::Window> m_window;
    Lingmo::ui::View* m_root = nullptr;
    Lingmo::ui::WindowHeader* m_header = nullptr;
    Lingmo::ui::NavigationButtons* m_navButtons = nullptr;
    Lingmo::ui::HeaderButton* m_menuButton = nullptr;
    Lingmo::ui::Label* m_pageTitle = nullptr;
    Lingmo::ui::View* m_appTile = nullptr;
    Lingmo::ui::Label* m_appName = nullptr;
    Lingmo::ui::SidebarList* m_sidebar = nullptr;
    Lingmo::ui::View* m_pageHost = nullptr;
    Minibar* m_minibar = nullptr;
    FullscreenOverlay* m_fullscreenOverlay = nullptr;

    std::map<std::string, Page*> m_pages;
    std::vector<std::string> m_history;
    size_t m_historyIndex = 0;
    bool m_fullscreen = false;

    Lingmo::ui::Theme m_systemTheme;
    std::unique_ptr<Lingmo::ui::AboutDialog> m_about;
    std::unique_ptr<Lingmo::ui::Menu> m_localMenu;
    std::unique_ptr<GlobalMenu> m_menu;
    Lingmo::base::Subscription m_menuSubscription;
};

} // namespace music
