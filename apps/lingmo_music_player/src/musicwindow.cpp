// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "musicwindow.h"

#include "globalmenu.h"
#include "icons.h"
#include "mprisserver.h"
#include "pages/fullscreenoverlay.h"
#include "pages/importpage.h"
#include "pages/librarypage.h"
#include "pages/nowplayingpage.h"
#include "pages/page.h"
#include "pages/playlistspage.h"
#include "pages/settingspage.h"
#include "widgets/minibar.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/strings.h"
#include "ui/about_dialog.h"
#include "ui/application.h"
#include "ui/color_provider.h"
#include "ui/file_chooser.h"
#include "ui/glass_surface.h"
#include "ui/header_button.h"
#include "ui/label.h"
#include "ui/menu.h"
#include "ui/navigation_buttons.h"
#include "ui/painter.h"
#include "ui/popup_glass.h"
#include "ui/round_image_button.h"
#include "ui/sidebar.h"
#include "ui/theme.h"
#include "ui/view.h"
#include "ui/window.h"
#include "ui/window_header.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

using Lingmo::I18n::tr;

namespace music {

namespace {

constexpr double kHeaderHeight = 46;

std::string importMimeForPattern(const std::string& pattern)
{
    // One mime per pattern; the portal accepts globs alone as well.
    if (pattern == "*.mp3")
        return "audio/mpeg";
    if (pattern == "*.flac")
        return "audio/flac";
    if (pattern == "*.ogg" || pattern == "*.oga")
        return "audio/ogg";
    if (pattern == "*.opus")
        return "audio/opus";
    if (pattern == "*.m4a" || pattern == "*.mp4")
        return "audio/mp4";
    if (pattern == "*.wav")
        return "audio/wav";
    if (pattern == "*.wv")
        return "audio/x-wavpack";
    if (pattern == "*.ape")
        return "audio/x-ape";
    if (pattern == "*.wma")
        return "audio/x-ms-wma";
    return "application/octet-stream";
}

// From the patterns, the dialog's own filter format.
Lingmo::ui::FileChooser::Filter importFilter(const std::string& name, const std::vector<std::string>& patterns)
{
    Lingmo::ui::FileChooser::Filter result;
    result.name = name;
    for (const std::string& pattern : patterns) {
        result.patterns.push_back(pattern);
        result.mimeTypes.push_back(importMimeForPattern(pattern));
    }
    return result;
}

constexpr double kSidebarWidth = 232;
constexpr double kMinibarHeight = 56;

// The sidebar's app tile: a rounded accent square with a note glyph.
class AppTile : public Lingmo::ui::View
{
public:
    AppTile()
    {
        m_note = addChild<Lingmo::ui::Label>("♪");
        m_note->setFontSize(15);
        m_note->setWeight(600);
        m_note->setColor(Lingmo::ui::ColorId::HighlightedText);
        m_note->setTextAlignment(Lingmo::ui::Label::TextAlignment::Center);
        m_note->setVerticallyCentered(true);
    }

    Lingmo::ui::SizeF sizeHint() const override { return {28, 28}; }

protected:
    void layout() override
    {
        m_note->setGeometry(localRect());
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        painter.fillRoundedRect(localRect(), 8, Lingmo::ui::accent::blue);
    }

private:
    Lingmo::ui::Label* m_note;
};

// The header content: back and forward, the page title, and the menu
// fallback on the right.
class HeaderContent : public Lingmo::ui::View
{
public:
    HeaderContent()
    {
        nav = addChild<Lingmo::ui::NavigationButtons>();
        title = addChild<Lingmo::ui::Label>();
        title->setWeight(600);
        title->setFontSize(Lingmo::ui::Theme::current().fontSize() + 2);
        menu = addChild<Lingmo::ui::HeaderButton>("menu", 32);
        menu->setName("local-menu");
        menu->setName("menu-button");
    }

    Lingmo::ui::NavigationButtons* nav;
    Lingmo::ui::Label* title;
    Lingmo::ui::HeaderButton* menu;

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = geometry();
        const double height = rect.height;
        // The header content spans the whole window; the glass sidebar lives
        // on its left, so the tools start past it.
        double x = kSidebarWidth + 12;
        nav->setGeometry({x, (height - 32) / 2, nav->sizeHint().width, 32});
        x += nav->sizeHint().width + 12;
        title->setGeometry({x, 0, std::max(0.0, rect.width - 32 - 24 - x), height});
        title->setVerticallyCentered(true);
        if (menu->isVisible())
            menu->setGeometry({rect.width - 40, (height - 32) / 2, 32, 32});
    }
};

// The root: the glass sidebar band on the left, the opaque content pane on
// the right, one hairline between them.
class MusicRoot : public Lingmo::ui::View
{
public:
    MusicRoot(MusicWindow& owner, Lingmo::ui::WindowHeader* header)
        : m_owner(owner)
        , m_header(header)
    {
        setName("music-root");
    }

protected:
    void layout() override
    {
        const Lingmo::ui::RectF rect = localRect();
        m_header->setGeometry({0, 0, rect.width, kHeaderHeight});
        if (Lingmo::ui::Window* surface = window())
            surface->setBackgroundBlur(rect, Lingmo::ui::Theme::current().windowRadius);
        m_owner.layoutContent({0, 0, rect.width, rect.height});
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::RectF rect = localRect();
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        const double side = std::min(kSidebarWidth, rect.width);
        const bool glass = window() && window()->backgroundGlassAvailable();
        // The two-zone rule: the sidebar is the translucent band the window
        // glass shows through, the content is a plain opaque pane, one
        // hairline between them. The mini player stays inside the content
        // pane so there is no third partition.
        painter.fillRect({side, 0, rect.width - side, rect.height}, theme.background);
        painter.fillRect({0, 0, side, rect.height},
                         theme.secondBackground.withAlpha(glass ? 0.80 : 1.0));
        painter.fillRect({side, 0, 1, rect.height}, theme.text.withAlpha(0.10));
    }

private:
    MusicWindow& m_owner;
    Lingmo::ui::WindowHeader* m_header;
};

} // namespace

MusicWindow::MusicWindow(std::vector<std::string> files, const std::string& stateDirectory)
    : m_files(std::move(files))
    , m_playback(m_library)
    , m_window(std::make_unique<Lingmo::ui::Window>())
{
    if (!stateDirectory.empty()) {
        m_library.setStateDirectory(stateDirectory);
        m_settings.setPath(stateDirectory + "/settings.json");
    }
    m_window->setTitle(tr("Music Player"));
    m_window->setRestoresSize("musicPlayer");
    m_window->setMinimumSize({760, 500});
    m_window->resize({1080, 700});

    icons::registerAll();
    m_about = std::make_unique<Lingmo::ui::AboutDialog>(m_window.get());
    m_about->setName(tr("Music Player"));
    m_about->setIconSource("lingmo-music-player");
    m_about->setDescription(tr("Play and manage your local music library."));

    m_menu = std::make_unique<GlobalMenu>(Lingmo::ui::Application::instance()->sessionBus(),
                                          [this] { return menuEntries(); }, std::function<void()>{});

    // MPRIS for the Control Center.
    m_mpris = std::make_unique<MprisServer>(Lingmo::ui::Application::instance()->sessionBus(),
                                            "lingmo-music",
                                            MprisServer::Description{"Lingmo Music", "lingmo-music-player"});
    m_mpris->playPauseRequested.connect([this] { m_playback.togglePause(); });
    m_mpris->nextRequested.connect([this] { m_playback.next(); });
    m_mpris->previousRequested.connect([this] { m_playback.previous(); });
    m_mpris->seekRequested.connect([this](int64_t offset) { m_playback.seek(offset / 1000000.0); });
    m_mpris->volumeRequested.connect([this](double volume) {
        m_playback.setVolume(volume * 100);
        m_settings.settings().volume = volume * 100;
    });
    m_mpris->setCanControl(true);
    m_mpris->setCanPlay(true);
    m_mpris->setCanPause(true);
    m_mpris->setCanSeek(true);
    m_mpris->setCanGoNext(true);
    m_mpris->setCanGoPrevious(true);

    // The window shell.
    auto header = std::make_unique<Lingmo::ui::WindowHeader>(kHeaderHeight);
    header->setMinimizeVisible(true);
    header->setMaximizeVisible(true);
    header->setCloseVisible(true);
    header->setButtonMargin(4);
    header->setButtonsCentered(true);
    m_header = header.get();
    auto headerContent = std::make_unique<HeaderContent>();
    m_navButtons = headerContent->nav;
    m_pageTitle = headerContent->title;
    m_menuButton = headerContent->menu;
    m_navButtons->back()->onClicked = [this] { goBack(); };
    m_navButtons->forward()->onClicked = [this] { goForward(); };
    m_menuButton->onClicked = [this] { showMenu(); };
    header->setContentView(std::move(headerContent));

    auto root = std::make_unique<MusicRoot>(*this, m_header);
    m_root = root.get();
    root->addChild(std::move(header));

    // The sidebar: the app's tile and name on top, the destinations below.
    m_appTile = root->addChild<AppTile>();
    m_appName = root->addChild<Lingmo::ui::Label>(tr("Music"));
    m_appName->setWeight(600);
    m_appName->setFontSize(Lingmo::ui::Theme::current().fontSize() + 2);
    m_sidebar = root->addChild<Lingmo::ui::SidebarList>(std::vector<Lingmo::ui::SidebarList::Entry>{
        {"now-playing", tr("Now Playing"), "media-playback-start-symbolic"},
        {"library", tr("Music Library"), "folder-music-symbolic"},
        {"playlists", tr("Playlists"), "format-unordered-list-symbolic"},
        {"local-files", tr("Local Files"), "folder-download-symbolic"},
        {"settings", tr("Settings"), "applications-preferences-symbolic"},
    });
    m_sidebar->onActivated = [this](const std::string& id) { navigate(id); };

    m_pageHost = root->addChild<Lingmo::ui::View>();
    m_pageHost->setName("page-host");
    m_pageHost->setClipsChildren(true);

    m_minibar = root->addChild<Minibar>();
    wirePlayback();

    // The full-screen now-playing overlay, above everything in the root.
    m_fullscreenOverlay = root->addChild<FullscreenOverlay>(*this);
    m_fullscreenOverlay->setVisible(false);

    m_window->setContentView(std::move(root));

    // The glass setup, the same as before: real glass when the compositor
    // supports it, the theme's own background otherwise.
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    const bool glass = m_window->backgroundGlassAvailable();
    if (glass) {
        m_window->setBackgroundColor(Lingmo::ui::Color{0, 0, 0, 0});
        Lingmo::ui::GlassMaterial material;
        material.blurSigma = 20;
        if (theme.darkMode) {
            material.tintRed = 0.18;
            material.tintGreen = 0.18;
            material.tintBlue = 0.20;
        }
        m_window->setBackgroundGlass(material);
    } else {
        m_window->setBackgroundGlass(std::nullopt);
        m_window->setBackgroundColor(theme.background);
    }
    m_window->setBackgroundBlur({0, 0, kSidebarWidth, 640}, theme.windowRadius);

    m_window->onCloseRequested = [this] {
        Lingmo::base::EventLoop::current()->post([this] { Lingmo::ui::Application::instance()->quit(); });
    };

    m_menuSubscription = m_menu->availabilityChanged.connect([this](bool available) {
        m_menuButton->setVisible(!available);
        m_header->requestLayout();
    });
    m_menuButton->setVisible(!m_menu->isAvailable());

    // The library and its settings, then the first page.
    applySettings();
    m_systemTheme = Lingmo::ui::Theme::current();
    m_library.onTrackAdded = [this](const Track&) { libraryChanged.emit(); };
    m_library.onLibraryChanged = [this] { libraryChanged.emit(); };
    m_library.load();

    navigate("now-playing");

    // Files given on the command line are imported and played; otherwise
    // the launch continues into whatever autoplay says.
    if (!m_files.empty()) {
        m_library.addFiles(m_files);
        std::vector<uint64_t> ids;
        for (const Track& track : m_library.tracks()) {
            for (const std::string& file : m_files) {
                if (track.path == file)
                    ids.push_back(track.id);
            }
        }
        if (!ids.empty())
            m_playback.playQueue(ids, 0);
        else if (m_settings.settings().autoplayOnLaunch)
            m_playback.playQueue(m_library.defaultQueue(), 0);
    } else if (m_settings.settings().autoplayOnLaunch) {
        m_playback.playQueue(m_library.defaultQueue(), 0);
    }
    refreshMinibar();
}

MusicWindow::~MusicWindow() = default;

void MusicWindow::show()
{
    m_window->show();
}

void MusicWindow::showAbout()
{
    m_about->show();
}

void MusicWindow::navigate(const std::string& id)
{
    if (!m_history.empty() && m_history[m_historyIndex] == id)
        return;
    // The forward entries go away.
    m_history.resize(m_historyIndex + 1);
    m_history.push_back(id);
    m_historyIndex = m_history.size() - 1;
    showPage(id);
}

void MusicWindow::goBack()
{
    if (m_historyIndex == 0)
        return;
    --m_historyIndex;
    showPage(m_history[m_historyIndex]);
}

void MusicWindow::goForward()
{
    if (m_historyIndex + 1 >= m_history.size())
        return;
    ++m_historyIndex;
    showPage(m_history[m_historyIndex]);
}

bool MusicWindow::canGoBack() const
{
    return m_historyIndex > 0;
}

bool MusicWindow::canGoForward() const
{
    return m_historyIndex + 1 < m_history.size();
}

std::string MusicWindow::currentPageId() const
{
    if (m_history.empty())
        return std::string();
    return m_history[m_historyIndex];
}

std::string MusicWindow::pageTitleFor(const std::string& id) const
{
    if (const Page* page = const_cast<MusicWindow*>(this)->pageFor(id))
        return page->title();
    return std::string();
}

std::vector<std::pair<uint64_t, std::string>> MusicWindow::playlistChoices() const
{
    std::vector<std::pair<uint64_t, std::string>> choices;
    choices.push_back({kFavoritesPlaylistId, tr("Favourite Music")});
    choices.push_back({kRecentPlaylistId, tr("Recently Played")});
    choices.push_back({kDefaultPlaylistId, tr("Default List")});
    for (const Playlist& playlist : m_library.playlists()) {
        if (playlist.id != kDefaultPlaylistId)
            choices.push_back({playlist.id, playlist.name});
    }
    return choices;
}

void MusicWindow::setFullscreen(bool fullscreen)
{
    if (m_fullscreen == fullscreen)
        return;
    m_fullscreen = fullscreen;
    m_fullscreenOverlay->setVisible(fullscreen);
    updateMenus();
    if (fullscreen) {
        m_fullscreenOverlay->refreshTrack();
        m_fullscreenOverlay->refreshTransport();
        m_fullscreenOverlay->updatePosition(m_playback.player().position());
    }
    m_root->requestLayout();
}

Page* MusicWindow::pageFor(const std::string& id)
{
    auto it = m_pages.find(id);
    if (it != m_pages.end())
        return it->second;
    std::unique_ptr<Page> page;
    if (id == "now-playing")
        page = std::make_unique<NowPlayingPage>(*this);
    else if (id == "library")
        page = std::make_unique<LibraryPage>(*this);
    else if (id == "playlists")
        page = std::make_unique<PlaylistsPage>(*this);
    else if (id == "local-files")
        page = std::make_unique<ImportPage>(*this);
    else if (id == "settings")
        page = std::make_unique<SettingsPage>(*this);
    else if (Lingmo::base::strings::startsWith(id, "playlist:")) {
        const uint64_t playlistId = Lingmo::base::strings::toNumber<uint64_t>(id.substr(9)).value_or(0);
        page = std::make_unique<PlaylistDetailPage>(*this, playlistId);
    } else if (Lingmo::base::strings::startsWith(id, "artist:"))
        page = std::make_unique<ArtistPage>(*this, id.substr(7));
    else if (Lingmo::base::strings::startsWith(id, "genre:"))
        page = std::make_unique<GenrePage>(*this, id.substr(6));
    if (!page)
        return nullptr;
    Page* raw = page.get();
    m_pageHost->addChild(std::move(page)); // the host owns the page
    m_pages[id] = raw;                     // the map observes it
    return raw;
}

void MusicWindow::showPage(const std::string& id)
{
    Page* page = pageFor(id);
    if (!page)
        return;
    for (auto& entry : m_pages)
        entry.second->setVisible(entry.first == id);
    page->activate();
    // The header and the sidebar follow the page.
    m_pageTitle->setText(page->title());
    m_sidebar->setCurrent(id);
    m_navButtons->back()->setEnabled(canGoBack());
    m_navButtons->forward()->setEnabled(canGoForward());
    updateMenus();
    m_root->requestLayout();
    m_pageHost->requestLayout();
}

void MusicWindow::wirePlayback()
{
    m_playback.onStateChanged = [this] {
        refreshMinibar();
        playbackStateChanged.emit();
        updateMenus();
        const bool playing = m_playback.player().state() == PlaybackState::Playing;
        m_mpris->setPlaybackStatus(playing ? MprisServer::PlaybackStatus::Playing
                                           : MprisServer::PlaybackStatus::Paused);
        if (m_fullscreen)
            m_fullscreenOverlay->refreshTransport();
    };
    m_playback.onPositionChanged = [this](double position, double duration) {
        playbackPosition.emit(position, duration);
        m_mpris->setPosition(int64_t(position * 1000000));
        if (m_fullscreen)
            m_fullscreenOverlay->updatePosition(position);
    };
    m_playback.onMetadataChanged = [this](const TrackMetadata&) {
        refreshMinibar();
        trackChanged.emit(m_playback.currentTrackId());
    };
    m_playback.onTrackChanged = [this](uint64_t id) {
        refreshMinibar();
        trackChanged.emit(id);
        updateMenus();
        if (m_fullscreen)
            m_fullscreenOverlay->refreshTrack();
    };
    m_playback.onQueueChanged = [this] { queueChanged.emit(); };

    // The mini player drives the controller.
    m_minibar->onPlayPauseClicked = [this] { m_playback.togglePause(); };
    m_minibar->onNextClicked = [this] { m_playback.next(); };
    m_minibar->onPreviousClicked = [this] { m_playback.previous(); };
    m_minibar->onShuffleClicked = [this] { toggleShuffle(); };
    m_minibar->onRepeatClicked = [this] { cycleLoopMode(); };
    m_minibar->onVolumeChanged = [this](double volume) {
        m_playback.setVolume(volume);
        m_settings.settings().volume = volume;
        saveSettings();
    };
    m_minibar->onOpenQueueClicked = [this] { navigate("now-playing"); };
    m_minibar->onOpenFullscreen = [this] { setFullscreen(true); };
}

void MusicWindow::refreshMinibar()
{
    const uint64_t id = m_playback.currentTrackId();
    const Track* track = m_library.track(id);
    if (track)
        m_minibar->setTrack(track->title, track->artist, track->coverPath);
    else
        m_minibar->setTrack(tr("Nothing playing"), std::string(), std::string());
    m_minibar->setPlaying(m_playback.player().state() == PlaybackState::Playing);
    m_minibar->setVolume(m_playback.player().volume());
    m_minibar->setShuffle(m_playback.shuffle());
    const LoopMode mode = m_playback.loop();
    m_minibar->setRepeatMode(mode == LoopMode::Track ? 2 : mode == LoopMode::Playlist ? 1 : 0);
}

void MusicWindow::applySettings()
{
    m_settings.load();
    const PlayerSettings& settings = m_settings.settings();
    applyPlaybackMode();
    m_playback.setVolume(settings.volume);
    if (settings.audioDevice != "auto")
        m_playback.player().setAudioDevice(settings.audioDevice);
    // The theme override, before anything is shown.
    if (settings.themeMode == 1)
        Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::light());
    else if (settings.themeMode == 2)
        Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::dark());
}

void MusicWindow::applyPlaybackMode()
{
    const int mode = m_settings.settings().playMode;
    m_playback.setShuffle(mode == 3);
    m_playback.setLoop(loopForPlayMode(mode));
}

void MusicWindow::applyThemeMode(int mode)
{
    m_settings.settings().themeMode = mode;
    if (mode == 1)
        Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::light());
    else if (mode == 2)
        Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::dark());
    else
        Lingmo::ui::Theme::setCurrent(m_systemTheme);
}

void MusicWindow::saveSettings()
{
    m_settings.save();
}

std::vector<GlobalMenu::Entry> MusicWindow::menuEntries()
{
    using E = GlobalMenu::Entry;
    auto item = [](std::string label, std::function<void()> action) {
        E entry;
        entry.label = std::move(label);
        entry.action = std::move(action);
        return entry;
    };
    auto check = [](std::string label, bool checked, std::function<void()> action) {
        E entry;
        entry.label = std::move(label);
        entry.action = std::move(action);
        entry.checkable = true;
        entry.checked = checked;
        return entry;
    };
    auto separator = [] {
        E entry;
        entry.separator = true;
        return entry;
    };

    E app;
    app.label = tr("Music Player");
    app.children = {
        item(tr("About Music Player"), [this] { showAbout(); }),
        separator(),
        item(tr("Quit"), [] { Lingmo::ui::Application::instance()->quit(); }),
    };

    E file;
    file.label = tr("File");
    file.children = {
        item(tr("Import Files…"), [this] { chooseImportFiles(); }),
        item(tr("Import Folder…"), [this] { chooseImportFolder(); }),
    };

    const bool playing = m_playback.player().state() == PlaybackState::Playing;
    const LoopMode loop = m_playback.loop();
    E playback;
    playback.label = tr("Playback");
    E repeat;
    repeat.label = tr("Repeat");
    repeat.children = {
        check(tr("Off"), loop == LoopMode::None, [this] { setLoopMode(LoopMode::None); }),
        check(tr("All Tracks"), loop == LoopMode::Playlist, [this] { setLoopMode(LoopMode::Playlist); }),
        check(tr("One Track"), loop == LoopMode::Track, [this] { setLoopMode(LoopMode::Track); }),
    };
    playback.children = {
        item(playing ? tr("Pause") : tr("Play"), [this] { m_playback.togglePause(); }),
        item(tr("Next"), [this] { m_playback.next(); }),
        item(tr("Previous"), [this] { m_playback.previous(); }),
        separator(),
        check(tr("Shuffle"), m_playback.shuffle(), [this] { toggleShuffle(); }),
        std::move(repeat),
    };

    E view;
    view.label = tr("View");
    // No page destinations here: the sidebar owns those, and the same
    // commands must not live in both places. Only what it cannot do.
    view.children.push_back(check(tr("Full Screen"), m_fullscreen, [this] { setFullscreen(!m_fullscreen); }));

    E help;
    help.label = tr("Help");
    help.children = {item(tr("About Music Player"), [this] { showAbout(); })};

    return {std::move(app), std::move(file), std::move(playback), std::move(view), std::move(help)};
}

void MusicWindow::updateMenus()
{
    if (m_menu)
        m_menu->update();
}

void MusicWindow::toggleShuffle()
{
    setPlayMode(m_settings.settings().playMode == 3 ? 0 : 3);
}

void MusicWindow::setLoopMode(LoopMode mode)
{
    setPlayMode(mode == LoopMode::Playlist ? 1 : mode == LoopMode::Track ? 2 : 0);
}

void MusicWindow::setPlayMode(int mode)
{
    m_settings.settings().playMode = mode;
    applyPlaybackMode();
    saveSettings();
    refreshMinibar();
    updateMenus();
    playbackStateChanged.emit();
}

void MusicWindow::cycleLoopMode()
{
    const LoopMode mode = m_playback.loop();
    setLoopMode(mode == LoopMode::None ? LoopMode::Playlist
                                       : mode == LoopMode::Playlist ? LoopMode::Track : LoopMode::None);
}

void MusicWindow::chooseImportFiles()
{
    Lingmo::ui::FileChooser chooser(m_window.get());
    chooser.setMode(Lingmo::ui::FileChooser::Mode::OpenFiles);
    chooser.setTitle(tr("Add files"));
    chooser.setFilters({importFilter(tr("Audio files"),
                                     {"*.mp3", "*.flac", "*.ogg", "*.oga", "*.opus", "*.m4a", "*.mp4",
                                      "*.wav", "*.wv", "*.ape", "*.wma"}),
                        importFilter(tr("All files"), {"*"})});
    chooser.onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
        if (!paths.empty())
            m_library.addFiles(paths);
    };
    chooser.open();
}

void MusicWindow::chooseImportFolder()
{
    Lingmo::ui::FileChooser chooser(m_window.get());
    chooser.setMode(Lingmo::ui::FileChooser::Mode::OpenFolder);
    chooser.setTitle(tr("Add folder"));
    chooser.onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
        if (!paths.empty())
            m_library.addFolder(paths.front());
    };
    chooser.open();
}

void MusicWindow::showMenu()
{
    // The compact fallback carries the very same entries as the global menu.
    m_localMenu = std::make_unique<Lingmo::ui::Menu>();
    Lingmo::ui::Menu& menu = *m_localMenu;
    std::function<void(Lingmo::ui::Menu&, const std::vector<GlobalMenu::Entry>&)> fill;
    fill = [&fill](Lingmo::ui::Menu& target, const std::vector<GlobalMenu::Entry>& entries) {
        for (const GlobalMenu::Entry& entry : entries) {
            if (!entry.visible)
                continue;
            if (entry.separator) {
                target.addSeparator();
                continue;
            }
            if (!entry.children.empty()) {
                fill(*target.addSubmenu(entry.label), entry.children);
                continue;
            }
            const size_t row = target.addItem(entry.label, entry.action ? entry.action : [] {});
            target.setItemEnabled(row, entry.enabled);
            if (entry.checkable)
                target.setItemChecked(row, entry.checked);
        }
    };
    fill(menu, menuEntries());
    menu.popupFor(m_menuButton, 4);
}

void MusicWindow::layoutContent(const Lingmo::ui::RectF& area)
{
    const double side = std::min(kSidebarWidth, area.width);
    // Sidebar: the tile and the app name in the header band, the list below.
    if (m_appTile) {
        m_appTile->setGeometry({20, (kHeaderHeight - 28) / 2, 28, 28});
        m_appName->setGeometry({56, 0, side - 64, kHeaderHeight});
        m_appName->setVerticallyCentered(true);
    }
    m_sidebar->setGeometry({8, kHeaderHeight + 8, side - 16,
                            std::max(0.0, area.height - kHeaderHeight - 16)});

    // The content pane: the page fills it, the mini bar sits at its bottom.
    const double contentX = side;
    const double contentW = std::max(0.0, area.width - side);
    const double pageHeight = std::max(0.0, area.height - kHeaderHeight - kMinibarHeight);
    m_pageHost->setGeometry({contentX, kHeaderHeight, contentW, pageHeight});
    for (auto& entry : m_pages)
        entry.second->setGeometry({0, 0, contentW, pageHeight});
    m_minibar->setGeometry({contentX, area.height - kMinibarHeight, contentW, kMinibarHeight});
    if (m_fullscreenOverlay)
        m_fullscreenOverlay->setGeometry({0, 0, area.width, area.height});
}

} // namespace music
