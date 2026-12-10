// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "photoswindow.h"
#include "globalmenu.h"
#include "editengine.h"
#include "exifreader.h"
#include <base/paths.h>
#include <base/i18n.h>
#include <base/event_loop.h>
#include <base/file_watcher.h>
#include <base/thread_pool.h>
#include <ui/about_dialog.h>
#include <ui/animation.h>
#include <ui/application.h>
#include <ui/button.h>
#include <ui/clipboard.h>
#include <ui/drag.h>
#include <ui/file_chooser.h>
#include <ui/image_view.h>
#include <ui/keys.h>
#include <ui/label.h>
#include <ui/layout.h>
#include <ui/menu.h>
#include <ui/painter.h>
#include <ui/progress_bar.h>
#include <ui/search_field.h>
#include <ui/scroll_view.h>
#include <ui/round_image_button.h>
#include <ui/sidebar.h>
#include <ui/slider.h>
#include <ui/text_field.h>
#include <ui/theme.h>
#include <ui/toast.h>
#include <ui/window.h>
#include <ui/window_header.h>
#include <base/settings.h>
#include <ui/dialog_window.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <ui/icon.h>
#include <ui/row_combo_box.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <system_error>

namespace Photos {
using namespace Lingmo::ui;
using Lingmo::I18n::tr;
namespace {
std::string pageTitle(const std::string& id)
{
    if (id == "photos") return tr("Photos");
    if (id == "recent") return tr("Recently Added");
    if (id == "favorites") return tr("Favorites");
    if (id == "albums") return tr("Albums");
    if (id == "folders") return tr("Folders");
    return tr("Recently Deleted");
}

// User preferences, kept beside the window state in ~/.config/lingmo/photos.conf.
struct Preferences {
    int slideshowSeconds = 5;
    int tileWidth = 150;
};
Preferences loadPreferences()
{
    base::Settings settings(base::paths::lingmoConfig("photos"));
    Preferences preferences;
    preferences.slideshowSeconds = int(settings.intValue("Preferences/slideshowInterval", 5));
    preferences.tileWidth = int(settings.intValue("Preferences/tileWidth", 150));
    preferences.slideshowSeconds = std::clamp(preferences.slideshowSeconds, 2, 60);
    preferences.tileWidth = std::clamp(preferences.tileWidth, 96, 320);
    return preferences;
}
void savePreferences(const Preferences& preferences)
{
    base::Settings settings(base::paths::lingmoConfig("photos"));
    settings.setValue("Preferences/slideshowInterval", preferences.slideshowSeconds);
    settings.setValue("Preferences/tileWidth", preferences.tileWidth);
    settings.sync();
}
int64_t fileModifiedSeconds(const std::filesystem::file_time_type& stamp)
{
    const auto system = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        stamp - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::duration_cast<std::chrono::seconds>(system.time_since_epoch()).count();
}

std::string imageDate(const std::filesystem::file_time_type& stamp)
{
    const auto systemTime = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        stamp - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    const std::time_t value = std::chrono::system_clock::to_time_t(systemTime);
    std::tm local{};
    if (!localtime_r(&value, &local))
        return {};
    std::ostringstream result;
    result << std::put_time(&local, "%Y-%m-%d");
    return result.str();
}

class PhotoTile final : public View {
public:
    PhotoTile(Photo photo, double tileWidth, std::function<void(uint32_t modifiers)> activate, std::function<void(int64_t, PointF)> contextMenu)
        : m_photo(std::move(photo)), m_tileWidth(tileWidth > 0 ? tileWidth : 150),
          m_activate(std::move(activate)), m_contextMenu(std::move(contextMenu)) {
        setTracksHover(true); setCursorShape(CursorShape::Pointer);
        m_image = addChild<ImageView>(m_photo.path); m_image->setThumbnail(true); m_image->setAutoTransform(true); m_image->setFillMode(ImageView::FillMode::PreserveAspectCrop); m_image->setCornerRadius(10);
        m_label = addChild<Label>(m_photo.name); m_label->setElide(Label::Elide::Middle);
    }
    // Tile follows the grid zoom: a wider tile also gets a taller thumbnail.
    SizeF sizeHint() const override { return {m_tileWidth, m_tileWidth * 0.74 + 28}; }
    bool acceptsPointer() const override { return true; }
    // Called after the pointer rests on the tile, and when it leaves it.
    std::function<void(const Photo&, PointF)> onHoverEnter;
    std::function<void()> onHoverLeave;
    void setSelected(bool selected) {
        if (m_selected == selected) return;
        m_selected = selected;
        requestPaint();
    }
protected:
    void layout() override {
        const double imageHeight = std::max(0.0, geometry().height - 28);
        m_image->setGeometry({0, 0, geometry().width, imageHeight});
        m_label->setGeometry({0, imageHeight + 4, geometry().width, 20});
    }
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        const auto fill = m_selected ? theme.highlight.withAlpha(.28)
                                    : (isHovered() ? theme.text.withAlpha(theme.darkMode ? .12 : .07)
                                                   : theme.text.withAlpha(theme.darkMode ? .07 : .035));
        painter.drawSmoothRectangle(localRect(), theme.mediumRadius, fill);
        if (m_selected) {
            // A check dot in the top-right corner marks the picked tiles.
            const RectF dot{geometry().width - 22, 6, 16, 16};
            painter.drawSmoothRectangle(dot, 8, theme.highlight);
        }
    }
    void pointerRelease(const PointerEvent& event) override {
        if (!localRect().contains(event.position))
            return;
        if (event.button == MouseButton::Left && m_activate)
            m_activate(event.modifiers);
        else if (event.button == MouseButton::Right && m_contextMenu)
            m_contextMenu(m_photo.id, mapToWindow(event.position));
    }
    void pointerEnter() override {
        if (onHoverEnter)
            onHoverEnter(m_photo, mapToWindow({geometry().width / 2, 0}));
    }
    void pointerLeave() override {
        if (onHoverLeave)
            onHoverLeave();
    }
private:
    Photo m_photo; double m_tileWidth; std::function<void(uint32_t)> m_activate; std::function<void(int64_t, PointF)> m_contextMenu; ImageView* m_image = nullptr; Label* m_label = nullptr; bool m_selected = false;
};

// A single item inside the viewer's thumbnail strip at the bottom.
class ThumbStripItem final : public View {
public:
    ThumbStripItem(const Photo& photo, std::function<void()> activate,
                   std::function<void(const Photo&, PointF)> contextMenu)
        : m_photo(photo), m_activate(std::move(activate)), m_contextMenu(std::move(contextMenu))
    {
        setTracksHover(true);
        m_image = addChild<ImageView>(photo.path);
        m_image->setThumbnail(true);
        m_image->setAutoTransform(true);
        m_image->setFillMode(ImageView::FillMode::PreserveAspectCrop);
        m_image->setCornerRadius(4);
    }
    SizeF sizeHint() const override { return {64, 44}; }
    void setActive(bool active) {
        if (m_active == active) return;
        m_active = active;
        requestPaint();
    }
protected:
    void layout() override {
        m_image->setGeometry({2, 2, geometry().width - 4, geometry().height - 4});
    }
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        if (m_active) {
            painter.drawSmoothRectangle(localRect(), 4, theme.highlight.withAlpha(.22));
        } else if (isHovered()) {
            painter.drawSmoothRectangle(localRect(), 4, theme.text.withAlpha(.08));
        }
    }
    bool acceptsPointer() const override { return true; }
    void pointerRelease(const PointerEvent& event) override {
        if (!localRect().contains(event.position)) return;
        if (event.button == MouseButton::Left && m_activate) m_activate();
        else if (event.button == MouseButton::Right && m_contextMenu) m_contextMenu(m_photo, mapToWindow(event.position));
    }
private:
    Photo m_photo;
    std::function<void()> m_activate;
    std::function<void(const Photo&, PointF)> m_contextMenu;
    ImageView* m_image = nullptr;
    bool m_active = false;
};

// The crop rectangle over the picture: dimmed surroundings, thirds guides and
// corner handles. Drag a corner to resize, the inside to move the region.
class CropOverlay final : public View {
public:
    // The kept region as fractions of the picture.
    std::function<void(double, double, double, double)> onChanged;

    void setCrop(double x, double y, double w, double h) {
        m_x = std::clamp(x, 0.0, 1.0);
        m_y = std::clamp(y, 0.0, 1.0);
        m_w = std::clamp(w, 0.0, 1.0 - m_x);
        m_h = std::clamp(h, 0.0, 1.0 - m_y);
        requestPaint();
    }
    // Width over height of the kept region; zero for free.
    void setAspect(double aspect) { m_aspect = aspect; }
    bool acceptsPointer() const override { return true; }

protected:
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        const RectF full = localRect();
        const RectF r = cropRect();
        const Color dim{0, 0, 0, 150};
        painter.fillRect({0, 0, full.width, r.y}, dim);
        painter.fillRect({0, r.y + r.height, full.width, std::max(0.0, full.height - r.y - r.height)}, dim);
        painter.fillRect({0, r.y, r.x, r.height}, dim);
        painter.fillRect({r.x + r.width, r.y, std::max(0.0, full.width - r.x - r.width), r.height}, dim);

        const Color guide{255, 255, 255, 70};
        for (int i = 1; i < 3; ++i) {
            painter.drawVerticalLine(r.x + r.width * i / 3.0, r.y, r.height, guide);
            painter.drawHorizontalLine(r.x, r.y + r.height * i / 3.0, r.width, guide);
        }
        painter.drawSmoothRectangle(r, 2, Color{0, 0, 0, 0}, 2, theme.highlight);
        for (const PointF& corner : {PointF{r.x, r.y}, PointF{r.x + r.width, r.y},
                                     PointF{r.x, r.y + r.height}, PointF{r.x + r.width, r.y + r.height}}) {
            painter.drawSmoothRectangle({corner.x - 6, corner.y - 6, 12, 12}, 3,
                                        Color{255, 255, 255, 235}, 2, theme.highlight);
        }
    }
    void pointerPress(const PointerEvent& event) override {
        if (event.button != MouseButton::Left)
            return;
        const RectF r = cropRect();
        constexpr double k = 18;
        const bool left = std::abs(event.position.x - r.x) <= k;
        const bool right = std::abs(event.position.x - (r.x + r.width)) <= k;
        const bool top = std::abs(event.position.y - r.y) <= k;
        const bool bottom = std::abs(event.position.y - (r.y + r.height)) <= k;
        if (left && top) m_mode = Mode::TopLeft;
        else if (right && top) m_mode = Mode::TopRight;
        else if (left && bottom) m_mode = Mode::BottomLeft;
        else if (right && bottom) m_mode = Mode::BottomRight;
        else if (r.contains(event.position)) m_mode = Mode::Move;
        else m_mode = Mode::None;
        m_start = event.position;
        m_startX = m_x; m_startY = m_y; m_startW = m_w; m_startH = m_h;
    }
    void pointerMove(const PointerEvent& event) override {
        if (m_mode == Mode::None)
            return;
        const SizeF size = geometry().size();
        if (size.width <= 0 || size.height <= 0)
            return;
        if (m_mode == Mode::Move) {
            const double dx = (event.position.x - m_start.x) / size.width;
            const double dy = (event.position.y - m_start.y) / size.height;
            setCrop(std::clamp(m_startX + dx, 0.0, 1.0 - m_startW),
                    std::clamp(m_startY + dy, 0.0, 1.0 - m_startH), m_startW, m_startH);
            emitChanged();
            return;
        }
        const double px = std::clamp(event.position.x / size.width, 0.0, 1.0);
        const double py = std::clamp(event.position.y / size.height, 0.0, 1.0);
        double ax = m_startX, ay = m_startY;
        switch (m_mode) {
        case Mode::TopLeft: ax = m_startX + m_startW; ay = m_startY + m_startH; break;
        case Mode::TopRight: ay = m_startY + m_startH; break;
        case Mode::BottomLeft: ax = m_startX + m_startW; break;
        case Mode::BottomRight: break;
        default: return;
        }
        const double dirX = px >= ax ? 1.0 : -1.0;
        const double dirY = py >= ay ? 1.0 : -1.0;
        double w = std::abs(px - ax);
        double h = std::abs(py - ay);
        if (w < .02 || h < .02)
            return;
        if (m_aspect > 0) {
            // Keep the region's pixel aspect: fractions ratio follows the
            // overlay's own shape.
            const double k = m_aspect * size.height / size.width;
            if (w / h > k) h = w / k;
            else w = h * k;
            const double maxW = dirX > 0 ? 1 - ax : ax;
            const double maxH = dirY > 0 ? 1 - ay : ay;
            if (w > maxW) { w = maxW; h = w / k; }
            if (h > maxH) { h = maxH; w = h * k; }
        }
        setCrop(dirX > 0 ? ax : ax - w, dirY > 0 ? ay : ay - h, w, h);
        emitChanged();
    }
    void pointerRelease(const PointerEvent&) override { m_mode = Mode::None; }

private:
    enum class Mode { None, Move, TopLeft, TopRight, BottomLeft, BottomRight };
    RectF cropRect() const {
        return {m_x * geometry().width, m_y * geometry().height,
                m_w * geometry().width, m_h * geometry().height};
    }
    void emitChanged() {
        if (onChanged)
            onChanged(m_x, m_y, m_w, m_h);
    }

    double m_x = 0, m_y = 0, m_w = 1, m_h = 1;
    double m_aspect = 0;
    Mode m_mode = Mode::None;
    PointF m_start;
    double m_startX = 0, m_startY = 0, m_startW = 1, m_startH = 1;
};

// A luminance histogram of the picture, drawn from a small decode so opening
// the info panel stays quick.
class HistogramView final : public View {
public:
    HistogramView() {
        setLayoutHints({.fillWidth = true, .preferredHeight = 72});
        m_bins.fill(0);
    }
    void setFromPath(const std::string& path) {
        m_bins.fill(0);
        m_total = 0;
        if (!path.empty()) {
            GError* error = nullptr;
            GdkPixbuf* pixbuf = gdk_pixbuf_new_from_file_at_scale(path.c_str(), 256, 256, TRUE, &error);
            if (pixbuf) {
                const int width = gdk_pixbuf_get_width(pixbuf);
                const int height = gdk_pixbuf_get_height(pixbuf);
                const int channels = gdk_pixbuf_get_n_channels(pixbuf);
                const int stride = gdk_pixbuf_get_rowstride(pixbuf);
                const guchar* pixels = gdk_pixbuf_get_pixels(pixbuf);
                for (int y = 0; y < height; ++y) {
                    const guchar* row = pixels + y * stride;
                    for (int x = 0; x < width; ++x) {
                        const guchar* pixel = row + x * channels;
                        const double luminance = (.2126 * pixel[0] + .7152 * pixel[1] + .0722 * pixel[2]) / 255.0;
                        const size_t bin = std::min<size_t>(size_t(luminance * kBins), kBins - 1);
                        m_bins[bin] += 1;
                        ++m_total;
                    }
                }
                g_object_unref(pixbuf);
            } else if (error) {
                g_error_free(error);
            }
        }
        requestPaint();
    }
    SizeF sizeHint() const override { return {240, 72}; }
protected:
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        const RectF rect = localRect();
        painter.drawSmoothRectangle(rect, theme.mediumRadius, theme.text.withAlpha(theme.darkMode ? .06 : .04));
        if (m_total == 0)
            return;
        double peak = 0;
        for (double value : m_bins)
            peak = std::max(peak, value);
        if (peak <= 0)
            return;
        constexpr double inset = 6, gap = 1;
        const double barWidth = std::max(1.0, (rect.width - inset * 2 - gap * (kBins - 1)) / kBins);
        const double usableHeight = std::max(0.0, rect.height - inset * 2);
        for (size_t i = 0; i < kBins; ++i) {
            const double barHeight = usableHeight * (m_bins[i] / peak);
            painter.fillRect({inset + i * (barWidth + gap), inset + usableHeight - barHeight, barWidth, barHeight},
                             theme.highlight.withAlpha(.78));
        }
    }
private:
    static constexpr size_t kBins = 64;
    std::array<double, kBins> m_bins;
    size_t m_total = 0;
};

class Viewer final : public View {
public:
    Viewer(std::function<void(bool)> slideShow, std::function<void(bool)> flipChanged,
           std::function<std::string(const std::string&, const EditParams&)> exportCopy,
           std::function<void(int)> navigate, std::function<void(bool)> infoToggle,
           std::function<void()> copyImage, std::function<void()> openInFolder,
           std::function<void(const Photo&, PointF)> showTileMenu)
        : m_slideShow(std::move(slideShow)), m_flipChanged(std::move(flipChanged)),
          m_exportCopy(std::move(exportCopy)), m_navigate(std::move(navigate)),
          m_infoToggle(std::move(infoToggle)), m_copyImage(std::move(copyImage)),
          m_openInFolder(std::move(openInFolder)), m_showTileMenu(std::move(showTileMenu))
    {
        setTracksHover(true);

        // ImageBox: clips children so ImageView's zoom/pan transform never
        // bleeds into the window header or thumbnail strip below.
        m_imageBox = addChild<View>();
        m_imageBox->setClipsChildren(true);

        m_image = m_imageBox->addChild<ImageView>();
        m_image->setFillMode(ImageView::FillMode::PreserveAspectFit);
        m_image->setAutoTransform(true);
        m_imageError = m_imageBox->addChild<Label>(tr("Could not load image"));
        m_imageError->setVisible(false);
        m_cropOverlay = m_imageBox->addChild<CropOverlay>();
        m_cropOverlay->setVisible(false);
        m_cropOverlay->onChanged = [this](double x, double y, double w, double h) {
            if (!m_cropDirty) {
                pushUndo();
                m_cropDirty = true;
            }
            m_cropX = x; m_cropY = y; m_cropW = w; m_cropH = h;
        };
        m_image->onStatusChanged = [this](ImageView::Status status) {
            m_imageError->setVisible(status == ImageView::Status::Error);
            requestLayout();
        };

        // Overlay zoom level label
        m_zoomLabel = addChild<Label>("100%");
        m_zoomLabel->setFontSize(11);
        m_zoomLabel->setColor(ColorId::DisabledText);

        // Editing controls (editor bar): filter presets above, adjustments below.
        m_editor = addChild<Column>(); m_editor->setSpacing(6); m_editor->setMargins({16, 6, 16, 6});
        m_filterBar = m_editor->addChild<Row>(); m_filterBar->setSpacing(6);
        auto* filterLabel = m_filterBar->addChild<Label>(tr("Filters")); filterLabel->setFontSize(11); filterLabel->setColor(ColorId::DisabledText); filterLabel->setVerticallyCentered(true);
        addFilterPreset(tr("Original"), {});
        addFilterPreset(tr("Vivid"), {.brightness = .05, .contrast = .20, .saturation = .35});
        addFilterPreset(tr("Warm"), {.saturation = .10, .temperature = .25});
        addFilterPreset(tr("Cool"), {.temperature = -.25});
        addFilterPreset(tr("Mono"), {.saturation = -1});
        addFilterPreset(tr("Fade"), {.brightness = .08, .contrast = -.25, .saturation = -.20});
        auto* cropButton = m_filterBar->addChild<Button>(tr("Crop")); cropButton->setToolTip(tr("Crop Photo")); cropButton->onClicked = [this] { setCropping(!m_cropping); };
        m_filterBar->addStretch();
        m_undoButton = m_filterBar->addChild<RoundImageButton>("", 28); m_undoButton->setSource("edit-undo"); m_undoButton->setIconMargins(5); m_undoButton->setToolTip(tr("Undo (Ctrl+Z)")); m_undoButton->onClicked = [this] { undo(); };
        m_redoButton = m_filterBar->addChild<RoundImageButton>("", 28); m_redoButton->setSource("edit-redo"); m_redoButton->setIconMargins(5); m_redoButton->setToolTip(tr("Redo (Ctrl+Shift+Z)")); m_redoButton->onClicked = [this] { redo(); };
        m_adjustBar = m_editor->addChild<Row>(); m_adjustBar->setSpacing(10);
        m_brightness = addSlider(tr("Brightness"), -1, 1, 0);
        m_contrast = addSlider(tr("Contrast"), -1, 1, 0);
        m_saturation = addSlider(tr("Saturation"), -1, 1, 0);
        m_temperature = addSlider(tr("Temperature"), -1, 1, 0);
        m_adjustBar->addStretch();
        auto* rotate = m_adjustBar->addChild<Button>(tr("Rotate 90°")); rotate->setToolTip(tr("Rotate 90°")); rotate->onClicked = [this] { pushUndo(); m_rotation = (m_rotation + 1) % 4; m_rotationLabel->setText(std::to_string(m_rotation * 90) + "°"); updateUndoButtons(); };
        m_rotationLabel = m_adjustBar->addChild<Label>("0°"); m_rotationLabel->setColor(ColorId::DisabledText);
        auto* reset = m_adjustBar->addChild<Button>(tr("Reset Adjustments")); reset->onClicked = [this] { resetAdjustments(true); };
        auto* save = m_adjustBar->addChild<Button>(tr("Save Copy")); save->onClicked = [this] { if (m_exportCopy && !m_path.empty()) m_saveStatus->setText(m_exportCopy(m_path, editParams())); };
        m_saveStatus = m_adjustBar->addChild<Label>(); m_saveStatus->setColor(ColorId::DisabledText); m_saveStatus->setLayoutHints({.fillWidth = true});
        m_editor->setVisible(false);
        updateUndoButtons();

        // Crop bar: ratio choices plus apply/cancel, shown only in crop mode.
        m_cropBar = addChild<Row>(); m_cropBar->setSpacing(6); m_cropBar->setVisible(false);
        auto* cropTitle = m_cropBar->addChild<Label>(tr("Aspect Ratio")); cropTitle->setFontSize(11); cropTitle->setColor(ColorId::DisabledText); cropTitle->setVerticallyCentered(true);
        addCropRatio(tr("Free"), 0);
        addCropRatio("1:1", 1.0);
        addCropRatio("4:3", 4.0 / 3.0);
        addCropRatio("16:9", 16.0 / 9.0);
        m_cropBar->addStretch();
        auto* cropApply = m_cropBar->addChild<Button>(tr("Apply")); cropApply->onClicked = [this] { setCropping(false); };
        auto* cropCancel = m_cropBar->addChild<Button>(tr("Cancel")); cropCancel->onClicked = [this] { cancelCrop(); };

        m_thumbsScroll = addChild<ScrollView>();
        m_thumbsRow = m_thumbsScroll->setContent<Row>();
        m_thumbsRow->setSpacing(6);
        m_thumbsRow->setMargins({8, 6, 8, 6});
        m_thumbsScroll->setVisible(true); // always shown

        // Right-side EXIF info panel (initially hidden)
        m_infoPanel = addChild<Column>();
        m_infoPanel->setSpacing(8);
        m_infoPanel->setMargins({12, 16, 12, 16});
        m_infoPanel->setVisible(false);
        auto* infoTitle = m_infoPanel->addChild<Label>(tr("Image Info"));
        infoTitle->setFontSize(14);
        infoTitle->setWeight(600);
        m_infoContent = m_infoPanel->addChild<Column>();
        m_infoContent->setSpacing(4);
        m_infoContent->setLayoutHints({.fillWidth = true});
    }

    // Opens the keyboard shortcut help, from `?`.
    std::function<void()> onShortcuts;
    // Renames the shown photo, from F2.
    std::function<void()> onRename;

    void setPhoto(const Photo& photo)
    {
        m_path = photo.path;
        m_currentPhoto = photo;
        m_image->setSource(photo.path);
        resetAdjustments();
        m_undoStack.clear();
        m_redoStack.clear();
        m_pendingUndo.reset();
        m_cropDirty = false;
        setCropping(false);
        updateUndoButtons();
        m_zoom = 1;
        m_panX = m_panY = 0;
        m_flipped = false;
        updateTransform();
        updateZoomLabel();
        refreshThumbs();
        refreshInfoPanel();
        if (m_flipChanged) m_flipChanged(false);
    }

    // Called by the parent when the list of visible photos changes, so we
    // can rebuild the thumbnail strip. Index is the currently active one.
    void setPhotoList(const std::vector<Photo>& photos, size_t currentIndex)
    {
        m_photoList = photos;
        m_currentIndex = currentIndex;
        refreshThumbs();
    }

    void setEditing(bool editing) {
        m_editing = editing;
        if (!editing)
            setCropping(false);
        m_editor->setVisible(editing);
        m_saveStatus->setText(editing ? tr("Changes are applied when saving a copy.") : "");
        requestLayout();
        requestPaint();
    }

    void setInfoPanelVisible(bool visible) {
        m_infoPanelVisible = visible;
        m_infoPanel->setVisible(visible);
        if (visible)
            refreshInfoPanel();
        requestLayout();
    }
    bool isInfoPanelVisible() const { return m_infoPanelVisible; }

    void zoomOut() { if (!m_cropping) setZoom(m_zoom - .15); }
    void zoomIn() { if (!m_cropping) setZoom(m_zoom + .15); }
    void resetZoom() { m_panX = m_panY = 0; setZoom(1); }
    void flip() { if (m_cropping) return; m_flipped = !m_flipped; updateTransform(); if (m_flipChanged) m_flipChanged(m_flipped); }
    bool isFlipped() const { return m_flipped; }
    bool isSlideShowActive() const { return m_sliding; }
    void toggleSlideShow() { setSlideShow(!m_sliding); }
    void setSlideShow(bool enabled) { m_sliding = enabled; if (m_slideShow) m_slideShow(enabled); }
    EditParams editParams() const { return {m_brightness->value(), m_contrast->value(), m_saturation->value(), m_temperature->value(), m_rotation, m_flipped, m_cropX, m_cropY, m_cropW, m_cropH}; }

    // Pointer interactions for pan when zoomed in.
    void pointerPress(const PointerEvent& event) override {
        if (event.button == MouseButton::Left && m_zoom > 1.02) {
            m_panning = true;
            m_lastPanPos = event.position;
            setCursorShape(CursorShape::Grabbing);
        }
    }
    void pointerRelease(const PointerEvent& event) override {
        if (m_panning && event.button == MouseButton::Left) {
            m_panning = false;
            setCursorShape(m_zoom > 1.02 ? CursorShape::Grab : CursorShape::Default);
        } else if (event.button == MouseButton::Right) {
            // Let parent handle via the menu callback.
            if (m_showTileMenu) m_showTileMenu(m_currentPhoto, mapToWindow(event.position));
        }
    }
    void pointerMove(const PointerEvent& event) override {
        if (m_panning) {
            m_panX += event.position.x - m_lastPanPos.x;
            m_panY += event.position.y - m_lastPanPos.y;
            m_lastPanPos = event.position;
            updateTransform();
        }
    }
    bool scroll(const ScrollEvent& event) override {
        // Zoom with wheel.
        if (event.deltaY < 0) zoomIn();
        else if (event.deltaY > 0) zoomOut();
        return true;
    }

    bool keyPress(const KeyEvent& event) override {
        using namespace Lingmo::ui::key;
        auto mods = event.modifiers;
        // Ctrl +/- for zoom
        if (mods & ControlModifier) {
            if (event.key == '+' || event.key == '=') { zoomIn(); return true; }
            if (event.key == '-' || event.key == '_') { zoomOut(); return true; }
            if (event.key == '0') { resetZoom(); return true; }
            if (event.key == 'c' || event.key == 'C') { if (m_copyImage) m_copyImage(); return true; }
            if (event.key == 'z' || event.key == 'Z') { if (mods & ShiftModifier) redo(); else undo(); return true; }
            if (event.key == 'y' || event.key == 'Y') { redo(); return true; }
        }
        if (event.key == Left) { if (m_navigate) m_navigate(-1); return true; }
        if (event.key == Right) { if (m_navigate) m_navigate(1); return true; }
        if (event.key == Up) { zoomIn(); return true; }
        if (event.key == Down) { zoomOut(); return true; }
        if (event.key == Home) { if (m_navigate) m_navigate(-9999); return true; }
        if (event.key == End) { if (m_navigate) m_navigate(9999); return true; }
        if (event.key == Space) { toggleSlideShow(); return true; }
        if (event.key == 'f' || event.key == 'F') { if (window()) { window()->setFullScreen(!window()->states().fullScreen); } return true; }
        if (event.key == 'e' || event.key == 'E') { /* parent handles edit toggle via menuAction */ return false; }
        if (event.key == 'i' || event.key == 'I') { if (m_infoToggle) m_infoToggle(!m_infoPanelVisible); return true; }
        if (event.key == 'r' || event.key == 'R') { flip(); return true; }
        if (event.key == 'o' || event.key == 'O') { if (m_openInFolder) m_openInFolder(); return true; }
        if (event.key == '?') { if (onShortcuts) onShortcuts(); return true; }
        if (event.key == 0xffbf) { if (onRename) onRename(); return true; } // F2
        if (event.key == Escape) { if (window() && window()->states().fullScreen) window()->setFullScreen(false); return true; }
        return false;
    }

protected:
    void layout() override {
        const double editorH = m_editing ? 108 : 0;
        const double thumbsH = 56;
        const double infoW = m_infoPanelVisible ? 280 : 0;
        const double innerLeft = 8, innerRight = 8 + infoW;
        const double innerTop = 18 + editorH;
        const double innerBottom = 18 + thumbsH;
        const auto rect = geometry();

        // Editor at top
        m_editor->setGeometry({innerLeft + 16, 10, std::max(0.0, rect.width - innerLeft - innerRight - 32), editorH});

        // ImageBox: fixed-size container that clips all overflow from
        // ImageView's zoom/pan transform.
        const RectF imgBoxGeom{innerLeft + 16, innerTop,
                               std::max(0.0, rect.width - innerLeft - innerRight - 32),
                               std::max(0.0, rect.height - innerTop - innerBottom)};
        m_imageBox->setGeometry(imgBoxGeom);

        // ImageView inside ImageBox — local coords, origin at (0,0)
        m_image->setGeometry({0, 0, imgBoxGeom.width, imgBoxGeom.height});
        m_imageError->setGeometry({0, imgBoxGeom.height / 2 - 18, imgBoxGeom.width, 36});

        // The crop overlay covers exactly the displayed picture (zoom is reset
        // to 1 while cropping), so its fractions map straight to pixels.
        if (imgBoxGeom.width > 0 && imgBoxGeom.height > 0) {
            const SizeF natural = m_image->sizeHint();
            double picW = natural.width, picH = natural.height;
            if (picW <= 0 || picH <= 0) { picW = imgBoxGeom.width; picH = imgBoxGeom.height; }
            const double fit = std::min(imgBoxGeom.width / picW, imgBoxGeom.height / picH);
            const double shownW = std::max(0.0, picW * fit), shownH = std::max(0.0, picH * fit);
            m_cropOverlay->setGeometry({(imgBoxGeom.width - shownW) / 2, (imgBoxGeom.height - shownH) / 2,
                                        shownW, shownH});
        }

        // Crop bar sits just above the thumbnail strip.
        m_cropBar->setGeometry({(rect.width - 460) / 2, rect.height - innerBottom - 48, 460, 36});

        // Source size hint for ImageView decode
        m_image->setSourceSize({imgBoxGeom.width - 16, imgBoxGeom.height - 16});

        // Zoom level in bottom-right of image area
        m_zoomLabel->setGeometry({rect.width - innerRight - 60, rect.height - innerBottom + 4,
                                  52, 18});

        // Thumbnails at bottom
        m_thumbsScroll->setGeometry({innerLeft + 8, rect.height - innerBottom + 8,
                                     std::max(0.0, rect.width - innerLeft - innerRight - 16), thumbsH - 8});

        // Right info panel
        if (m_infoPanelVisible)
            m_infoPanel->setGeometry({rect.width - infoW - 4, innerTop - 8, infoW,
                                      std::max(0.0, rect.height - innerTop - innerBottom + 8)});

        // Re-clamp pan in case the viewport or picture size changed.
        updateTransform();
    }

    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        painter.fillRect(localRect(), theme.background);
        if (m_editing)
            painter.drawSmoothRectangle({24, 10, std::max(0.0, geometry().width - 32 - (m_infoPanelVisible ? 280 : 0)), 68},
                                        theme.mediumRadius, theme.secondBackground);
        painter.drawSmoothRectangle({0, geometry().height - 56, geometry().width - (m_infoPanelVisible ? 284 : 0), 56},
                                    0, theme.secondBackground.withAlpha(.4));
        if (m_infoPanelVisible)
            painter.drawSmoothRectangle({geometry().width - 284, 0, 284, geometry().height},
                                        0, theme.secondBackground.withAlpha(.7));
    }

private:
    void refreshThumbs() {
        // Clear existing thumbs
        while (!m_thumbsRow->children().empty())
            m_thumbsRow->takeChild(m_thumbsRow->children().front().get());
        m_thumbsItems.clear();
        if (m_photoList.empty()) return;
        for (size_t i = 0; i < m_photoList.size(); ++i) {
            const auto& photo = m_photoList[i];
            auto* item = m_thumbsRow->addChild<ThumbStripItem>(
                photo,
                [this, i] { if (m_navigate) m_navigate(int(i) - int(m_currentIndex)); },
                [this](const Photo& p, PointF pos) { if (m_showTileMenu) m_showTileMenu(p, pos); });
            item->setActive(i == m_currentIndex);
            m_thumbsItems.push_back(item);
        }
    }

    void refreshInfoPanel() {
        while (!m_infoContent->children().empty())
            m_infoContent->takeChild(m_infoContent->children().front().get());
        if (m_currentPhoto.path.empty()) return;

        auto* fileRow = infoRow(tr("File"), m_currentPhoto.name);
        infoRow(tr("Format"), m_currentPhoto.format.empty() ? "-" : m_currentPhoto.format);
        if (m_currentPhoto.width > 0 && m_currentPhoto.height > 0)
            infoRow(tr("Dimensions"), std::to_string(m_currentPhoto.width) + " × " + std::to_string(m_currentPhoto.height));
        if (m_currentPhoto.bytes > 0) {
            std::string size;
            const auto b = double(m_currentPhoto.bytes);
            if (b >= 1073741824) size = std::to_string(b / 1073741824).substr(0, 4) + " GB";
            else if (b >= 1048576) size = std::to_string(b / 1048576).substr(0, 4) + " MB";
            else if (b >= 1024) size = std::to_string(b / 1024).substr(0, 4) + " KB";
            else size = std::to_string(int64_t(b)) + " B";
            infoRow(tr("Size"), size);
        }
        if (!m_currentPhoto.captured.empty())
            infoRow(tr("Date Added"), m_currentPhoto.captured);
        if (m_currentPhoto.favorite)
            infoRow(tr("Favorite"), tr("Yes"));
        if (m_currentPhoto.trashed)
            infoRow(tr("Trashed"), tr("Yes"));

        // The histogram is only built while the panel is open: it decodes the file.
        if (m_infoPanelVisible) {
            m_infoContent->addChild<Label>(tr("Histogram"))->setColor(ColorId::DisabledText);
            m_infoContent->addChild<HistogramView>()->setFromPath(m_currentPhoto.path);
        }

        // Tell "this file has no EXIF" apart from "metadata support missing".
        if (!isMetadataReaderAvailable()) {
            auto* hint = m_infoContent->addChild<Label>(tr("EXIF metadata unavailable (python3 and Pillow are required)"));
            hint->setColor(ColorId::DisabledText);
            hint->setFontSize(11);
            hint->setWrap(true);
            hint->setLayoutHints({.fillWidth = true});
            requestLayout();
            return;
        }

        // Read EXIF on a background thread.
        std::string path = m_currentPhoto.path;
        auto loop = base::EventLoop::current()->handle();
        base::ThreadPool::global().post([this, path = std::move(path), loop] {
            auto meta = readPhotoMetadata(path);
            loop.post([this, meta = std::move(meta)] {
                if (!meta) return;
                // Guard by file path match (photo may have changed).
                std::vector<std::pair<std::string, std::string>> rows;
                if (meta->camera) rows.push_back({tr("Camera"), *meta->camera});
                if (meta->lens) rows.push_back({tr("Lens"), *meta->lens});
                if (meta->timestamp) rows.push_back({tr("Taken"), *meta->timestamp});
                if (meta->aperture) {
                    std::ostringstream oss; oss << "f/" << std::fixed << std::setprecision(1) << *meta->aperture;
                    rows.push_back({tr("Aperture"), oss.str()});
                }
                if (meta->shutterSpeed) {
                    std::ostringstream oss;
                    if (*meta->shutterSpeed >= 1) oss << std::fixed << std::setprecision(1) << *meta->shutterSpeed << " s";
                    else oss << "1/" << std::round(1.0 / *meta->shutterSpeed) << " s";
                    rows.push_back({tr("Shutter"), oss.str()});
                }
                if (meta->iso) rows.push_back({"ISO", std::to_string(*meta->iso)});
                if (meta->focalLength) {
                    std::ostringstream oss; oss << std::fixed << std::setprecision(1) << *meta->focalLength << " mm";
                    rows.push_back({tr("Focal"), oss.str()});
                }
                if (meta->flash) rows.push_back({tr("Flash"), *meta->flash});
                if (meta->gpsLatitude && meta->gpsLongitude) {
                    std::ostringstream oss; oss << std::fixed << std::setprecision(4)
                        << *meta->gpsLatitude << ", " << *meta->gpsLongitude;
                    rows.push_back({tr("GPS"), oss.str()});
                }
                for (const auto& [k, v] : rows) {
                    auto* row = m_infoContent->addChild<Row>();
                    row->setLayoutHints({.fillWidth = true});
                    auto* name = row->addChild<Label>(k + ":");
                    name->setColor(ColorId::DisabledText);
                    name->setLayoutHints({.preferredWidth = 80});
                    auto* val = row->addChild<Label>(v);
                    val->setElide(Label::Elide::Middle);
                    val->setLayoutHints({.fillWidth = true});
                }
                requestLayout();
            });
        });
    }

    Row* infoRow(const std::string& name, const std::string& value) {
        auto* row = m_infoContent->addChild<Row>();
        row->setLayoutHints({.fillWidth = true});
        auto* label = row->addChild<Label>(name + ":");
        label->setColor(ColorId::DisabledText);
        label->setLayoutHints({.preferredWidth = 80});
        auto* valueLbl = row->addChild<Label>(value);
        valueLbl->setElide(Label::Elide::Middle);
        valueLbl->setLayoutHints({.fillWidth = true});
        return row;
    }

    // Edits are undoable: a snapshot of the adjustments is kept before each
    // change, up to kUndoLimit steps.
    static constexpr size_t kUndoLimit = 20;
    bool sameState(const EditParams& a, const EditParams& b) const {
        return a.brightness == b.brightness && a.contrast == b.contrast &&
               a.saturation == b.saturation && a.temperature == b.temperature &&
               a.rotation == b.rotation && a.flipped == b.flipped &&
               a.cropX == b.cropX && a.cropY == b.cropY && a.cropW == b.cropW && a.cropH == b.cropH;
    }
    void pushUndo() {
        EditParams state = editParams();
        if (!m_undoStack.empty() && sameState(m_undoStack.back(), state))
            return;
        m_undoStack.push_back(state);
        if (m_undoStack.size() > kUndoLimit)
            m_undoStack.erase(m_undoStack.begin());
        m_redoStack.clear();
        updateUndoButtons();
    }
    void applyState(const EditParams& state) {
        m_brightness->setValue(state.brightness);
        m_contrast->setValue(state.contrast);
        m_saturation->setValue(state.saturation);
        m_temperature->setValue(state.temperature);
        m_rotation = ((state.rotation % 4) + 4) % 4;
        m_rotationLabel->setText(std::to_string(m_rotation * 90) + "°");
        m_flipped = state.flipped;
        m_cropX = state.cropX; m_cropY = state.cropY; m_cropW = state.cropW; m_cropH = state.cropH;
        if (m_cropOverlay)
            m_cropOverlay->setCrop(m_cropX, m_cropY, m_cropW, m_cropH);
        updateTransform();
        if (m_flipChanged) m_flipChanged(m_flipped);
        updateUndoButtons();
    }
    void undo() {
        if (m_undoStack.empty())
            return;
        m_redoStack.push_back(editParams());
        const EditParams state = m_undoStack.back();
        m_undoStack.pop_back();
        applyState(state);
    }
    void redo() {
        if (m_redoStack.empty())
            return;
        m_undoStack.push_back(editParams());
        const EditParams state = m_redoStack.back();
        m_redoStack.pop_back();
        applyState(state);
    }
    void updateUndoButtons() {
        if (m_undoButton) m_undoButton->setEnabled(!m_undoStack.empty());
        if (m_redoButton) m_redoButton->setEnabled(!m_redoStack.empty());
    }
    void resetAdjustments(bool recordUndo = false) {
        if (recordUndo) pushUndo();
        m_brightness->setValue(0);
        m_contrast->setValue(0);
        m_saturation->setValue(0);
        m_temperature->setValue(0);
        m_rotation = 0;
        m_rotationLabel->setText("0°");
        m_flipped = false;
        m_cropX = m_cropY = 0;
        m_cropW = m_cropH = 1;
        if (m_cropOverlay)
            m_cropOverlay->setCrop(0, 0, 1, 1);
        updateTransform();
        updateUndoButtons();
    }
    void setCropping(bool enabled) {
        if (m_cropping == enabled)
            return;
        m_cropping = enabled;
        if (enabled) {
            m_cropDirty = false;
            m_cropAspect = 0;
            m_cropBackup[0] = m_cropX; m_cropBackup[1] = m_cropY;
            m_cropBackup[2] = m_cropW; m_cropBackup[3] = m_cropH;
            m_cropOverlay->setAspect(0);
            m_cropOverlay->setCrop(m_cropX, m_cropY, m_cropW, m_cropH);
            resetZoom();
            m_cropOverlay->setVisible(true);
            m_cropBar->setVisible(true);
        } else {
            m_cropOverlay->setVisible(false);
            m_cropBar->setVisible(false);
        }
        requestLayout();
        requestPaint();
    }
    void cancelCrop() {
        if (!m_cropping)
            return;
        m_cropX = m_cropBackup[0]; m_cropY = m_cropBackup[1];
        m_cropW = m_cropBackup[2]; m_cropH = m_cropBackup[3];
        if (m_cropDirty && !m_undoStack.empty() && sameState(m_undoStack.back(), editParams()))
            m_undoStack.pop_back();
        m_cropDirty = false;
        setCropping(false);
        updateUndoButtons();
    }
    void addCropRatio(const std::string& name, double aspect) {
        auto* button = m_cropBar->addChild<Button>(name);
        button->onClicked = [this, aspect] {
            double w = 1, h = 1;
            if (aspect > 0) {
                const SizeF size = m_cropOverlay->geometry().size();
                const double k = size.width > 0 && size.height > 0
                                     ? aspect * size.height / size.width
                                     : aspect;
                if (k >= 1) h = 1 / k; else w = k;
            }
            const double x = (1 - w) / 2, y = (1 - h) / 2;
            if (m_cropAspect == aspect && m_cropX == x && m_cropY == y && m_cropW == w && m_cropH == h)
                return;
            if (!m_cropDirty) {
                pushUndo();
                m_cropDirty = true;
            }
            m_cropAspect = aspect;
            m_cropX = x; m_cropY = y; m_cropW = w; m_cropH = h;
            m_cropOverlay->setAspect(aspect);
            m_cropOverlay->setCrop(x, y, w, h);
        };
    }
    void setZoom(double value) { m_zoom = std::clamp(value, .1, 8.0); updateTransform(); updateZoomLabel(); }
    void updateZoomLabel() {
        std::ostringstream oss;
        oss << std::round(m_zoom * 100) << "%";
        m_zoomLabel->setText(oss.str());
    }
    void updateTransform() {
        if (!m_image || !m_imageBox) return;

        // The ImageBox is the real clipping viewport; ImageView lives inside
        // it with geometry (0,0,w,h) — same size as the box.
        const SizeF viewSize = m_imageBox->geometry().size();
        if (viewSize.width <= 0 || viewSize.height <= 0) {
            m_image->setTransform({{m_panX, m_panY}, (m_flipped ? -1 : 1) * m_zoom});
            return;
        }

        const SizeF natural = m_image->sizeHint();
        double aspectW = natural.width, aspectH = natural.height;
        if (aspectW <= 0 || aspectH <= 0) {
            aspectW = aspectH = 1.0;
        }

        const double scaleFit = std::min(viewSize.width / aspectW, viewSize.height / aspectH);
        const double baseW = aspectW * scaleFit;
        const double baseH = aspectH * scaleFit;

        const double shownW = baseW * m_zoom;
        const double shownH = baseH * m_zoom;

        const double maxPanX = shownW > viewSize.width ? (shownW - viewSize.width) / 2.0 : 0.0;
        const double maxPanY = shownH > viewSize.height ? (shownH - viewSize.height) / 2.0 : 0.0;

        m_panX = std::clamp(m_panX, -maxPanX, maxPanX);
        m_panY = std::clamp(m_panY, -maxPanY, maxPanY);

        m_image->setTransform({{m_panX, m_panY}, (m_flipped ? -1 : 1) * m_zoom});
    }

    void addFilterPreset(const std::string& name, const EditParams& preset) {
        auto* button = m_filterBar->addChild<Button>(name);
        button->onClicked = [this, preset] {
            // A filter only changes the colour grade; crop, rotation and flip
            // that the user already set stay in place.
            EditParams state = editParams();
            state.brightness = preset.brightness;
            state.contrast = preset.contrast;
            state.saturation = preset.saturation;
            state.temperature = preset.temperature;
            if (sameState(editParams(), state))
                return;
            pushUndo();
            applyState(state);
        };
    }
    Slider* addSlider(const std::string& title, double from, double to, double value) {
        auto* group = m_adjustBar->addChild<Column>();
        group->setSpacing(2);
        group->setLayoutHints({.fillWidth = true});
        auto* label = group->addChild<Label>(title);
        label->setFontSize(11);
        label->setColor(ColorId::DisabledText);
        auto* slider = group->addChild<Slider>();
        slider->setRange(from, to);
        slider->setValue(value);
        slider->setValueToolTip([title](double v) { return title + ": " + std::to_string(v); });
        // Snapshot the values a drag starts from, so it is one undo step.
        slider->onPressedChanged = [this, slider] {
            if (slider->isPressed()) {
                m_pendingUndo = editParams();
            } else if (m_pendingUndo) {
                if (!sameState(*m_pendingUndo, editParams())) {
                    m_undoStack.push_back(*m_pendingUndo);
                    if (m_undoStack.size() > kUndoLimit)
                        m_undoStack.erase(m_undoStack.begin());
                    m_redoStack.clear();
                }
                m_pendingUndo.reset();
                updateUndoButtons();
            }
        };
        return slider;
    }

    std::function<void(bool)> m_slideShow;
    std::function<void(bool)> m_flipChanged;
    std::function<std::string(const std::string&, const EditParams&)> m_exportCopy;
    std::function<void(int)> m_navigate;
    std::function<void(bool)> m_infoToggle;
    std::function<void()> m_copyImage;
    std::function<void()> m_openInFolder;
    std::function<void(const Photo&, PointF)> m_showTileMenu;

    View* m_imageBox = nullptr;
    ImageView* m_image = nullptr;
    Label* m_imageError = nullptr;
    CropOverlay* m_cropOverlay = nullptr;
    Row* m_cropBar = nullptr;
    bool m_cropping = false, m_cropDirty = false;
    double m_cropX = 0, m_cropY = 0, m_cropW = 1, m_cropH = 1, m_cropAspect = 0;
    double m_cropBackup[4] = {0, 0, 1, 1};
    Label* m_zoomLabel = nullptr;
    Column* m_editor = nullptr;
    Row* m_filterBar = nullptr;
    Row* m_adjustBar = nullptr;
    RoundImageButton *m_undoButton = nullptr, *m_redoButton = nullptr;
    Label* m_rotationLabel = nullptr;
    Label* m_saveStatus = nullptr;
    Slider *m_brightness = nullptr, *m_contrast = nullptr, *m_saturation = nullptr, *m_temperature = nullptr;
    std::vector<EditParams> m_undoStack, m_redoStack;
    std::optional<EditParams> m_pendingUndo;

    ScrollView* m_thumbsScroll = nullptr;
    Row* m_thumbsRow = nullptr;
    std::vector<ThumbStripItem*> m_thumbsItems;

    Column* m_infoPanel = nullptr;
    Column* m_infoContent = nullptr;
    bool m_infoPanelVisible = false;

    std::string m_path;
    Photo m_currentPhoto;
    std::vector<Photo> m_photoList;
    size_t m_currentIndex = 0;

    int m_rotation = 0;
    double m_zoom = 1;
    double m_panX = 0;
    double m_panY = 0;
    bool m_flipped = false, m_sliding = false, m_editing = false;
    bool m_panning = false;
    PointF m_lastPanPos;
};

// A floating card with a larger preview, shown after the pointer rests on a
// grid tile. It takes no input; the grid tile underneath keeps the hover.
class HoverPreview final : public View {
public:
    HoverPreview() {
        m_image = addChild<ImageView>();
        m_image->setFillMode(ImageView::FillMode::PreserveAspectFit);
        m_image->setAutoTransform(true);
        m_image->setCornerRadius(8);
        m_label = addChild<Label>();
        m_label->setFontSize(12);
        m_label->setElide(Label::Elide::Middle);
        m_label->setColor(ColorId::DisabledText);
    }
    void setPhoto(const Photo& photo) {
        m_image->setSource(photo.path);
        m_label->setText(photo.name);
    }
    SizeF sizeHint() const override { return {320, 244}; }
protected:
    void layout() override {
        m_image->setGeometry({8, 8, geometry().width - 16, geometry().height - 44});
        m_label->setGeometry({12, geometry().height - 30, geometry().width - 24, 20});
    }
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        painter.drawShadow(localRect(), theme.bigRadius, 14, Color{0, 0, 0, 64}, {0, 4});
        painter.drawSmoothRectangle(localRect(), theme.bigRadius, theme.secondBackground);
    }
private:
    ImageView* m_image = nullptr;
    Label* m_label = nullptr;
};

class Root final : public View {
public:
    Root(PhotosWindow& owner, PhotoStore& store, LibraryScanner& scanner) : m_owner(owner), m_store(store), m_scanner(scanner) {
        const auto preferences = loadPreferences();
        m_tileWidth = preferences.tileWidth;
        m_slideSeconds = preferences.slideshowSeconds;
        m_owner.setMenuAction([this](int id) { menuAction(id); });
        m_sidebar = addChild<SidebarList>(std::vector<SidebarList::Entry>{{"photos", tr("Photos"), "image-x-generic"}, {"recent", tr("Recently Added"), "document-open-recent"}, {"favorites", tr("Favorites"), "starred"}, {"albums", tr("Albums"), "folder"}, {"folders", tr("Folders"), "folder-open"}, {"trash", tr("Recently Deleted"), "user-trash"}});
        m_sidebar->onActivated = [this](const std::string& id) { m_page = id; m_headerTitle->setText(pageTitle(id)); m_headerTitle->setToolTip({}); m_renderLimit = 600; refresh(); };
        m_appTitle = addChild<Label>(tr("Photos")); m_appTitle->setFontSize(18); m_appTitle->setWeight(600); m_appTitle->setVerticallyCentered(true);
        m_header = addChild<WindowHeader>(46);
        auto* headerContent = m_header->setContent<Row>();
        headerContent->setSpacing(5); headerContent->setMargins({12, 0, 12, 0});
        m_sidebarGap = headerContent->addChild<View>(); m_sidebarGap->setLayoutHints({.preferredWidth = 220});
        m_viewerBack = headerContent->addChild<RoundImageButton>("chevron-left", 30); m_viewerBack->setToolTip(tr("Back to Library")); m_viewerBack->onClicked = [this] { closeViewer(); }; m_viewerBack->setVisible(false);
        m_headerTitle = headerContent->addChild<Label>(tr("Photos")); m_headerTitle->setFontSize(16); m_headerTitle->setVerticallyCentered(true); m_headerTitle->setElide(Label::Elide::Middle); m_headerTitle->setLayoutHints({.fillWidth = true});
        m_headerPrevious = headerContent->addChild<RoundImageButton>("chevron-left", 30); m_headerPrevious->setToolTip(tr("Previous")); m_headerPrevious->onClicked = [this] { moveViewer(-1); }; m_headerPrevious->setVisible(false);
        m_headerNext = headerContent->addChild<RoundImageButton>("chevron-right", 30); m_headerNext->setToolTip(tr("Next")); m_headerNext->onClicked = [this] { moveViewer(1); }; m_headerNext->setVisible(false);
        m_headerZoomOut = headerContent->addChild<RoundImageButton>("", 30); m_headerZoomOut->setSource("zoom-out"); m_headerZoomOut->setIconMargins(4); m_headerZoomOut->setToolTip(tr("Zoom Out")); m_headerZoomOut->onClicked = [this] { m_viewer->zoomOut(); }; m_headerZoomOut->setVisible(false);
        m_headerZoomIn = headerContent->addChild<RoundImageButton>("", 30); m_headerZoomIn->setSource("zoom-in"); m_headerZoomIn->setIconMargins(4); m_headerZoomIn->setToolTip(tr("Zoom In")); m_headerZoomIn->onClicked = [this] { m_viewer->zoomIn(); }; m_headerZoomIn->setVisible(false);
        m_headerReset = headerContent->addChild<RoundImageButton>("", 30); m_headerReset->setSource("zoom-fit-best"); m_headerReset->setIconMargins(4); m_headerReset->setToolTip(tr("Reset Zoom")); m_headerReset->onClicked = [this] { m_viewer->resetZoom(); }; m_headerReset->setVisible(false);
        m_headerFlip = headerContent->addChild<RoundImageButton>("", 30); m_headerFlip->setSource("object-flip-horizontal"); m_headerFlip->setIconMargins(4); m_headerFlip->setToolTip(tr("Flip")); m_headerFlip->onClicked = [this] { m_viewer->flip(); m_headerFlip->setChecked(m_viewer->isFlipped()); }; m_headerFlip->setVisible(false);
        m_editButton = headerContent->addChild<RoundImageButton>("", 30); m_editButton->setSource("document-edit"); m_editButton->setIconMargins(4); m_editButton->setToolTip(tr("Edit Photo")); m_editButton->onClicked = [this] { setEditing(!m_editing); }; m_editButton->setVisible(false);
        m_headerFullScreen = headerContent->addChild<RoundImageButton>("", 30); m_headerFullScreen->setSource("view-fullscreen"); m_headerFullScreen->setIconMargins(4); m_headerFullScreen->setToolTip(tr("Full Screen")); m_headerFullScreen->onClicked = [this] { toggleFullScreen(); }; m_headerFullScreen->setVisible(false);
        m_headerSlideshow = headerContent->addChild<RoundImageButton>("", 30); m_headerSlideshow->setSource("media-playback-start"); m_headerSlideshow->setIconMargins(4); m_headerSlideshow->setToolTip(tr("Slideshow")); m_headerSlideshow->onClicked = [this] { m_viewer->toggleSlideShow(); }; m_headerSlideshow->setVisible(false);
        m_headerFavorite = headerContent->addChild<RoundImageButton>("starred", 30); m_headerFavorite->setToolTip(tr("Favorite")); m_headerFavorite->onClicked = [this] { toggleViewerFavorite(); }; m_headerFavorite->setVisible(false);
        m_headerCopy = headerContent->addChild<RoundImageButton>("", 30); m_headerCopy->setSource("edit-copy"); m_headerCopy->setIconMargins(4); m_headerCopy->setToolTip(tr("Copy Image (Ctrl+C)")); m_headerCopy->onClicked = [this] { copyViewerImage(); }; m_headerCopy->setVisible(false);
        m_headerOpenFolder = headerContent->addChild<RoundImageButton>("", 30); m_headerOpenFolder->setSource("document-open"); m_headerOpenFolder->setIconMargins(4); m_headerOpenFolder->setToolTip(tr("Open in Folder")); m_headerOpenFolder->onClicked = [this] { openInFolderViewer(); }; m_headerOpenFolder->setVisible(false);
        m_headerInfo = headerContent->addChild<RoundImageButton>("", 30); m_headerInfo->setSource("help-about"); m_headerInfo->setIconMargins(4); m_headerInfo->setToolTip(tr("Image Info (I)")); m_headerInfo->onClicked = [this] { m_viewer->setInfoPanelVisible(!m_viewer->isInfoPanelVisible()); m_headerInfo->setChecked(m_viewer->isInfoPanelVisible()); }; m_headerInfo->setVisible(false);
        m_headerRestore = headerContent->addChild<RoundImageButton>("", 30); m_headerRestore->setSource("view-refresh"); m_headerRestore->setIconMargins(4); m_headerRestore->setToolTip(tr("Restore")); m_headerRestore->onClicked = [this] { restoreViewer(); }; m_headerRestore->setVisible(false);
        m_headerTrash = headerContent->addChild<RoundImageButton>("user-trash", 30); m_headerTrash->setToolTip(tr("Move to Trash")); m_headerTrash->onClicked = [this] { trashViewer(); }; m_headerTrash->setVisible(false);
        m_settingsButton = headerContent->addChild<RoundImageButton>("", 30); m_settingsButton->setSource("preferences-system"); m_settingsButton->setIconMargins(4); m_settingsButton->setToolTip(tr("Settings")); m_settingsButton->onClicked = [this] { showSettings(); };
        m_header->setMinimizeVisible(true); m_header->setMaximizeVisible(true); m_header->setCloseVisible(true);
        m_search = addChild<SearchField>(); m_search->setPlaceholder(tr("Search photos")); m_search->onTextChanged = [this] { m_renderLimit = 600; refresh(); };
        m_import = addChild<Button>(tr("Import")); m_import->onClicked = [this] { chooseLibraryFolder(); };
        m_tileSlider = addChild<Slider>();
        m_tileSlider->setToolTip(tr("Photo Size"));
        m_tileSlider->setRange(96, 320);
        m_tileSlider->setStepSize(8);
        m_tileSlider->setValue(m_tileWidth);
        m_tileSlider->setValueToolTip([](double value) { return std::to_string(int(value)) + " px"; });
        m_tileSlider->onMoved = [this](double value) {
            const int width = int(value);
            if (width / 8 == int(m_tileWidth) / 8)
                return; // same step: skip the rebuild
            m_tileWidth = width;
            refresh();
        };
        m_viewOptions = addChild<RoundImageButton>("", 28);
        m_viewOptions->setSource("view-sort-descending");
        m_viewOptions->setIconMargins(5);
        m_viewOptions->setToolTip(tr("View Options"));
        m_viewOptions->onClicked = [this] { showViewMenu(); };
        // Floating bar shown while photos are multi-selected.
        m_selectionBar = addChild<Row>(); m_selectionBar->setSpacing(8); m_selectionBar->setVisible(false);
        m_selectionCount = m_selectionBar->addChild<Label>(""); m_selectionCount->setColor(ColorId::DisabledText); m_selectionCount->setVerticallyCentered(true);
        auto* selFavorite = m_selectionBar->addChild<Button>(tr("Favorite")); selFavorite->onClicked = [this] { batchFavorite(); };
        auto* selAlbum = m_selectionBar->addChild<Button>(tr("Add to Album")); selAlbum->onClicked = [this] { batchAddToAlbum(); };
        auto* selTrash = m_selectionBar->addChild<Button>(tr("Delete")); selTrash->onClicked = [this] { batchTrash(); };
        auto* selClear = m_selectionBar->addChild<Button>(tr("Cancel")); selClear->onClicked = [this] { clearSelection(); };
        m_albumName = addChild<TextField>(); m_albumName->setPlaceholder(tr("New album name"));
        m_createAlbum = addChild<Button>(tr("Create Album")); m_createAlbum->onClicked = [this] { createAlbum(); }; m_albumName->onAccepted = [this] { createAlbum(); }; m_albumName->setVisible(false); m_createAlbum->setVisible(false);
        m_quickBar = addChild<Row>(); m_quickBar->setSpacing(8);
        auto* quickImport = m_quickBar->addChild<RoundImageButton>("", 28); quickImport->setSource("document-import"); quickImport->setToolTip(tr("Import Photos")); quickImport->onClicked = [this] { chooseLibraryFolder(); };
        auto* quickRecent = m_quickBar->addChild<RoundImageButton>("", 28); quickRecent->setSource("document-open-recent"); quickRecent->setToolTip(tr("Recently Added")); quickRecent->onClicked = [this] { selectPage("recent"); };
        auto* quickFavorite = m_quickBar->addChild<RoundImageButton>("", 28); quickFavorite->setSource("starred"); quickFavorite->setToolTip(tr("Favorites")); quickFavorite->onClicked = [this] { selectPage("favorites"); };
        auto* quickTrash = m_quickBar->addChild<RoundImageButton>("", 28); quickTrash->setSource("user-trash"); quickTrash->setToolTip(tr("Recently Deleted")); quickTrash->onClicked = [this] { selectPage("trash"); };
        m_scroll = addChild<ScrollView>(); m_content = m_scroll->setContent<Column>(); m_content->setSpacing(20); m_content->setMargins({28, 16, 28, 24});
        m_status = addChild<Label>(); m_status->setColor(ColorId::DisabledText);
        m_scanBar = addChild<ProgressBar>(); m_scanBar->setVisible(false);
        m_toast = std::make_unique<Toast>(&m_owner.window());
        m_viewer = addChild<Viewer>(
            [this](bool enabled) { setSlideShow(enabled); },
            [this](bool flipped) { m_headerFlip->setChecked(flipped); },
            [this](const std::string& path, const EditParams& params) { return exportCopy(path, params); },
            [this](int delta) { if (delta < -1000) openViewer(0); else if (delta > 1000) openViewer(m_visible.size() - 1); else moveViewer(delta); },
            [this](bool visible) { m_headerInfo->setChecked(visible); },
            [this] { copyViewerImage(); },
            [this] { openInFolderViewer(); },
            [this](const Photo& photo, PointF pos) { showPhotoMenu(photo, pos); });
        m_viewer->setVisible(false);
        m_viewer->onShortcuts = [this] { showShortcuts(); };
        m_viewer->onRename = [this] { if (m_viewerIndex < m_visible.size()) showRenameDialog(m_visible[m_viewerIndex]); };
        // Added last so the card floats above the grid and the sidebar.
        m_preview = addChild<HoverPreview>();
        m_preview->setVisible(false);
        m_subscriptions.push_back(m_scanner.changed.connect([this] { if (m_viewer->isVisible()) m_refreshPending = true; else refresh(); }));
        // The scanner reports on the UI loop; the token guards against late
        // callbacks after the window is gone.
        const std::weak_ptr<std::atomic_bool> alive = m_alive;
        m_scanner.onProgress = [this, alive](size_t scanned, size_t total) {
            const auto token = alive.lock();
            if (!token || !token->load())
                return;
            if (total == 0) {
                m_scanBar->setIndeterminate(true);
                m_status->setText(tr("Scanning…"));
            } else {
                m_scanBar->setIndeterminate(false);
                m_scanBar->setValue(double(scanned) / double(total));
                m_status->setText(std::string(tr("Scanning…")) + " " + std::to_string(scanned) + "/" + std::to_string(total));
            }
            m_scanBar->setVisible(true);
            requestLayout();
            requestPaint();
        };
        m_scanner.onFinished = [this, alive](size_t imported) {
            const auto token = alive.lock();
            if (!token || !token->load())
                return;
            m_scanBar->setVisible(false);
            if (imported > 0 && m_toast)
                m_toast->show(std::string(tr("Scan complete")) + ": " + std::to_string(imported), Toast::Short);
            rebuildWatches();
            requestLayout();
            requestPaint();
        };
        rebuildWatches();
        m_page = "photos"; refresh();
    }
    ~Root() override {
        m_alive->store(false);
        m_scanner.onProgress = nullptr;
        m_scanner.onFinished = nullptr;
        if (m_slideTimer)
            Application::instance()->loop().stopTimer(m_slideTimer);
        if (m_hoverTimer)
            Application::instance()->loop().stopTimer(m_hoverTimer);
        if (m_watchTimer)
            Application::instance()->loop().stopTimer(m_watchTimer);
    }
    void menuAction(int id) {
        if (id == 21) { showSettings(); return; }
        if (id == 22) { showShortcuts(); return; }
        if (!m_viewer->isVisible())
            return;
        switch (id) {
        case 7: closeViewer(); break;
        case 8: moveViewer(-1); break;
        case 9: moveViewer(1); break;
        case 10: m_viewer->zoomOut(); break;
        case 11: m_viewer->zoomIn(); break;
        case 12: m_viewer->resetZoom(); break;
        case 13: m_viewer->flip(); m_headerFlip->setChecked(m_viewer->isFlipped()); break;
        case 14: toggleFullScreen(); break;
        case 15: m_viewer->toggleSlideShow(); break;
        case 16: toggleViewerFavorite(); break;
        case 17: trashViewer(); break;
        case 18: restoreViewer(); break;
        case 20: setEditing(!m_editing); break;
        default: break;
        }
    }
    void layout() override {
        const double side = 220;
        const bool browsing = !m_viewer->isVisible();
        const bool albums = m_page == "albums";
        const bool album = m_page.rfind("album:", 0) == 0;
        const double width = geometry().width;
        const double height = geometry().height;

        m_header->setGeometry({0, 0, width, 46});
        m_sidebar->setVisible(browsing);
        m_appTitle->setVisible(browsing);
        m_sidebarGap->setVisible(browsing);
        m_appTitle->setGeometry({20, 0, side - 40, 46});
        m_sidebar->setGeometry({0, 46, side, std::max(0.0, height - 46)});
        m_viewerBack->setVisible(!browsing);
        for (auto* action : {m_headerPrevious, m_headerNext, m_headerZoomOut, m_headerZoomIn, m_headerReset,
                             m_headerFlip, m_editButton, m_headerFullScreen, m_headerSlideshow, m_headerFavorite,
                             m_headerCopy, m_headerOpenFolder, m_headerInfo, m_headerTrash})
            action->setVisible(!browsing);
        m_headerRestore->setVisible(!browsing && m_viewerIndex < m_visible.size() &&
                                    m_visible[m_viewerIndex].trashed);
        m_settingsButton->setVisible(browsing);

        m_search->setGeometry({std::max(side + 16, width - 372), 56, 240, 36});
        m_import->setGeometry({width - 106, 56, 82, 36});
        m_tileSlider->setGeometry({std::max(side + 16, width - 544), 58, 150, 32});
        m_viewOptions->setGeometry({std::max(side + 16, width - 590), 60, 28, 28});
        m_albumName->setGeometry({side + 28, 56, 240, 36});
        m_createAlbum->setGeometry({side + 276, 56, 116, 36});
        m_quickBar->setGeometry({side + 136, std::max(0.0, height - 34), 136, 28});
        m_scroll->setVisible(browsing);
        m_search->setVisible(browsing && !albums && !album && m_page != "trash" && m_page != "folders");
        m_import->setVisible(browsing && !albums && !album);
        m_tileSlider->setVisible(browsing && !albums && !album && m_page != "trash" && m_page != "folders");
        m_viewOptions->setVisible(browsing && !albums && !album && m_page != "trash" && m_page != "folders");
        m_selectionBar->setVisible(browsing && !m_selection.empty());
        m_selectionBar->setGeometry({std::max(side + 16, (width - 460) / 2), std::max(0.0, height - 50), 460, 34});
        m_albumName->setVisible(browsing && albums);
        m_createAlbum->setVisible(browsing && albums);
        m_quickBar->setVisible(browsing && m_page == "photos");
        m_status->setVisible(browsing);
        m_scroll->setGeometry({side, 102, std::max(0.0, width - side),
                               std::max(0.0, height - 148)});
        m_status->setGeometry({side + 28, std::max(0.0, height - 30), 240, 24});
        m_scanBar->setGeometry({side + 28, std::max(0.0, height - 42), 220, 4});

        const double contentWidth = std::max(0.0, width - side - 56);
        const int columns = std::max(1, int((contentWidth + 12) / (m_tileWidth + 12)));
        if (columns != m_gridColumns) {
            m_gridColumns = columns;
            for (auto* grid : m_photoGrids)
                grid->setColumns(m_gridColumns);
        }
        m_viewer->setGeometry({browsing ? side : 0, 46, std::max(0.0, width - (browsing ? side : 0)),
                               std::max(0.0, height - 46)});
    }
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        if (m_viewer->isVisible()) {
            painter.fillRect(localRect(), theme.background);
            return;
        }
        const bool glass = window() && window()->backgroundGlassAvailable();
        const double side = 220;
        painter.fillRect({side, 0, std::max(0.0, geometry().width - side), geometry().height}, theme.background);
        painter.fillRect({0, 0, side, geometry().height}, theme.secondBackground.withAlpha(glass ? .72 : 1));
        painter.fillRect({side, 0, 1, geometry().height}, theme.text.withAlpha(.08));
        if (m_dragActive) {
            // Highlight the drop target while a file drag hovers the window.
            painter.drawSmoothRectangle({side + 8, 110, std::max(0.0, geometry().width - side - 16),
                                         std::max(0.0, geometry().height - 168)},
                                        12, theme.highlight.withAlpha(.12));
        }
    }

    // Accept files and folders dragged in from a file manager ("text/uri-list").
    bool canDrop(const DropOffer& offer) const override { return offer.hasMimeType("text/uri-list"); }
    void dragEnter(const DragEvent&) override { m_dragActive = true; requestPaint(); }
    void dragLeave() override { m_dragActive = false; requestPaint(); }
    uint32_t dragUpdate(const DragEvent& event) override {
        return event.offer && event.offer->hasMimeType("text/uri-list") ? CopyAction : NoAction;
    }
    uint32_t drop(const DragEvent& event) override {
        m_dragActive = false;
        if (!event.offer || !event.offer->hasMimeType("text/uri-list"))
            return NoAction;
        event.offer->read("text/uri-list", [this](std::string data) { handleDroppedUrls(data); });
        requestPaint();
        return CopyAction;
    }
private:
    void handleDroppedUrls(const std::string& data) {
        // Decode %XX escapes so UTF-8 paths from the file manager resolve.
        const auto hex = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        std::string decoded;
        decoded.reserve(data.size());
        for (size_t i = 0; i < data.size(); ++i) {
            if (data[i] == '%' && i + 2 < data.size()) {
                const int hi = hex(data[i + 1]);
                const int lo = hex(data[i + 2]);
                if (hi >= 0 && lo >= 0) {
                    decoded += char(hi * 16 + lo);
                    i += 2;
                    continue;
                }
            }
            decoded += data[i];
        }
        std::istringstream stream(decoded);
        std::string line;
        int imported = 0;
        while (std::getline(stream, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.rfind("file://", 0) != 0)
                continue;
            const std::string path = line.substr(7);
            std::error_code error;
            if (std::filesystem::is_directory(path, error)) {
                m_scanner.scan(path);
                ++imported;
            } else if (std::filesystem::is_regular_file(path, error)) {
                m_scanner.scan(std::filesystem::path(path).parent_path().string());
                ++imported;
            }
        }
        if (m_toast)
            m_toast->show(imported > 0 ? tr("Importing…") : tr("No photos dropped"), Toast::Short);
    }
    // Resting the pointer on a tile shows a larger preview after a short delay;
    // moving on before then cancels it.
    void queueHoverPreview(const Photo& photo, PointF anchor) {
        if (!m_preview || m_viewer->isVisible())
            return;
        m_hoverPhoto = photo;
        m_hoverAnchor = anchor;
        if (m_hoverTimer)
            Application::instance()->loop().stopTimer(m_hoverTimer);
        m_hoverTimer = Application::instance()->loop().startTimer(std::chrono::milliseconds(300), false, [this] { showHoverPreview(); });
    }
    void cancelHoverPreview() {
        if (m_hoverTimer) {
            Application::instance()->loop().stopTimer(m_hoverTimer);
            m_hoverTimer = 0;
        }
        if (m_preview && m_preview->isVisible()) {
            m_preview->setVisible(false);
            requestPaint();
        }
    }
    void showHoverPreview() {
        m_hoverTimer = 0;
        if (!m_preview || m_viewer->isVisible() || m_hoverPhoto.path.empty())
            return;
        const SizeF size = m_preview->sizeHint();
        const double width = geometry().width;
        const double height = geometry().height;
        double x = m_hoverAnchor.x + 24;
        if (x + size.width > width - 8)
            x = m_hoverAnchor.x - size.width - 24;
        // Stay below the header and inside the window.
        x = std::clamp(x, 8.0, std::max(8.0, width - size.width - 8));
        const double y = std::clamp(m_hoverAnchor.y + 12, 52.0, std::max(52.0, height - size.height - 8));
        m_preview->setPhoto(m_hoverPhoto);
        m_preview->setGeometry({x, y, size.width, size.height});
        raiseChild(m_preview);
        m_preview->setVisible(true);
        requestLayout();
        requestPaint();
    }
    void refresh() {
        cancelHoverPreview();
        while (!m_content->children().empty()) m_content->takeChild(m_content->children().front().get());
        m_photoGrids.clear();
        m_tiles.clear();
        const bool album = m_page.rfind("album:", 0) == 0;
        if (m_page == "folders") {
            m_visible.clear();
            m_selection.clear();
            buildFoldersPage();
            m_status->setText(std::to_string(m_store.count()) + " " + tr("photos"));
            requestLayout();
            requestPaint();
            return;
        }
        std::vector<Photo> photos;
        if (album) {
            photos = m_store.albumPhotos(std::stoll(m_page.substr(6)));
        } else if (m_page != "albums") {
            if (!m_search->text().empty() && m_page != "trash") {
                photos = m_store.search(m_search->text());
                if (m_page == "favorites")
                    std::erase_if(photos, [](const Photo& photo) { return !photo.favorite; });
            } else if (m_page == "favorites")
                photos = m_store.photos(true);
            else if (m_page == "trash")
                photos = m_store.photos(false, true);
            else
                photos = m_store.photos();
        }
        // The store returns newest first; re-sort when the user picked another order.
        switch (m_sort) {
        case SortOrder::DateNewest:
            std::stable_sort(photos.begin(), photos.end(), [](const Photo& a, const Photo& b) {
                return a.captured != b.captured ? a.captured > b.captured : a.name < b.name;
            });
            break;
        case SortOrder::DateOldest:
            std::stable_sort(photos.begin(), photos.end(), [](const Photo& a, const Photo& b) {
                return a.captured != b.captured ? a.captured < b.captured : a.name < b.name;
            });
            break;
        case SortOrder::Name:
            std::stable_sort(photos.begin(), photos.end(), [](const Photo& a, const Photo& b) {
                return a.name < b.name;
            });
            break;
        case SortOrder::Size:
            std::stable_sort(photos.begin(), photos.end(), [](const Photo& a, const Photo& b) {
                return a.bytes > b.bytes;
            });
            break;
        }
        m_visible = photos;
        if (m_page == "albums") {
            const auto albums = m_store.albums();
            if (albums.empty())
                m_content->addChild<Label>(tr("No albums yet"));
            for (const auto& item : albums) {
                auto* row = m_content->addChild<Row>(); row->setSpacing(8);
                auto* name = row->addChild<TextField>(item.name); name->setLayoutHints({.fillWidth = true}); name->onAccepted = [this, id = item.id, name] { if (!name->text().empty()) { m_store.renameAlbum(id, name->text()); refresh(); } };
                auto* open = row->addChild<Button>(tr("Open")); open->onClicked = [this, item] { m_page = "album:" + std::to_string(item.id); m_sidebar->setCurrent("albums"); m_headerTitle->setText(item.name); refresh(); };
                auto* remove = row->addChild<Button>(tr("Delete")); remove->onClicked = [this, id = item.id] { m_store.deleteAlbum(id); refresh(); };
            }
        } else if (album && photos.empty()) {
            buildEmptyState(tr("This album is empty"), tr("Right-click a photo to add it to this album."), {}, {});
        } else if (photos.empty()) {
            if (!m_search->text().empty())
                buildEmptyState(tr("No photos match your search"), tr("Try another name or clear the search."), {}, {});
            else if (m_page == "photos" || m_page == "recent")
                buildEmptyState(tr("No photos yet"), tr("Import photos or add a folder to get started."),
                                tr("Add Folder…"), [this] { chooseLibraryFolder(); });
            else
                buildEmptyState(tr("No photos in this collection"), tr("Photos you add to this collection will appear here."), {}, {});
        }
        // Grouping key: day (default), month, year, or none (single grid).
        auto groupKey = [this](const Photo& photo) -> std::string {
            if (photo.captured.empty())
                return tr("Undated");
            switch (m_grouping) {
            case Grouping::Month:
                return photo.captured.size() >= 7 ? photo.captured.substr(0, 7) : photo.captured;
            case Grouping::Year:
                return photo.captured.size() >= 4 ? photo.captured.substr(0, 4) : photo.captured;
            case Grouping::None:
                return {};
            case Grouping::Day:
                break;
            }
            return photo.captured;
        };
        std::map<std::string, Grid*> groups;
        // Large libraries draw in pages, so opening a folder with thousands of
        // photos stays quick; the rest comes on request.
        const size_t renderCount = std::min(photos.size(), m_renderLimit);
        for (size_t index = 0; index < renderCount; ++index) {
            const auto& photo = photos[index];
            const std::string key = groupKey(photo);
            Grid* group = nullptr;
            if (const auto found = groups.find(key); found != groups.end())
                group = found->second;
            if (!group) {
                if (!key.empty())
                    m_content->addChild<Label>(key)->setWeight(600);
                group = m_content->addChild<Grid>(m_gridColumns);
                group->setColumnSpacing(12);
                group->setRowSpacing(12);
                m_photoGrids.push_back(group);
                groups.emplace(key, group);
            }
            auto* tile = group->addChild<PhotoTile>(photo, m_tileWidth,
                                                    [this, index](uint32_t modifiers) { onTileActivated(index, modifiers); },
                                                    [this, photo](int64_t, PointF pos) { showPhotoMenu(photo, pos); });
            tile->onHoverEnter = [this](const Photo& hovered, PointF anchor) { queueHoverPreview(hovered, anchor); };
            tile->onHoverLeave = [this] { cancelHoverPreview(); };
            m_tiles.push_back(tile);
        }
        if (renderCount < photos.size()) {
            auto* more = m_content->addChild<Button>(std::string(tr("Show More Photos")) + " (" + std::to_string(photos.size() - renderCount) + ")");
            more->onClicked = [this] { m_renderLimit += 600; refresh(); };
        }
        // Drop ids that left the current view (search, page switch, deletion).
        std::erase_if(m_selection, [&photos](int64_t id) {
            return std::none_of(photos.begin(), photos.end(), [id](const Photo& photo) { return photo.id == id; });
        });
        updateSelectionVisuals();
        m_status->setText(m_page == "albums" ? std::to_string(m_store.albums().size()) + " " + tr("albums") : std::to_string(photos.size()) + " " + tr("photos")); requestLayout(); requestPaint();
    }
    int visibleIndex(int64_t id) const {
        for (size_t i = 0; i < m_visible.size(); ++i)
            if (m_visible[i].id == id)
                return int(i);
        return -1;
    }
    void onTileActivated(size_t index, uint32_t modifiers) {
        if (index >= m_visible.size()) return;
        const int64_t id = m_visible[index].id;
        if (modifiers & ControlModifier) {
            if (m_selection.count(id)) m_selection.erase(id);
            else m_selection.insert(id);
            m_selectionAnchor = id;
        } else if (modifiers & ShiftModifier) {
            const int anchor = visibleIndex(m_selectionAnchor);
            if (anchor >= 0) {
                const size_t from = size_t(std::min(anchor, int(index)));
                const size_t to = size_t(std::max(anchor, int(index)));
                m_selection.clear();
                for (size_t i = from; i <= to && i < m_visible.size(); ++i)
                    m_selection.insert(m_visible[i].id);
            } else {
                m_selection.insert(id);
                m_selectionAnchor = id;
            }
        } else {
            // A plain click opens the photo unless a selection is being built.
            if (m_selection.empty()) {
                openViewer(index);
                return;
            }
            m_selection.clear();
            m_selectionAnchor = -1;
        }
        updateSelectionVisuals();
    }
    void updateSelectionVisuals() {
        for (size_t i = 0; i < m_tiles.size() && i < m_visible.size(); ++i)
            m_tiles[i]->setSelected(m_selection.count(m_visible[i].id) > 0);
        updateSelectionBar();
    }
    void updateSelectionBar() {
        const bool show = !m_selection.empty() && !m_viewer->isVisible();
        m_selectionBar->setVisible(show);
        if (show)
            m_selectionCount->setText(std::to_string(m_selection.size()) + " " + tr("selected"));
        requestLayout();
    }
    void clearSelection() {
        m_selection.clear();
        m_selectionAnchor = -1;
        updateSelectionVisuals();
    }
    void finishBatch(const std::string& message) {
        m_selection.clear();
        m_selectionAnchor = -1;
        refresh();
        if (m_toast) m_toast->show(message, Toast::Short);
    }
    void batchFavorite() {
        for (const auto id : m_selection) m_store.setFavorite(id, true);
        finishBatch(tr("Added to favorites"));
    }
    void batchTrash() {
        for (const auto id : m_selection) m_store.setTrashed(id, true);
        finishBatch(tr("Moved to Trash"));
    }
    void batchAddToAlbum() {
        const auto albums = m_store.albums();
        if (albums.empty()) {
            if (m_toast) m_toast->show(tr("No albums yet"), Toast::Short);
            return;
        }
        m_viewMenu = std::make_unique<Menu>();
        for (const auto& album : albums) {
            const auto albumId = album.id;
            m_viewMenu->addItem(album.name, [this, albumId] {
                for (const auto id : m_selection) m_store.addToAlbum(albumId, id);
                finishBatch(tr("Added to Album"));
            });
        }
        m_viewMenu->popup(window(), mapToWindow({m_selectionBar->geometry().x, m_selectionBar->geometry().y}));
    }
    bool keyPress(const KeyEvent& event) override {
        if (event.key == '?') {
            showShortcuts();
            return true;
        }
        if (event.key == 0xffbf) { // F2: rename the single selected photo
            if (m_selection.size() == 1) {
                const int64_t id = *m_selection.begin();
                const auto found = std::find_if(m_visible.begin(), m_visible.end(),
                                                [id](const Photo& photo) { return photo.id == id; });
                if (found != m_visible.end())
                    showRenameDialog(*found);
            }
            return true;
        }
        if (m_viewer->isVisible()) return false;
        using namespace Lingmo::ui::key;
        if ((event.modifiers & ControlModifier) && (event.key == 'a' || event.key == 'A')) {
            m_selection.clear();
            for (const auto& photo : m_visible) m_selection.insert(photo.id);
            updateSelectionVisuals();
            return true;
        }
        if (event.key == Escape && !m_selection.empty()) {
            clearSelection();
            return true;
        }
        if ((event.key == Delete || event.key == BackSpace) && !m_selection.empty()) {
            batchTrash();
            return true;
        }
        return false;
    }
    void showViewMenu() {
        m_viewMenu = std::make_unique<Menu>();
        m_viewMenu->addItem(tr("Group by Day"), [this] { m_grouping = Grouping::Day; refresh(); });
        m_viewMenu->addItem(tr("Group by Month"), [this] { m_grouping = Grouping::Month; refresh(); });
        m_viewMenu->addItem(tr("Group by Year"), [this] { m_grouping = Grouping::Year; refresh(); });
        m_viewMenu->addItem(tr("No Grouping"), [this] { m_grouping = Grouping::None; refresh(); });
        m_viewMenu->addSeparator();
        m_viewMenu->addItem(tr("Sort by Date (Newest)"), [this] { m_sort = SortOrder::DateNewest; refresh(); });
        m_viewMenu->addItem(tr("Sort by Date (Oldest)"), [this] { m_sort = SortOrder::DateOldest; refresh(); });
        m_viewMenu->addItem(tr("Sort by Name"), [this] { m_sort = SortOrder::Name; refresh(); });
        m_viewMenu->addItem(tr("Sort by Size"), [this] { m_sort = SortOrder::Size; refresh(); });
        m_viewMenu->addSeparator();
        m_viewMenu->addItem(tr("Settings"), [this] { showSettings(); });
        m_viewMenu->addItem(tr("Keyboard Shortcuts"), [this] { showShortcuts(); });
        const RectF rect = m_viewOptions->geometry();
        m_viewMenu->popup(window(), mapToWindow({rect.x, rect.y + rect.height}));
    }
    void showSettings() {
        m_settingsDialog = std::make_unique<DialogWindow>(&m_owner.window(), tr("Settings"), 460);
        auto* content = m_settingsDialog->setContent<Column>();
        content->setSpacing(14);
        content->setMargins({20, 16, 20, 16});

        auto* slideRow = content->addChild<Row>();
        slideRow->setSpacing(12);
        auto* slideLabel = slideRow->addChild<Label>(tr("Slideshow interval"));
        slideLabel->setLayoutHints({.fillWidth = true});
        slideLabel->setVerticallyCentered(true);
        auto* slideCombo = slideRow->addChild<RowComboBox>(std::vector<std::string>{"3 s", "5 s", "10 s", "15 s", "30 s"});
        const std::array<int, 5> intervals{3, 5, 10, 15, 30};
        int intervalIndex = 0;
        for (size_t i = 0; i < intervals.size(); ++i)
            if (intervals[i] == m_slideSeconds)
                intervalIndex = int(i);
        slideCombo->setCurrentIndex(intervalIndex);
        slideCombo->onActivated = [this, intervals](int index) {
            if (index < 0 || index >= int(intervals.size()))
                return;
            m_slideSeconds = intervals[size_t(index)];
            savePreferences(Preferences{m_slideSeconds, int(m_tileWidth)});
            if (m_slideTimer)
                setSlideShow(true); // restart with the new interval
        };

        auto* sizeRow = content->addChild<Row>();
        sizeRow->setSpacing(12);
        auto* sizeLabel = sizeRow->addChild<Label>(tr("Default photo size"));
        sizeLabel->setLayoutHints({.fillWidth = true});
        sizeLabel->setVerticallyCentered(true);
        auto* sizeCombo = sizeRow->addChild<RowComboBox>(std::vector<std::string>{"110 px", "150 px", "200 px", "260 px"});
        const std::array<int, 4> widths{110, 150, 200, 260};
        int widthIndex = 1;
        for (size_t i = 0; i < widths.size(); ++i)
            if (widths[i] == int(m_tileWidth))
                widthIndex = int(i);
        sizeCombo->setCurrentIndex(widthIndex);
        sizeCombo->onActivated = [this, widths](int index) {
            if (index < 0 || index >= int(widths.size()))
                return;
            m_tileWidth = widths[size_t(index)];
            m_tileSlider->setValue(m_tileWidth);
            savePreferences(Preferences{m_slideSeconds, int(m_tileWidth)});
            m_renderLimit = 600;
            refresh();
        };

        auto* folderRow = content->addChild<Row>();
        folderRow->setSpacing(12);
        auto* folderLabel = folderRow->addChild<Label>(tr("Folders"));
        folderLabel->setLayoutHints({.fillWidth = true});
        folderLabel->setVerticallyCentered(true);
        auto* manage = folderRow->addChild<Button>(tr("Manage…"));
        manage->onClicked = [this] {
            if (m_settingsDialog)
                m_settingsDialog->close();
            selectPage("folders");
        };

        auto* shortcutsRow = content->addChild<Row>();
        shortcutsRow->setSpacing(12);
        auto* shortcutsLabel = shortcutsRow->addChild<Label>(tr("Keyboard Shortcuts"));
        shortcutsLabel->setLayoutHints({.fillWidth = true});
        shortcutsLabel->setVerticallyCentered(true);
        auto* shortcutsButton = shortcutsRow->addChild<Button>(tr("Show Shortcuts"));
        shortcutsButton->onClicked = [this] {
            if (m_settingsDialog)
                m_settingsDialog->close();
            showShortcuts();
        };

        auto* doneRow = content->addChild<Row>();
        doneRow->setSpacing(8);
        doneRow->addStretch();
        auto* done = doneRow->addChild<DialogButton>(tr("Done"), true);
        done->onClicked = [this] { if (m_settingsDialog) m_settingsDialog->close(); };
        m_settingsDialog->show();
    }
    void showShortcuts() {
        m_shortcutsDialog = std::make_unique<DialogWindow>(&m_owner.window(), tr("Keyboard Shortcuts"), 440);
        auto* content = m_shortcutsDialog->setContent<Column>();
        content->setSpacing(6);
        content->setMargins({20, 16, 20, 16});
        addShortcutRow(content, "← / →", tr("Previous / Next"));
        addShortcutRow(content, "↑ / ↓", tr("Zoom In / Zoom Out"));
        addShortcutRow(content, "Space", tr("Slideshow"));
        addShortcutRow(content, "F", tr("Full Screen"));
        addShortcutRow(content, "E", tr("Edit Photo"));
        addShortcutRow(content, "I", tr("Image Info"));
        addShortcutRow(content, "R", tr("Flip"));
        addShortcutRow(content, "O", tr("Open in Folder"));
        addShortcutRow(content, "Ctrl+C", tr("Copy Image"));
        addShortcutRow(content, "Ctrl+A", tr("Select All"));
        addShortcutRow(content, "Ctrl+Z / Ctrl+Shift+Z", tr("Undo / Redo"));
        addShortcutRow(content, "Ctrl+0", tr("Reset Zoom"));
        addShortcutRow(content, "Delete", tr("Move to Trash"));
        addShortcutRow(content, "F2", tr("Rename"));
        addShortcutRow(content, "Esc", tr("Clear Selection"));
        addShortcutRow(content, "?", tr("Show Shortcuts"));
        m_shortcutsDialog->show();
    }
    void addShortcutRow(Column* content, const std::string& keys, const std::string& description) {
        auto* row = content->addChild<Row>();
        row->setSpacing(12);
        auto* key = row->addChild<Label>(keys);
        key->setColor(ColorId::DisabledText);
        key->setLayoutHints({.preferredWidth = 160});
        auto* text = row->addChild<Label>(description);
        text->setLayoutHints({.fillWidth = true});
    }
    void showRenameDialog(const Photo& photo) {
        m_renameDialog = std::make_unique<DialogWindow>(&m_owner.window(), tr("Rename Photo"), 420);
        auto* content = m_renameDialog->setContent<Column>();
        content->setSpacing(14);
        content->setMargins({20, 16, 20, 16});
        content->addChild<Label>(tr("Name"));
        auto* row = content->addChild<Row>();
        row->setSpacing(8);
        const std::filesystem::path source(photo.path);
        auto* field = row->addChild<TextField>(source.stem().string());
        field->setLayoutHints({.fillWidth = true});
        auto* extension = row->addChild<Label>(photo.format);
        extension->setColor(ColorId::DisabledText);
        extension->setVerticallyCentered(true);
        auto* actions = content->addChild<Row>();
        actions->setSpacing(8);
        actions->addStretch();
        auto* cancel = actions->addChild<DialogButton>(tr("Cancel"));
        auto* confirm = actions->addChild<DialogButton>(tr("Rename"), true);
        cancel->onClicked = [this] { if (m_renameDialog) m_renameDialog->close(); };
        confirm->onClicked = [this, photo, field, source] {
            const std::string stem = field->text();
            if (stem.empty() || stem.find('/') != std::string::npos) {
                if (m_toast) m_toast->show(tr("Enter a valid name"), Toast::Short);
                return;
            }
            const auto target = source.parent_path() / (stem + photo.format);
            if (target == source) {
                if (m_renameDialog) m_renameDialog->close();
                return;
            }
            std::error_code error;
            if (std::filesystem::exists(target, error)) {
                if (m_toast) m_toast->show(tr("A file with that name already exists"), Toast::Short);
                return;
            }
            std::filesystem::rename(source, target, error);
            if (error) {
                if (m_toast) m_toast->show(std::string(tr("Could not rename photo")) + ": " + error.message(), Toast::Short);
                return;
            }
            std::error_code sizeError;
            const auto bytes = std::filesystem::file_size(target, sizeError);
            std::error_code timeError;
            const auto stamp = std::filesystem::last_write_time(target, timeError);
            const int64_t modified = timeError ? 0 : fileModifiedSeconds(stamp);
            if (!m_store.renamePhoto(photo.id, target.string(), sizeError ? photo.bytes : int64_t(bytes), modified)) {
                std::error_code rollback;
                std::filesystem::rename(target, source, rollback);
                if (m_toast) m_toast->show(tr("Could not rename photo"), Toast::Short);
                return;
            }
            if (m_renameDialog) m_renameDialog->close();
            refresh();
            if (m_viewer->isVisible()) {
                // Follow the photo to its new path instead of showing a stale one.
                const auto found = std::find_if(m_visible.begin(), m_visible.end(),
                                                [id = photo.id](const Photo& item) { return item.id == id; });
                if (found != m_visible.end())
                    openViewer(size_t(std::distance(m_visible.begin(), found)), false);
                else
                    closeViewer();
            }
            if (m_toast) m_toast->show(tr("Photo renamed"), Toast::Short);
        };
        field->onAccepted = [confirm] { if (confirm->onClicked) confirm->onClicked(); };
        m_renameDialog->show();
    }
    void showPhotoMenu(const Photo& photo, PointF position) {
        m_photoMenu = std::make_unique<Menu>();
        const bool isTrash = m_page == "trash" || photo.trashed;

        if (!isTrash) {
            m_photoMenu->addItem(tr("Open"), [this, photo] {
                // Find and open this photo.
                const auto found = std::find_if(m_visible.begin(), m_visible.end(),
                                                 [&photo](const Photo& item) { return item.id == photo.id; });
                if (found != m_visible.end())
                    openViewer(size_t(std::distance(m_visible.begin(), found)));
            }, "Enter");
            m_photoMenu->addItem(tr("Favorite"), [this, photo] {
                m_store.setFavorite(photo.id, !photo.favorite);
                refresh();
            });
            m_photoMenu->addSeparator();
            m_photoMenu->addItem(tr("Copy"), [photo] {
                MimeData mime;
                mime.setUrls({"file://" + photo.path});
                mime.setText(photo.path);
                Clipboard::setMimeData(mime);
            }, "Ctrl+C");
            m_photoMenu->addItem(tr("Open in Folder"), [photo] {
                const auto folder = std::filesystem::path(photo.path).parent_path().string();
                std::error_code ec;
                if (std::filesystem::exists(folder, ec)) {
                    std::string cmd = "xdg-open \"" + folder + "\" >/dev/null 2>&1 &";
                    (void)std::system(cmd.c_str());
                }
            });
            m_photoMenu->addItem(tr("Rename"), [this, photo] { showRenameDialog(photo); }, "F2");
            m_photoMenu->addItem(tr("Save Copy As..."), [this, photo] {
                // From the grid there are no edits at hand: copy as is instead
                // of reusing whatever the viewer adjusted last.
                std::string result = exportCopy(photo.path, EditParams{});
                if (m_toast) m_toast->show(result, Toast::Short);
            });
            m_photoMenu->addSeparator();
        }

        // Album management only outside trash
        if (!isTrash) {
            const bool inAlbum = m_page.rfind("album:", 0) == 0;
            const int64_t currentAlbum = inAlbum ? std::stoll(m_page.substr(6)) : 0;
            if (inAlbum) {
                m_photoMenu->addItem(tr("Remove from Album"), [this, currentAlbum, photoId = photo.id] {
                    m_store.removeFromAlbum(currentAlbum, photoId);
                    refresh();
                });
            }
            const auto albums = m_store.albums();
            const bool hasDestination = std::any_of(albums.begin(), albums.end(), [currentAlbum](const Album& album) {
                return album.id != currentAlbum;
            });
            if (hasDestination) {
                Menu* addToAlbum = m_photoMenu->addSubmenu(tr("Add to Album"));
                for (const auto& album : albums) {
                    if (album.id == currentAlbum)
                        continue;
                    const std::string albumName = album.name;
                    addToAlbum->addItem(albumName, [this, albumId = album.id, photoId = photo.id, albumName] {
                        m_store.addToAlbum(albumId, photoId);
                        if (m_toast) m_toast->show(tr("Added to ") + albumName, Toast::Short);
                        refresh();
                    });
                }
            } else if (!inAlbum) {
                m_photoMenu->addItem(tr("Create Album"), [this] { selectPage("albums"); });
            }
            m_photoMenu->addSeparator();
        }

        // Delete/Restore
        if (isTrash) {
            m_photoMenu->addItem(tr("Restore"), [this, photoId = photo.id] {
                m_store.setTrashed(photoId, false);
                refresh();
                if (m_toast) m_toast->show(tr("Photo restored"), Toast::Short);
            });
            m_photoMenu->addItem(tr("Delete Permanently"), [this, photoId = photo.id] {
                m_store.purge(photoId);
                refresh();
                if (m_toast) m_toast->show(tr("Photo deleted permanently"), Toast::Short);
            });
        } else {
            m_photoMenu->addItem(tr("Move to Trash"), [this, photoId = photo.id] {
                m_store.setTrashed(photoId, true);
                refresh();
                if (m_toast) m_toast->show(tr("Moved to Trash"), Toast::Short);
            });
        }

        m_photoMenu->popup(window(), position);
    }
public:
    // Adds a folder to the library from the menu's Import action.
    void importFolder() { chooseLibraryFolder(); }
    void showOpenError(const std::string& message)
    {
        m_status->setText(std::string(tr("Unable to open image")) + ": " + message);
        requestPaint();
    }
    void openPhoto(const Photo& photo)
    {
        m_page = photo.trashed ? "trash" : "photos";
        m_sidebar->setCurrent(m_page);
        m_search->clear();
        m_headerTitle->setText(activePageTitle());
        m_headerTitle->setToolTip({});
        m_owner.window().setTitle(photo.name);
        refresh();
        const auto found = std::find_if(m_visible.begin(), m_visible.end(),
                                        [&photo](const Photo& item) { return item.id == photo.id; });
        if (found == m_visible.end()) {
            showOpenError(photo.path);
            return;
        }
        openViewer(size_t(std::distance(m_visible.begin(), found)), false);
    }
private:
    void createAlbum() { const auto name = m_albumName->text(); if (name.empty()) return; if (m_store.createAlbum(name) != 0) { m_albumName->clear(); refresh(); } }
    std::string exportCopy(const std::string& path, const EditParams& params) {
        const std::filesystem::path source(path);
        // Never overwrite an earlier export: number the copies.
        auto target = source.parent_path() / (source.stem().string() + " (edited).png");
        for (int copy = 2; std::filesystem::exists(target); ++copy)
            target = source.parent_path() / (source.stem().string() + " (edited " + std::to_string(copy) + ").png");
        std::string error;
        if (!saveEditedCopy(path, target.string(), params, &error))
            return std::string(tr("Could not save edited copy")) + (error.empty() ? "" : ": " + error);
        return std::string(tr("Copy saved")) + ": " + target.filename().string();
    }
    void selectPage(const std::string& id) { m_page = id; m_sidebar->setCurrent(id); m_headerTitle->setText(pageTitle(id)); m_headerTitle->setToolTip({}); m_renderLimit = 600; refresh(); }
    // A centred empty state: a large glyph, a heading, an optional hint and
    // an optional action.
    void buildEmptyState(const std::string& title, const std::string& subtitle,
                         const std::string& action, std::function<void()> onAction) {
        auto* column = m_content->addChild<Column>();
        column->setSpacing(10);
        column->setMargins({0, 70, 0, 0});
        column->setLayoutHints({.fillWidth = true});
        auto* icon = column->addChild<ThemeIcon>("image-x-generic", 72);
        icon->setLayoutHints({.alignment = Alignment::Center, .preferredWidth = 72, .preferredHeight = 72});
        auto* heading = column->addChild<Label>(title);
        heading->setFontSize(17);
        heading->setWeight(600);
        heading->setTextAlignment(Label::TextAlignment::Center);
        heading->setLayoutHints({.fillWidth = true});
        if (!subtitle.empty()) {
            auto* hint = column->addChild<Label>(subtitle);
            hint->setColor(ColorId::DisabledText);
            hint->setWrap(true);
            hint->setTextAlignment(Label::TextAlignment::Center);
            hint->setLayoutHints({.fillWidth = true});
        }
        if (!action.empty()) {
            auto* button = column->addChild<Button>(action);
            button->setLayoutHints({.alignment = Alignment::Center});
            button->onClicked = std::move(onAction);
        }
    }
    // The Folders page lists the indexed roots and lets the user add or drop
    // one; the folders are kept in photos-library.conf.
    void buildFoldersPage() {
        auto* actions = m_content->addChild<Row>();
        actions->setSpacing(8);
        auto* add = actions->addChild<Button>(tr("Add Folder…"));
        add->onClicked = [this] { chooseLibraryFolder(); };
        auto* scan = actions->addChild<Button>(tr("Scan Now"));
        scan->onClicked = [this] { m_scanner.scanAll(); };
        const auto roots = m_scanner.roots();
        if (roots.empty()) {
            m_content->addChild<Label>(tr("No folders yet. Add a folder to index photos."));
            return;
        }
        const auto all = m_store.photos();
        for (const auto& root : roots) {
            auto* row = m_content->addChild<Row>();
            row->setSpacing(8);
            auto* path = row->addChild<Label>(root);
            path->setLayoutHints({.fillWidth = true});
            path->setElide(Label::Elide::Middle);
            path->setToolTip(root);
            const std::string prefix = root + "/";
            size_t count = 0;
            for (const auto& photo : all)
                if (photo.path.rfind(prefix, 0) == 0)
                    ++count;
            auto* countLabel = row->addChild<Label>(std::to_string(count) + " " + tr("photos"));
            countLabel->setColor(ColorId::DisabledText);
            auto* remove = row->addChild<Button>(tr("Remove"));
            remove->onClicked = [this, root] {
                m_scanner.removeRoot(root);
                rebuildWatches();
                refresh();
            };
        }
    }
    void chooseLibraryFolder() {
        m_chooser = std::make_unique<FileChooser>(&m_owner.window());
        m_chooser->setMode(FileChooser::Mode::OpenFolder);
        m_chooser->setTitle(tr("Choose a Folder"));
        m_chooser->onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
            bool added = false;
            for (const auto& path : paths)
                added = m_scanner.addRoot(path) || added;
            if (added) {
                rebuildWatches();
                m_scanner.scanAll();
            }
            refresh();
        };
        m_chooser->open();
    }
    // Watches every folder of the library through inotify; a change queues one
    // incremental rescan, however many events arrive together.
    void rebuildWatches() {
        m_watches.clear();
        constexpr size_t kMaxWatches = 1500;
        std::vector<std::string> directories;
        for (const auto& root : m_scanner.roots()) {
            if (directories.size() >= kMaxWatches)
                break;
            directories.push_back(root);
            try {
                for (const auto& entry : std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied)) {
                    if (directories.size() >= kMaxWatches)
                        break;
                    std::error_code error;
                    if (entry.is_directory(error))
                        directories.push_back(entry.path().string());
                }
            } catch (...) {
            }
        }
        const std::weak_ptr<std::atomic_bool> alive = m_alive;
        for (const auto& directory : directories) {
            m_watches.push_back(base::FileWatch::directory(directory, [this, alive](const std::string&) {
                const auto token = alive.lock();
                if (!token || !token->load())
                    return;
                scheduleLibraryRescan();
            }));
        }
    }
    void scheduleLibraryRescan() {
        if (m_watchTimer)
            return;
        m_watchTimer = Application::instance()->loop().startTimer(std::chrono::milliseconds(1200), false, [this] {
            m_watchTimer = 0;
            if (m_scanner.isScanning()) {
                scheduleLibraryRescan();
                return;
            }
            m_scanner.scanAll();
        });
    }
    std::string activePageTitle() const
    {
        if (m_page.rfind("album:", 0) == 0) {
            const auto id = std::stoll(m_page.substr(6));
            const auto albums = m_store.albums();
            const auto found = std::find_if(albums.begin(), albums.end(),
                                            [id](const Album& album) { return album.id == id; });
            if (found != albums.end())
                return found->name;
        }
        return pageTitle(m_page);
    }
    void openViewer(size_t index, bool animate = true) {
        if (index >= m_visible.size()) return;
        cancelHoverPreview();
        m_viewerIndex = index;
        const Photo& photo = m_visible[index];
        m_viewer->setPhotoList(m_visible, index);
        m_viewer->setPhoto(photo);
        m_viewer->setInfoPanelVisible(false);
        m_headerInfo->setChecked(false);
        m_headerTitle->setText(photo.name);
        m_headerTitle->setToolTip(photo.path);
        m_owner.window().setTitle(photo.name);
        m_headerPrevious->setEnabled(index > 0);
        m_headerNext->setEnabled(index + 1 < m_visible.size());
        m_headerFavorite->setChecked(photo.favorite);
        m_headerFavorite->setToolTip(photo.favorite ? tr("Unfavorite") : tr("Favorite"));
        m_headerTrash->setToolTip(photo.trashed ? tr("Delete Permanently") : tr("Move to Trash"));
        m_headerRestore->setVisible(photo.trashed);
        m_headerFlip->setChecked(false);
        m_headerSlideshow->setChecked(m_viewer->isSlideShowActive());
        m_headerFullScreen->setChecked(m_owner.window().states().fullScreen);
        m_viewer->setVisible(true); m_owner.setViewerActive(true); m_editing = false; m_editButton->setChecked(false); m_viewer->setEditing(false);
        requestLayout();
        if (!animate || !window()) {
            m_viewer->setOpacity(1);
            m_viewer->setTransform({});
            return;
        }
        m_viewer->setOpacity(0);
        m_viewer->setTransform({{}, .96});
        m_transition = std::make_unique<Animation>(window());
        m_transition->setDuration(std::chrono::milliseconds(220));
        m_transition->setEasing(Animation::Easing::OutCubic);
        m_transition->onUpdate = [this](double value) { m_viewer->setOpacity(value); m_viewer->setTransform({{}, .96 + .04 * value}); };
        m_transition->start();
    }
    void closeViewer() {
        if (!m_viewer->isVisible()) return;
        m_viewer->setSlideShow(false);
        setEditing(false);
        if (m_owner.window().states().fullScreen)
            toggleFullScreen();
        if (!window()) { finishCloseViewer(); return; }
        m_transition = std::make_unique<Animation>(window());
        m_transition->setDuration(std::chrono::milliseconds(180));
        m_transition->setEasing(Animation::Easing::InOutCubic);
        m_transition->onUpdate = [this](double value) { m_viewer->setOpacity(1 - value); m_viewer->setTransform({{}, 1 - .04 * value}); };
        m_transition->onFinished = [this] { finishCloseViewer(); };
        m_transition->start();
    }
    void moveViewer(int delta) { const auto next = int(m_viewerIndex) + delta; if (next >= 0 && next < int(m_visible.size())) openViewer(size_t(next)); }
    void toggleViewerFavorite() {
        if (m_viewerIndex >= m_visible.size())
            return;
        const auto id = m_visible[m_viewerIndex].id;
        const bool wasFavorite = m_visible[m_viewerIndex].favorite;
        m_store.setFavorite(id, !wasFavorite);
        if (m_page == "favorites" && wasFavorite) {
            m_page = "photos";
            m_sidebar->setCurrent(m_page);
            m_headerTitle->setText(pageTitle(m_page));
        }
        refresh();
        const auto found = std::find_if(m_visible.begin(), m_visible.end(),
                                        [id](const Photo& photo) { return photo.id == id; });
        if (found != m_visible.end())
            openViewer(size_t(std::distance(m_visible.begin(), found)));
        else
            closeViewer();
    }
    void trashViewer() { if (m_viewerIndex < m_visible.size()) { if (m_page == "trash") m_store.purge(m_visible[m_viewerIndex].id); else m_store.setTrashed(m_visible[m_viewerIndex].id, true); closeViewer(); refresh(); } }
    void restoreViewer() { if (m_viewerIndex < m_visible.size()) { m_store.setTrashed(m_visible[m_viewerIndex].id, false); closeViewer(); refresh(); } }
    void setEditing(bool enabled) { m_editing = enabled; m_viewer->setEditing(enabled); m_editButton->setChecked(enabled); }
    void toggleFullScreen() {
        const bool fullScreen = !m_owner.window().states().fullScreen;
        m_owner.window().setFullScreen(fullScreen);
        m_headerFullScreen->setChecked(fullScreen);
    }
    void setSlideShow(bool enabled) {
        if (m_slideTimer) {
            Application::instance()->loop().stopTimer(m_slideTimer);
            m_slideTimer = 0;
        }
        if (enabled && window()) {
            m_slideTimer = Application::instance()->loop().startTimer(std::chrono::seconds(m_slideSeconds), true, [this] {
                if (!m_viewer->isVisible() || m_visible.empty()) {
                    m_viewer->setSlideShow(false);
                    return;
                }
                openViewer((m_viewerIndex + 1) % m_visible.size());
            });
        }
        m_headerSlideshow->setChecked(enabled);
    }
    void finishCloseViewer() {
        m_viewer->setVisible(false);
        m_owner.setViewerActive(false);
        m_editing = false;
        m_viewer->setEditing(false);
        m_viewer->setOpacity(1);
        m_viewer->setTransform({});
        m_owner.window().setTitle(tr("Photos"));
        m_headerTitle->setText(activePageTitle());
        m_headerTitle->setToolTip({});
        requestLayout();
        if (m_refreshPending) {
            m_refreshPending = false;
            refresh();
        }
    }

    void copyViewerImage() {
        if (m_viewerIndex >= m_visible.size()) return;
        const auto& photo = m_visible[m_viewerIndex];
        // Copy to clipboard as file URI list + plain text path.
        MimeData mime;
        mime.setUrls({"file://" + photo.path});
        mime.setText(photo.path);
        Clipboard::setMimeData(mime);
        if (m_toast) m_toast->show(tr("Image copied to clipboard"));
    }

    void openInFolderViewer() {
        if (m_viewerIndex >= m_visible.size()) return;
        const auto& photo = m_visible[m_viewerIndex];
        const auto folder = std::filesystem::path(photo.path).parent_path().string();
        std::error_code ec;
        if (std::filesystem::exists(folder, ec)) {
            // Use xdg-open which forwards to the file manager.
            std::string cmd = "xdg-open \"" + folder + "\" >/dev/null 2>&1 &";
            (void)std::system(cmd.c_str());
        }
    }

    PhotosWindow& m_owner; PhotoStore& m_store; LibraryScanner& m_scanner; SidebarList* m_sidebar = nullptr; Label* m_appTitle = nullptr; WindowHeader* m_header = nullptr; View* m_sidebarGap = nullptr; Label* m_headerTitle = nullptr; RoundImageButton* m_viewerBack = nullptr; RoundImageButton* m_editButton = nullptr; RoundImageButton *m_headerPrevious = nullptr, *m_headerNext = nullptr, *m_headerZoomOut = nullptr, *m_headerZoomIn = nullptr, *m_headerReset = nullptr, *m_headerFlip = nullptr, *m_headerFullScreen = nullptr, *m_headerSlideshow = nullptr, *m_headerFavorite = nullptr, *m_headerCopy = nullptr, *m_headerOpenFolder = nullptr, *m_headerInfo = nullptr, *m_headerRestore = nullptr, *m_headerTrash = nullptr; SearchField* m_search = nullptr; Button* m_import = nullptr; Slider* m_tileSlider = nullptr; double m_tileWidth = 150; RoundImageButton* m_viewOptions = nullptr; std::unique_ptr<Menu> m_viewMenu; enum class Grouping { Day, Month, Year, None } m_grouping = Grouping::Day; enum class SortOrder { DateNewest, DateOldest, Name, Size } m_sort = SortOrder::DateNewest; std::set<int64_t> m_selection; int64_t m_selectionAnchor = -1; std::vector<PhotoTile*> m_tiles; Row* m_selectionBar = nullptr; Label* m_selectionCount = nullptr; bool m_dragActive = false; TextField* m_albumName = nullptr; Button* m_createAlbum = nullptr; Row* m_quickBar = nullptr; ScrollView* m_scroll = nullptr; Column* m_content = nullptr; Label* m_status = nullptr; Viewer* m_viewer = nullptr; std::unique_ptr<Menu> m_photoMenu; std::unique_ptr<Animation> m_transition; std::unique_ptr<Toast> m_toast; std::vector<Photo> m_visible; std::vector<Grid*> m_photoGrids; size_t m_viewerIndex = 0; int m_gridColumns = 4; int m_slideTimer = 0; std::string m_page; bool m_editing = false; bool m_refreshPending = false; HoverPreview* m_preview = nullptr; int m_hoverTimer = 0; Photo m_hoverPhoto; PointF m_hoverAnchor; std::vector<base::Subscription> m_subscriptions;
    // Scan progress, library folders and live change watching.
    ProgressBar* m_scanBar = nullptr; std::unique_ptr<FileChooser> m_chooser; std::vector<base::FileWatch> m_watches; int m_watchTimer = 0; size_t m_renderLimit = 600; std::shared_ptr<std::atomic_bool> m_alive = std::make_shared<std::atomic_bool>(true);
    // Preferences, dialogs and the keyboard shortcut help.
    RoundImageButton* m_settingsButton = nullptr; std::unique_ptr<DialogWindow> m_settingsDialog; std::unique_ptr<DialogWindow> m_shortcutsDialog; std::unique_ptr<DialogWindow> m_renameDialog; int m_slideSeconds = 5;
};
}
PhotosWindow::PhotosWindow(std::string database) : m_store(std::move(database)), m_scanner(m_store) {
    m_window = std::make_unique<Window>(); m_window->setTitle(tr("Photos")); m_window->setMinimumSize({860, 560}); m_window->resize({1120, 720});
    // SDK handles size/maximized persistence automatically in ~/.config/lingmo/photos.conf.
    m_window->setRestoresSize("photos");

    m_about = std::make_unique<AboutDialog>(m_window.get()); m_about->setName(tr("Photos")); m_about->setIconSource("photo"); m_about->setDescription(tr("Manage, browse and edit your photo library."));
    m_menu = std::make_unique<GlobalMenu>(Application::instance()->sessionBus(), [this](int32_t id) { if (id == 2) { if (m_root) static_cast<Root*>(m_root)->importFolder(); } else if (id == 3) Application::instance()->quit(); else if (id == 5) showAbout(); else if (m_menuAction) m_menuAction(id); });
    m_root = new Root(*this, m_store, m_scanner); m_window->setContentView(std::unique_ptr<View>(m_root));
    if (m_window->backgroundGlassAvailable()) {
        m_window->setBackgroundColor(Color{0, 0, 0, 0});
        GlassMaterial glass;
        glass.blurSigma = 20;
        if (Theme::current().darkMode) { glass.tintRed = glass.tintGreen = 0.18; glass.tintBlue = 0.20; }
        m_window->setBackgroundGlass(glass);
    } else {
        m_window->setBackgroundGlass(std::nullopt);
        m_window->setBackgroundColor(Theme::current().background);
    }
    m_window->setBackgroundBlur({0, 0, 220, 720}, Theme::current().windowRadius);
    m_scanner.scanAll();
}
PhotosWindow::~PhotosWindow() = default;
void PhotosWindow::show() { m_window->show(); }
void PhotosWindow::showAbout() { m_about->show(); }
void PhotosWindow::showSettings() { if (m_menuAction) m_menuAction(21); }
void PhotosWindow::showShortcuts() { if (m_menuAction) m_menuAction(22); }
Window& PhotosWindow::window() { return *m_window; }
void PhotosWindow::openFile(const std::string& path)
{
    auto* root = static_cast<Root*>(m_root);
    std::error_code error;
    auto absolutePath = std::filesystem::absolute(path, error);
    if (error) {
        root->showOpenError(path + " (" + error.message() + ")");
        return;
    }
    absolutePath = absolutePath.lexically_normal();
    if (!std::filesystem::is_regular_file(absolutePath, error) || error) {
        root->showOpenError(path + (error ? " (" + error.message() + ")" : ""));
        return;
    }

    int width = 0;
    int height = 0;
    if (!gdk_pixbuf_get_file_info(absolutePath.c_str(), &width, &height)) {
        width = 0;
        height = 0;
    }

    const auto bytes = std::filesystem::file_size(absolutePath, error);
    if (error) {
        root->showOpenError(path + " (" + error.message() + ")");
        return;
    }
    const auto modified = std::filesystem::last_write_time(absolutePath, error);
    if (error) {
        root->showOpenError(path + " (" + error.message() + ")");
        return;
    }

    Photo photo;
    photo.path = absolutePath.string();
    photo.name = absolutePath.filename().string();
    photo.folder = absolutePath.parent_path().string();
    photo.captured = imageDate(modified);
    photo.format = absolutePath.extension().string();
    photo.width = width;
    photo.height = height;
    photo.bytes = static_cast<int64_t>(bytes);
    try {
        m_store.upsert(photo);
        const auto stored = m_store.photoByPath(photo.path);
        if (!stored) {
            root->showOpenError(path);
            return;
        }
        root->openPhoto(*stored);
    } catch (const std::exception& exception) {
        root->showOpenError(path + " (" + exception.what() + ")");
    }
}
void PhotosWindow::setViewerActive(bool active) { if (m_menu) m_menu->setViewerActive(active); }
void PhotosWindow::refresh() { if (m_root) m_root->requestLayout(); }
} // namespace Photos
