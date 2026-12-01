// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/dock/dock_preview.h"

#include <algorithm>
#include <cmath>

#include "shell/dock/dock.h"
#include "shell/dock/dock_thumbnail_view.h"
#include "shell/dock/dock_window.h"
#include "shell/screenshot/screen_grabber.h"
#include "shell/shell.h"
#include "shell/shell_data.h"
#include "shell/shell_host.h"
#include "shell/shell_window.h"
#include "ui/embedded_window.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wm/window.h"
#include "wm/window_manager.h"

namespace Lingmo::Shell {

namespace {

constexpr double kWidth = 360;
constexpr double kPadding = 10;
constexpr double kRowHeight = 60;
constexpr double kRowGap = 2;
constexpr double kPictureWidth = 104;
constexpr double kPictureHeight = 54;
constexpr size_t kMaximumRows = 8;
constexpr auto kFresh = std::chrono::milliseconds(1000);

} // namespace

class DockPreview::Row : public ui::View
{
public:
    Row(DockPreview *preview, const DockModel::WindowInfo &window)
        : m_preview(preview)
        , m_id(window.id)
        , m_active(window.active)
    {
        m_picture = addChild<DockThumbnailView>();
        m_label = addChild<ui::Label>();
        m_label->setElide(ui::Label::Elide::Right);
        m_label->setText(window.title);
    }

    uint64_t windowId() const { return m_id; }
    void setPicture(const ui::Bitmap &bitmap) { m_picture->setImage(bitmap); }
    void setHovered(bool hovered)
    {
        if (hovered == m_hovered)
            return;
        m_hovered = hovered;
        requestPaint();
    }

    void layout() override
    {
        const ui::RectF area = localRect();
        m_picture->setGeometry({8, (area.height - kPictureHeight) / 2, kPictureWidth, kPictureHeight});
        const double textX = 8 + kPictureWidth + 12;
        const ui::SizeF hint = m_label->sizeHint();
        m_label->setGeometry({textX, (area.height - hint.height) / 2,
                              std::max(0.0, area.width - textX - 12), hint.height});
    }

    void paint(ui::Painter &painter) override
    {
        if (!m_hovered && !m_active)
            return;
        const ui::Theme &theme = ui::Theme::current();
        const uint8_t alpha = m_active ? 40 : 28;
        const ui::Color tint {theme.highlight.r, theme.highlight.g, theme.highlight.b, alpha};
        painter.drawSmoothRectangle(localRect(), theme.smallRadius, tint);
    }

private:
    DockPreview *m_preview;
    uint64_t m_id = 0;
    bool m_active = false;
    bool m_hovered = false;
    DockThumbnailView *m_picture = nullptr;
    ui::Label *m_label = nullptr;
};

class DockPreview::Root : public ui::View
{
public:
    explicit Root(DockPreview *preview)
        : m_preview(preview)
    {
    }

    bool acceptsPointer() const override { return true; }

    void pointerEnter() override
    {
        m_preview->m_pointerInside = true;
        if (m_preview->pointerEntered)
            m_preview->pointerEntered();
    }

    void pointerLeave() override
    {
        m_preview->m_pointerInside = false;
        setHovered(nullptr);
        if (m_preview->pointerLeft)
            m_preview->pointerLeft();
    }

    void pointerMove(const ui::PointerEvent &event) override { setHovered(m_preview->rowAt(event.position)); }
    void pointerPress(const ui::PointerEvent &event) override { setHovered(m_preview->rowAt(event.position)); }
    void pointerRelease(const ui::PointerEvent &event) override
    {
        if (event.button != ui::MouseButton::Left)
            return;
        if (DockPreview::Row *row = m_preview->rowAt(event.position))
            m_preview->rowClicked(row);
    }

private:
    void setHovered(DockPreview::Row *row)
    {
        for (DockPreview::Row *candidate : m_preview->m_rows)
            candidate->setHovered(candidate == row);
    }

    DockPreview *m_preview;
};

DockPreview::DockPreview(DockWindow *dock, Shell *shell)
    : m_dock(dock)
    , m_shell(shell)
{
}

DockPreview::~DockPreview()
{
    *m_alive = false;
    m_window.reset();
}

bool DockPreview::isShown() const
{
    return m_window && !m_window->isHidden();
}

void DockPreview::hide()
{
    ++m_generation;
    m_pointerInside = false;
    if (m_window)
        m_window->hide();
}

DockPreview::Row *DockPreview::rowAt(const ui::PointF &position) const
{
    for (Row *row : m_rows) {
        const ui::RectF geometry = row->geometry();
        if (position.x >= geometry.x && position.x < geometry.x + geometry.width
            && position.y >= geometry.y && position.y < geometry.y + geometry.height)
            return row;
    }
    return nullptr;
}

void DockPreview::rowClicked(Row *row)
{
    m_dock->dock().applications().activateWindow(row->windowId());
    hide();
    if (activated)
        activated();
}

void DockPreview::show(const std::string &key, std::vector<DockModel::WindowInfo> windows,
                       const base::PointF &target)
{
    if (windows.empty()) {
        hide();
        return;
    }
    ++m_generation;
    m_key = key;
    const size_t count = std::min(windows.size(), kMaximumRows);
    const double height = 2 * kPadding + count * kRowHeight + (count - 1) * kRowGap;

    const DockSettings::Direction direction = m_dock->dock().settings().direction();
    const bool across = direction != DockSettings::Bottom;
    const ui::Theme &theme = ui::Theme::current();
    const double gap = theme.smallSpacing;

    const base::Rect dock = m_dock->panelRect();
    const base::Rect windowRect = m_dock->window()->geometry();
    const Shell::Output *output = m_shell->output({});
    base::Rect available = output ? m_shell->workArea(*output) : base::Rect();
    available.translate(-windowRect.x(), -windowRect.y());
    const auto within = [](double position, double size, double start, double length) {
        return std::round(std::max(start, std::min(position - size / 2, start + length - size)));
    };
    double x = 0;
    double y = 0;
    if (across) {
        x = direction == DockSettings::Left ? dock.x() + dock.width() + gap : dock.x() - gap - kWidth;
        y = within(target.y(), height, available.y(), available.height());
    } else {
        x = within(target.x(), kWidth, available.x(), available.width());
        y = dock.y() - gap - height;
    }

    ui::PopupPlacement placement;
    placement.anchorRect = {x, y, 1, 1};
    placement.anchor = ui::PopupAnchor::TopLeft;
    placement.gravity = ui::PopupAnchor::BottomRight;
    placement.flipX = placement.flipY = placement.slide = false;

    if (!m_window) {
        m_window = ui::Window::createPopup(m_dock->window()->window(), placement, true);
        m_root = new Root(this);
        m_window->setContentView(std::unique_ptr<ui::View>(m_root));
        m_window->onCloseRequested = [this] { hide(); };
    }

    while (!m_root->children().empty())
        m_root->takeChild(m_root->children().front().get());
    m_rows.clear();
    for (size_t i = 0; i < count; ++i) {
        auto row = std::make_unique<Row>(this, windows[i]);
        Row *raw = row.get();
        m_root->addChild(std::move(row));
        raw->setGeometry({kPadding, kPadding + i * (kRowHeight + kRowGap), kWidth - 2 * kPadding,
                          kRowHeight});
        m_rows.push_back(raw);
    }

    m_window->resize({kWidth, height});
    m_window->setPopupPlacement(placement);
    m_window->show();

    ShellWindow *popup =
            m_shell->host()->windowFor(static_cast<ui::EmbeddedWindow *>(m_window.get()));
    if (popup) {
        const render::GlassParams glass = theme.darkMode ? popupGlass(0.17, 0.17, 0.19, 0.6)
                                                         : popupGlass(1, 1, 1, 0.6);
        popup->setBackgroundBlur({0, 0, int(kWidth), int(height)}, int(std::lround(theme.mediumRadius)),
                                 glass);
    }

    for (Row *row : m_rows)
        requestPicture(row);
}

void DockPreview::requestPicture(Row *row)
{
    if (!m_grabber || !m_shell->windowManager())
        return;
    const uint64_t id = row->windowId();
    const auto now = std::chrono::steady_clock::now();
    const auto found = m_pictures.find(id);
    if (found != m_pictures.end() && now - found->second.taken < kFresh) {
        row->setPicture(found->second.image);
        return;
    }
    wm::Window *window = m_shell->windowManager()->windowById(id);
    if (!window)
        return;
    // A minimized window already has the picture taken of it as it went.
    if (!window->minimizedSnapshot().isNull()) {
        m_pictures[id] = {window->minimizedSnapshot(), now};
        row->setPicture(window->minimizedSnapshot());
        return;
    }
    const uint64_t generation = m_generation;
    m_grabber->grabWindow(window, false,
                          [this, alive = m_alive, generation, id](std::vector<ui::Bitmap> images) {
                              if (!*alive || generation != m_generation)
                                  return;
                              if (images.empty() || images.front().isNull())
                                  return;
                              m_pictures[id] = {images.front(), std::chrono::steady_clock::now()};
                              for (Row *candidate : m_rows) {
                                  if (candidate->windowId() == id)
                                      candidate->setPicture(images.front());
                              }
                          });
}

} // namespace Lingmo::Shell
