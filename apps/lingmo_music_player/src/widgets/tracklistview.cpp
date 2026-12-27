// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tracklistview.h"

#include "base/i18n.h"
#include "ui/color_mixer.h"
#include "ui/color_provider.h"
#include "ui/glass_surface.h"
#include "ui/icon.h"
#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/menu.h"
#include "ui/painter.h"
#include "ui/round_image_button.h"
#include "ui/theme.h"

#include <cstdio>

using Lingmo::I18n::tr;

namespace music {

namespace {

constexpr double kRowHeight = 46;
constexpr double kThumbSize = 32;

std::string formatTime(int seconds)
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%d:%02d", seconds / 60, seconds % 60);
    return buffer;
}

} // namespace

class TrackListView::Row : public Lingmo::ui::View
{
public:
    Row() = default;

    // Fills the row from the list. `owner` lives longer than the row: rows
    // are created and dropped by the ListView itself.
    void bind(TrackListView* owner, const TrackRow& data, int rowIndex)
    {
        m_owner = owner;
        row = data;
        index = rowIndex;
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        if (!m_built) {
            build(theme);
            m_built = true;
        }
        m_index->setText(std::to_string(rowIndex + 1));
        m_title->setText(data.title.empty() ? tr("Unknown title") : data.title);
        // On the current row's blue plate the title turns to the
        // highlight's own foreground.
        m_title->setColor(data.current ? Lingmo::ui::ColorId::HighlightedText : Lingmo::ui::ColorId::Text);
        // Secondary text follows the title onto the current row's highlight
        // plate, a little quieter than the title itself.
        const Lingmo::ui::ColorRecipe secondary =
            data.current ? Lingmo::ui::withAlpha(Lingmo::ui::ColorId::HighlightedText, 0.75)
                         : Lingmo::ui::ColorRecipe(Lingmo::ui::ColorId::DisabledText);
        m_artist->setColor(secondary);
        m_duration->setColor(secondary);
        m_note->setColor(secondary);
        m_artist->setText(data.artist);
        m_duration->setText(data.duration > 0 ? formatTime(data.duration) : std::string("--:--"));
        m_thumb->setSource(data.coverPath);
        m_note->setVisible(data.coverPath.empty());
        m_liked->setVisible(data.liked);
        requestLayout();
        requestPaint();
    }

    Lingmo::ui::SizeF sizeHint() const override { return {0, kRowHeight}; }
    bool acceptsPointer() const override { return true; }

protected:
    void layout() override
    {
        if (!m_built)
            return;
        const Lingmo::ui::RectF rect = localRect();
        const double middle = rect.height / 2;
        m_index->setGeometry({8, 0, 22, rect.height});
        m_thumb->setGeometry({34, middle - kThumbSize / 2, kThumbSize, kThumbSize});
        m_note->setGeometry({34 + (kThumbSize - 14) / 2, middle - 7, 14, 14});
        const double textLeft = 34 + kThumbSize + 12;
        const double moreRight = rect.width - 12;
        m_more->setGeometry({moreRight - 28, middle - 14, 28, 28});
        const Lingmo::ui::SizeF durationHint = m_duration->sizeHint();
        m_duration->setGeometry({moreRight - 28 - 8 - durationHint.width, middle - durationHint.height / 2,
                                 durationHint.width, durationHint.height});
        double right = m_duration->geometry().x - 10;
        const Lingmo::ui::SizeF likedHint = m_liked->sizeHint();
        if (row.liked) {
            m_liked->setGeometry({right - 13, middle - likedHint.height / 2, 13, likedHint.height});
            right -= 13 + 10;
        }
        // The artist as the middle column, the title takes what is left.
        const double artistLeft = std::max(textLeft + 60, rect.width * 0.52);
        m_title->setGeometry({textLeft, 0, std::max(0.0, artistLeft - textLeft - 8), rect.height});
        m_artist->setGeometry({artistLeft, 0, std::max(0.0, right - artistLeft - 12), rect.height});
    }

    void paint(Lingmo::ui::Painter& painter) override
    {
        const Lingmo::ui::Theme& theme = Lingmo::ui::Theme::current();
        if (row.current) {
            // The same selection language as the sidebar's current item:
            // a floating lit plate in liquid glass, a flat fill otherwise.
            const Lingmo::ui::Color fill = Lingmo::ui::color(Lingmo::ui::ColorId::Highlight);
            if (theme.controlStyle == 1) {
                painter.drawOuterShadow(localRect(), theme.smallRadius, 5,
                                        theme.darkMode ? Lingmo::ui::Color{0, 0, 0, 55}
                                                       : Lingmo::ui::Color{0, 0, 0, 20},
                                        {0, 1.0}, Lingmo::ui::Corners::Circular);
                Lingmo::ui::paintLitPlate(painter, localRect(), theme.smallRadius,
                                          Lingmo::ui::Corners::Circular, fill, 0.5);
            } else {
                painter.drawSmoothRectangle(localRect(), theme.smallRadius, fill);
            }
        } else if (isHovered())
            painter.fillRoundedRect(localRect(), theme.smallRadius, theme.text.withAlpha(0.05));
        // The playing indicator: three bars where the index sits.
        m_index->setVisible(!row.current);
        if (!row.current)
            return;
        const Lingmo::ui::RectF rect = localRect();
        const double middle = rect.height / 2;
        const double heights[3] = {8, 14, 10};
        // The bars sit on the highlight plate, so they take its foreground.
        for (int i = 0; i < 3; ++i) {
            const double height = row.playing ? heights[i] : heights[i] * 0.55;
            painter.fillRoundedRect({13 + i * 5.5, middle - height / 2, 3.5, height}, 1.5,
                                    Lingmo::ui::color(Lingmo::ui::ColorId::HighlightedText));
        }
    }

    void pointerRelease(const Lingmo::ui::PointerEvent& event) override
    {
        if (localRect().contains(event.position) && event.button == Lingmo::ui::MouseButton::Left
            && m_owner && m_owner->onPlayRequested)
            m_owner->onPlayRequested(row.id);
    }

private:
    void build(const Lingmo::ui::Theme& theme)
    {
        m_index = addChild<Lingmo::ui::Label>();
        m_index->setFontSize(theme.smallFontSize());
        m_index->setColor(Lingmo::ui::ColorId::DisabledText);
        m_index->setTextAlignment(Lingmo::ui::Label::TextAlignment::Center);
        m_index->setVerticallyCentered(true);

        m_thumb = addChild<Lingmo::ui::ImageView>();
        m_thumb->setFillMode(Lingmo::ui::ImageView::FillMode::PreserveAspectCrop);
        m_thumb->setCornerRadius(6);
        m_thumb->setSourceSize({kThumbSize, kThumbSize});
        m_note = addChild<Lingmo::ui::Icon>("music-note", 14);

        m_title = addChild<Lingmo::ui::Label>();
        m_title->setFontSize(theme.fontSize());
        m_title->setElide(Lingmo::ui::Label::Elide::Right);
        m_artist = addChild<Lingmo::ui::Label>();
        m_artist->setFontSize(theme.smallFontSize());
        m_artist->setElide(Lingmo::ui::Label::Elide::Right);
        m_duration = addChild<Lingmo::ui::Label>();
        m_duration->setFontSize(theme.smallFontSize());
        m_liked = addChild<Lingmo::ui::Icon>("heart-filled", 13);
        m_liked->setColor(Lingmo::ui::accent::pink);

        m_more = addChild<Lingmo::ui::RoundImageButton>("ellipsis", 28);
        m_more->setIconMargins(9);
        m_more->setToolTip(tr("More"));
        m_more->onClicked = [this] { showMenu(); };
    }

    void showMenu()
    {
        if (!m_owner)
            return;
        m_menu = std::make_unique<Lingmo::ui::Menu>();
        Lingmo::ui::Menu& menu = *m_menu;
        const bool liked = row.liked;
        const size_t likeRow = menu.addItem(
            liked ? tr("Unlike") : tr("Like"),
            [this] { if (m_owner->onToggleLikeRequested) m_owner->onToggleLikeRequested(row.id); });
        menu.setItemGlyph(likeRow, liked ? "heart-filled" : "heart");
        const size_t nextRow = menu.addItem(tr("Play next"), [this] {
            if (m_owner->onPlayNextRequested)
                m_owner->onPlayNextRequested(row.id);
        });
        menu.setItemGlyph(nextRow, "queue-music");
        if (m_owner->playlistProvider) {
            const auto playlists = m_owner->playlistProvider();
            if (!playlists.empty()) {
                Lingmo::ui::Menu* addMenu = menu.addSubmenu(tr("Add to playlist"));
                for (const auto& playlist : playlists) {
                    const uint64_t playlistId = playlist.first;
                    addMenu->addItem(playlist.second, [this, playlistId] {
                        if (m_owner->onAddToPlaylistRequested)
                            m_owner->onAddToPlaylistRequested(row.id, playlistId);
                    });
                }
            }
        }
        if (m_owner->onRemoveRequested) {
            menu.addSeparator();
            menu.addItem(tr("Remove from list"), [this] {
                if (m_owner->onRemoveRequested)
                    m_owner->onRemoveRequested(row.id);
            });
        }
        menu.popupFor(m_more, 3);
    }

    TrackListView* m_owner = nullptr;
    TrackRow row;
    int index = 0;
    bool m_built = false;
    std::unique_ptr<Lingmo::ui::Menu> m_menu;
    Lingmo::ui::Label* m_index = nullptr;
    Lingmo::ui::ImageView* m_thumb = nullptr;
    Lingmo::ui::Icon* m_note = nullptr;
    Lingmo::ui::Label* m_title = nullptr;
    Lingmo::ui::Label* m_artist = nullptr;
    Lingmo::ui::Label* m_duration = nullptr;
    Lingmo::ui::Icon* m_liked = nullptr;
    Lingmo::ui::RoundImageButton* m_more = nullptr;
};

TrackListView::TrackListView()
{
    setRowHeight(kRowHeight);
    setSpacing(2);
    setMargins({12, 4, 12, 4});
    createItem = [] { return std::make_unique<Row>(); };
    bindItem = [this](Lingmo::ui::View* item, size_t row) {
        static_cast<Row*>(item)->bind(this, m_rows[row], int(row));
    };
}

void TrackListView::setRows(std::vector<TrackRow> rows)
{
    m_rows = std::move(rows);
    setRowCount(m_rows.size());
    reload();
}

} // namespace music
