// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "importpage.h"

#include "musicwindow.h"

#include "base/i18n.h"
#include "base/strings.h"
#include "ui/button.h"
#include "ui/color_provider.h"
#include "ui/file_drop_area.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

using Lingmo::I18n::tr;

namespace music {

ImportPage::ImportPage(MusicWindow& window)
    : Page(window)
{
    m_dropArea = addChild<Lingmo::ui::FileDropArea>();
    m_dropArea->onDropped = [this](const std::vector<std::string>& paths) {
        appWindow().library().addFiles(paths);
        refresh();
    };
    m_dropArea->filter = [](const std::string& url) {
        const std::string lower = Lingmo::base::strings::toAsciiLower(url);
        return Lingmo::base::strings::endsWith(lower, ".mp3") || Lingmo::base::strings::endsWith(lower, ".flac")
            || Lingmo::base::strings::endsWith(lower, ".ogg") || Lingmo::base::strings::endsWith(lower, ".oga")
            || Lingmo::base::strings::endsWith(lower, ".opus") || Lingmo::base::strings::endsWith(lower, ".m4a")
            || Lingmo::base::strings::endsWith(lower, ".mp4") || Lingmo::base::strings::endsWith(lower, ".wav")
            || Lingmo::base::strings::endsWith(lower, ".wv") || Lingmo::base::strings::endsWith(lower, ".ape")
            || Lingmo::base::strings::endsWith(lower, ".wma");
    };

    m_dropTitle = addChild<Lingmo::ui::Label>(tr("Drop audio files here"));
    m_dropTitle->setWeight(600);
    m_dropTitle->setTextAlignment(Lingmo::ui::Label::TextAlignment::Center);
    m_dropHint = addChild<Lingmo::ui::Label>(tr("Or pick them with the buttons below"));
    m_dropHint->setColor(Lingmo::ui::ColorId::DisabledText);
    m_dropHint->setTextAlignment(Lingmo::ui::Label::TextAlignment::Center);

    m_addFiles = addChild<Lingmo::ui::Button>(tr("Add files"));
    m_addFiles->onClicked = [this] { appWindow().chooseImportFiles(); };
    m_addFolder = addChild<Lingmo::ui::Button>(tr("Add folder"));
    m_addFolder->onClicked = [this] { appWindow().chooseImportFolder(); };

    m_progress = addChild<Lingmo::ui::Label>();
    m_progress->setColor(Lingmo::ui::ColorId::DisabledText);

    m_list = addChild<TrackListView>();
    m_list->onPlayRequested = [this](uint64_t id) {
        std::vector<uint64_t> ids;
        for (const TrackRow& row : m_list->rows())
            ids.push_back(row.id);
        for (size_t i = 0; i < ids.size(); ++i) {
            if (ids[i] == id) {
                appWindow().playback().playQueue(ids, int(i));
                return;
            }
        }
        appWindow().playback().playTrack(id);
    };
    m_list->onPlayNextRequested = [this](uint64_t id) { appWindow().playback().playNext(id); };
    m_list->onToggleLikeRequested = [this](uint64_t id) {
        const Track* track = appWindow().library().track(id);
        if (track)
            appWindow().library().setLiked(id, !track->liked);
    };
    m_list->playlistProvider = [this] { return appWindow().playlistChoices(); };
    m_list->onAddToPlaylistRequested = [this](uint64_t trackId, uint64_t playlistId) {
        appWindow().library().addToPlaylist(playlistId, trackId);
    };
    m_list->onRemoveRequested = [this](uint64_t id) {
        appWindow().library().removeTrack(id);
        refresh();
    };

    // Scan progress lands here while the worker reads tags. These are
    // plain slots on the library, so the import page owns them; it keeps
    // the window's fan-out going for the other pages.
    appWindow().library().onScanProgress = [this](int imported, int total) {
        m_progress->setText(Lingmo::I18n::format(tr("Importing… {imported} of {total}"),
                                                 {{"imported", Lingmo::base::strings::number(imported)},
                                                  {"total", Lingmo::base::strings::number(total)}}));
        requestLayout();
    };
    appWindow().library().onScanFinished = [this] {
        m_progress->setText(std::string());
        appWindow().libraryChanged.emit();
        refresh();
    };
    appWindow().library().onTrackAdded = [this](const Track&) {
        appWindow().libraryChanged.emit();
        refresh();
    };
}

void ImportPage::activate()
{
    refresh();
}

void ImportPage::refresh()
{
    const MusicLibrary& library = appWindow().library();
    const bool empty = library.tracks().empty();
    // The drop plate stands alone on an empty library; otherwise it docks
    // at the top of the list.
    std::vector<TrackRow> rows;
    const uint64_t current = appWindow().playback().currentTrackId();
    const bool playing = appWindow().playback().player().state() == PlaybackState::Playing;
    for (const Track& track : library.tracks()) {
        rows.push_back({track.id, track.title, track.artist, track.duration, track.coverPath,
                        track.id == current && current != 0, playing, track.liked});
    }
    m_list->setRows(std::move(rows));
    m_list->setVisible(!empty);
    m_progress->setVisible(library.isScanning());
    requestLayout();
}

void ImportPage::paint(Lingmo::ui::Painter& painter)
{
    // The drop plate's outline: quiet until a drag hovers over it.
    const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
    const Lingmo::ui::RectF rect = m_dropArea->geometry();
    const Lingmo::ui::Color outline = m_dropArea->containsDrag()
        ? Lingmo::ui::color(Lingmo::ui::ColorId::Highlight)
        : Lingmo::ui::color(Lingmo::ui::ColorId::DisabledText).withAlpha(0.45);
    painter.fillRoundedRect(rect, theme.bigRadius,
                            Lingmo::ui::color(Lingmo::ui::ColorId::Highlight).withAlpha(0.06));
    painter.strokeRoundedRect(rect, theme.bigRadius, outline, 1);
}

void ImportPage::layout()
{
    const Lingmo::ui::RectF rect = localRect();
    const bool empty = m_list->rows().empty();
    if (empty) {
        // The plate fills the page above the buttons.
        m_dropArea->setGeometry({32, 24, rect.width - 64, rect.height - 140});
        m_dropTitle->setGeometry({32, 24 + (rect.height - 140) / 2 - 30, rect.width - 64, 22});
        m_dropHint->setGeometry({32, 24 + (rect.height - 140) / 2 - 4, rect.width - 64, 18});
        const Lingmo::ui::SizeF filesHint = m_addFiles->sizeHint();
        const Lingmo::ui::SizeF folderHint = m_addFolder->sizeHint();
        const double totalW = filesHint.width + folderHint.width + 16;
        double x = (rect.width - totalW) / 2;
        m_addFiles->setGeometry({x, rect.height - 100, filesHint.width + 20, filesHint.height + 8});
        x += filesHint.width + 36;
        m_addFolder->setGeometry({x, rect.height - 100, folderHint.width + 20, folderHint.height + 8});
        m_progress->setGeometry({32, rect.height - 52, rect.width - 64, 18});
    } else {
        m_dropArea->setGeometry({32, 16, rect.width - 64, 84});
        m_dropTitle->setGeometry({32, 30, rect.width - 64, 20});
        m_dropHint->setVisible(false);
        const Lingmo::ui::SizeF filesHint = m_addFiles->sizeHint();
        m_addFiles->setGeometry({32, 108, filesHint.width + 16, filesHint.height + 6});
        const Lingmo::ui::SizeF folderHint = m_addFolder->sizeHint();
        m_addFolder->setGeometry({32 + filesHint.width + 32, 108, folderHint.width + 16,
                                  folderHint.height + 6});
        const Lingmo::ui::SizeF progressHint = m_progress->sizeHint();
        m_progress->setGeometry({rect.width - 200 - 32, 114, 200, progressHint.height});
        m_list->setGeometry({0, 148, rect.width, std::max(0.0, rect.height - 148)});
    }
}

} // namespace music
