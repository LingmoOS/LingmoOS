// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The page base and the shared rows/cards the pages compose: a page is a
// View that knows its title and refreshes on activate; NamedRow is the
// clickable row with a coloured icon tile the artist, genre and playlist
// lists share; AlbumCard is the grid tile of the album tab.

#pragma once

#include "base/i18n.h"
#include "ui/view.h"

#include <functional>
#include <string>

namespace Lingmo::ui {
class Icon;
class ImageView;
class Label;
}

namespace music {

class MusicWindow;

class Page : public Lingmo::ui::View
{
public:
    explicit Page(MusicWindow& window)
        : m_window(window)
    {
    }

    // The page's title, shown in the window header.
    virtual std::string title() const = 0;
    // Called when the page becomes the current one, so it can refresh.
    virtual void activate() {}

protected:
    MusicWindow& appWindow() const { return m_window; }

private:
    MusicWindow& m_window;
};

// A row with a coloured icon tile, a title, an optional count and a
// chevron: the artist, genre and playlist rows.
class NamedRow : public Lingmo::ui::View
{
public:
    NamedRow(std::string glyph, Lingmo::ui::Color tileColor, std::string title, std::string subtitle);

    void setSubtitle(std::string subtitle);
    void setSelected(bool selected);

    std::function<void()> onActivated;
    std::function<void()> onContextMenu; // fills and opens the row menu

    Lingmo::ui::SizeF sizeHint() const override { return {0, 52}; }
    bool acceptsPointer() const override { return true; }

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;
    void hoverChanged() override;
    void pointerRelease(const Lingmo::ui::PointerEvent& event) override;

private:
    std::string m_glyph;
    Lingmo::ui::Color m_tileColor;
    Lingmo::ui::Icon* m_icon;
    Lingmo::ui::Label* m_title;
    Lingmo::ui::Label* m_subtitle;
    bool m_selected = false;
    bool m_hovered = false;
};

// The album grid tile: a square cover, the album name and the artist.
class AlbumCard : public Lingmo::ui::View
{
public:
    explicit AlbumCard(std::string coverPath = {});

    void setData(std::string album, std::string artist, std::string coverPath);

    std::function<void()> onActivated;

    Lingmo::ui::SizeF sizeHint() const override { return {150, 196}; }
    bool acceptsPointer() const override { return true; }

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;
    void hoverChanged() override;
    void pointerRelease(const Lingmo::ui::PointerEvent& event) override;

private:
    Lingmo::ui::ImageView* m_cover;
    Lingmo::ui::Icon* m_note;
    Lingmo::ui::Label* m_album;
    Lingmo::ui::Label* m_artist;
    bool m_hovered = false;
};

} // namespace music
