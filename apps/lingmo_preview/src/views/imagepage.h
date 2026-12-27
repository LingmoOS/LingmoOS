// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/thread_pool.h"
#include "base/timer.h"
#include "compat.h"
#include "ui/view.h"
#include "zoomable_image_view.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Lingmo::ui {
class BusyIndicator;
class ImageView;
class Label;
}

// A file as the page shows it, read on a worker.
struct ShownFile
{
    std::string path;
    std::string name;
    std::string mimeType;
    std::string size;
    Lingmo::ui::ImageInfo info;
};

// The zoomable image, and on a fitted one a horizontal two-finger swipe
// that steps once per gesture.
class ImageViewer : public Lingmo::ui::ZoomableImageView
{
public:
    // -1 for the previous image, 1 for the next.
    std::function<void(int step)> onSwipe;

protected:
    bool scroll(const Lingmo::ui::ScrollEvent& event) override;

private:
    double m_swipe = 0;
    bool m_swiped = false;
};

// The current file under the header. An image replaces the one shown once
// it is decoded at the size it is shown at, so the step that brings it
// changes everything in one frame; its neighbours are decoded ahead. A file
// that is not an image gets a card with its icon, name and size.
class ImagePage : public Lingmo::ui::View
{
public:
    ImagePage();
    ~ImagePage() override;

    // Reads the file's header on a worker and decodes it to fit
    // viewportFor(), then shows it; a decode over 300 ms is shown as it goes,
    // with the busy indicator. Before the page was first laid out, its window
    // not on screen yet, the file is shown at once and decodes as it shows.
    void load(const std::string& path);
    // As load(), for the file shown, written over: the new picture takes the
    // shown one's zoom and place.
    void reload(const std::string& path);
    // Decodes these ahead, to fit the page as it is now.
    void preload(const std::vector<std::string>& paths);
    void clear();
    void retranslate();
    // The top this far down lies under the header: the image fits, and the
    // rest centres, below it.
    void setTopInset(double inset);
    // The page's size below the inset.
    Lingmo::ui::SizeF viewport() const;

    // What is on screen; it trails load() while the next image decodes.
    const ShownFile& shown() const { return m_shown; }
    bool showsImage() const { return m_shown.info.readable; }
    ImageViewer* viewer() const { return m_viewer; }

    // The page's size when it shows the image, for the first image, which
    // sizes the window.
    std::function<Lingmo::ui::SizeF(const Lingmo::ui::ImageInfo& info)> viewportFor;
    // What is shown changed, before the frame that shows it.
    std::function<void()> onShown;

protected:
    void layout() override;

private:
    class FileCard;

    void stage(ShownFile file);
    void present(ShownFile file);
    void updateStatus();
    double ratio() const;
    // The image's decode in device pixels when it fits the viewport.
    Lingmo::ui::SizeF fittedPixels(const Lingmo::ui::ImageInfo& info, Lingmo::ui::SizeF viewport) const;
    static bool decodesAhead(const Lingmo::ui::ImageInfo& info);

    ImageViewer* m_viewer;
    Lingmo::ui::BusyIndicator* m_busy;
    Lingmo::ui::Label* m_failed;
    FileCard* m_card;
    // Decode into the image cache: the image staged, and the neighbours.
    Lingmo::ui::ImageView* m_preloader;
    std::vector<Lingmo::ui::ImageView*> m_ahead;
    ShownFile m_shown;
    // The device pixel ratio the shown image was laid out for.
    double m_shownRatio = 1;
    std::optional<ShownFile> m_pending;
    Lingmo::base::Job m_describe;
    std::vector<Lingmo::base::Job> m_aheadJobs;
    Lingmo::base::Timer m_stall;
    Lingmo::base::Timer m_busyDelay;
    bool m_keepsView = false;
    bool m_busyElapsed = false;
    bool m_wasLoading = false;
    // Decodes start from a layout pass, which an unmapped window never runs.
    bool m_laidOut = false;
    double m_topInset = 0;
};
