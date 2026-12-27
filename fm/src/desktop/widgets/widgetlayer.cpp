// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktop/widgets/widgetlayer.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <random>
#include <string>

#include "base/event_loop.h"
#include "base/i18n.h"
#include "desktop/widgets/widget.h"
#include "ui/animation.h"
#include "ui/menu.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/popup_glass.h"
#include "ui/theme.h"
#include "ui/window.h"

static const char* tr(const char* text) { return Lingmo::i18n::dtr("lingmo-filemanager", text); }

namespace fm {

namespace {

// The widget grid is the widgets' own, not the desktop icons'. A card's
// smallest edge is 176 (Small); a Medium/Large edge is 368 = 2 × 176 + 16.
// So a cell of 176 + kWidgetGap (16) = 192 makes every size a whole number of
// cells minus one gap, and aligning a card's top-left to cell×N + 8 keeps it
// centred in its cells with a uniform 16 px gap to its neighbours.
constexpr double kWidgetCell = 176 + 16;
constexpr double kWidgetInset = 8; // (kWidgetCell - 176) / 2

void refreshAppearance(ui::View* view)
{
    view->requestLayout();view->requestPaint();
    for(const auto& child:view->children())refreshAppearance(child.get());
}

bool intersects(const ui::RectF& a, const ui::RectF& b)
{
    return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

ui::RectF expanded(const ui::RectF& rect, double amount)
{
    return {rect.x - amount, rect.y - amount, rect.width + amount * 2, rect.height + amount * 2};
}

std::string newWidgetId(WidgetKind kind)
{
    static const uint64_t seed = std::random_device {}();
    static std::atomic<uint64_t> counter {0};
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::string(widgetKindKey(kind)) + "-" + std::to_string(seed) + "-"
            + std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(now).count()) + "-"
            + std::to_string(++counter);
}

} // namespace

WidgetLayer::WidgetLayer()
{
    setName("desktop-widgets");
    setClipsChildren(false);
}

WidgetLayer::~WidgetLayer()
{
    *m_alive = false;
    m_menu.reset();
}

void WidgetLayer::setDesktopWindow(ui::Window* window)
{
    m_window = window;
    if (m_window && m_workArea.width <= 0 && m_window->workArea().width > 0)
        m_workArea = m_window->workArea();
    updateBlur();
}

void WidgetLayer::setWorkArea(const ui::RectF& area)
{
    if (area == m_workArea)
        return;
    m_workArea = area;
    layout();
    updateBlur();
}

void WidgetLayer::setEditing(bool editing)
{
    if (m_editing == editing)
        return;
    m_editing = editing;
    for (DesktopWidget* widget : m_widgets) {
        widget->setEditing(editing);refreshAppearance(widget);
    }
}

ui::PointF WidgetLayer::clamped(ui::PointF position, ui::SizeF size) const
{
    if (m_workArea.width <= 0 || m_workArea.height <= 0)
        return position;
    const double maxX = std::max(m_workArea.x, m_workArea.right() - size.width);
    const double maxY = std::max(m_workArea.y, m_workArea.bottom() - size.height);
    position.x = std::clamp(position.x, m_workArea.x, maxX);
    position.y = std::clamp(position.y, m_workArea.y, maxY);
    return position;
}

ui::PointF WidgetLayer::snapped(ui::PointF position) const
{
    // Snap the card's top-left to the widgets' own grid, centred in its cells.
    const ui::RectF area = m_workArea.width > 0 ? m_workArea : localRect();
    const double ox = area.x;
    const double oy = area.y;
    return {ox + std::round((position.x - ox - kWidgetInset) / kWidgetCell) * kWidgetCell + kWidgetInset,
            oy + std::round((position.y - oy - kWidgetInset) / kWidgetCell) * kWidgetCell + kWidgetInset};
}

bool WidgetLayer::overlaps(const ui::RectF& rect) const
{
    for (const DesktopWidget* widget : m_widgets) {
        if (intersects(expanded(widget->geometry(), kWidgetGap / 2), expanded(rect, 1)))
            return true;
    }
    return false;
}

ui::PointF WidgetLayer::freePosition(ui::SizeF size) const
{
    const ui::RectF area = m_workArea.width > 0 ? m_workArea : localRect();
    // Walk the shared widget grid in row-major order and take the first cell
    // whose card fits inside the work area without touching another card. The
    // cell pitch is the same for every size, so neighbours keep a uniform gap.
    const int columns = std::max(1, int((area.width - kWidgetInset * 2) / kWidgetCell));
    const int rows = std::max(1, int((area.height - kWidgetInset * 2) / kWidgetCell));
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const ui::PointF topLeft {area.x + kWidgetInset + column * kWidgetCell,
                                      area.y + kWidgetInset + row * kWidgetCell};
            const ui::RectF candidate {topLeft.x, topLeft.y, size.width, size.height};
            if (candidate.right() > area.right() + 0.5 || candidate.bottom() > area.bottom() + 0.5)
                continue;
            if (!overlaps(candidate))
                return topLeft;
        }
    }
    // Every slot is taken: let the cards overlap rather than not appear.
    return {area.x + kWidgetInset, area.y + kWidgetInset};
}

DesktopWidget* WidgetLayer::create(const WidgetPlacement& placement)
{
    std::unique_ptr<DesktopWidget> widget =
            createDesktopWidget(*this, placement.kind, placement.size);
    if (!widget)
        return nullptr;
    const ui::SizeF size = widgetSizeSpec(placement.size);
    const ui::PointF position = clamped({placement.x, placement.y}, size);
    widget->setInstanceId(placement.id.empty() ? newWidgetId(placement.kind) : placement.id);
    widget->setGeometry({position.x, position.y, size.width, size.height});
    DesktopWidget* raw = widget.get();
    addChild(std::move(widget));
    m_widgets.push_back(raw);
    return raw;
}

void WidgetLayer::setAppearance(bool visible, int colorMode, bool desktopActive)
{
    setVisible(visible);
    const bool mono = colorMode == 1 || (colorMode == 0 && !desktopActive);
    if (m_monochrome != mono) {
        m_monochrome = mono;
        for (auto* widget : m_widgets) refreshAppearance(widget);
    }
    updateBlur();
}

double WidgetLayer::flowHeight() const
{
    double bottom = 0;
    for (auto* widget : m_widgets) bottom = std::max(bottom, widget->geometry().bottom());
    return bottom;
}

void WidgetLayer::addWidget(WidgetKind kind, WidgetSize size)
{
    const ui::SizeF spec = widgetSizeSpec(size);
    const ui::PointF position = freePosition(spec);
    DesktopWidget* widget = create({kind, size, position.x, position.y});
    if (!widget)
        return;
    widget->setEditing(m_editing);

    updateBlur();
    if (onChanged)
        onChanged();
}

void WidgetLayer::addWidgetAt(WidgetKind kind, WidgetSize size, ui::PointF windowPosition)
{
    const auto spec = widgetSizeSpec(size);
    const auto centre = mapFromWindow(windowPosition);
    const auto position = clamped(snapped({centre.x - spec.width / 2, centre.y - spec.height / 2}), spec);
    auto* widget = create({kind, size, position.x, position.y});
    if (!widget)
        return;
    widget->setEditing(m_editing);
    updateBlur();
    if (onChanged)
        onChanged();
}

void WidgetLayer::setGalleryBlurRect(ui::RectF rect)
{
    if (m_galleryBlur == rect)
        return;
    m_galleryBlur = rect;
    updateBlur();
}

void WidgetLayer::raiseWidget(DesktopWidget* widget)
{
    if (m_flow) { raiseChild(widget); return; }
    const auto found = std::find(m_widgets.begin(), m_widgets.end(), widget);
    if (found == m_widgets.end() || found + 1 == m_widgets.end())
        return;
    m_widgets.erase(found);
    m_widgets.push_back(widget);
    raiseChild(widget);
    // The order is what the layout stores, so a card raised by hand is saved.
    if (onChanged)
        onChanged();
}

void WidgetLayer::removeWidget(DesktopWidget* widget)
{
    const auto found = std::find(m_widgets.begin(), m_widgets.end(), widget);
    if (found == m_widgets.end())
        return;

    if (m_dragWidget == widget) {
        m_dragWidget = nullptr;
        m_dragPreview = {};
    }
    // Remove from list immediately so it is not returned by placements() etc.
    m_widgets.erase(found);

    // Menu and edit-button callers defer removal until input dispatch ends.
    // Do not retain widget pointers in animations after a host is hidden.
    takeChild(widget);
    layout();
    updateBlur();
    if (onChanged) onChanged();

}

void WidgetLayer::removeWidgetDeferred(DesktopWidget* widget)
{
    auto* loop=base::EventLoop::current();
    if(!loop){removeWidget(widget);return;}
    auto alive=m_alive;
    loop->post([this,widget,alive]{if(*alive)removeWidget(widget);});
}

void WidgetLayer::setPlacements(const std::vector<WidgetPlacement>& placements)
{
    m_menu.reset();
    m_dragWidget = nullptr;
    m_dragPreview = {};
    for(auto* widget:m_widgets)takeChild(widget);
    m_widgets.clear();bool assignedIds=false;
    for(const auto& placement:placements){create(placement);assignedIds=assignedIds||placement.id.empty();}
    for(auto* widget:m_widgets)widget->setEditing(m_editing);
    layout();updateBlur();
    if(assignedIds&&onChanged)onChanged();
}

std::vector<WidgetPlacement> WidgetLayer::placements() const
{
    std::vector<WidgetPlacement> result;
    for(auto* widget:m_widgets)result.push_back(widget->placement());
    return result;
}

void WidgetLayer::layout()
{
    double x=0,y=0,rowHeight=0;
    for(auto* widget:m_widgets){
        const auto card=widget->geometry();
        if(m_flow){
            const auto size=widgetSizeSpec(widget->size());
            if(x>0&&x+size.width>geometry().width+.5){x=0;y+=rowHeight+kWidgetGap;rowHeight=0;}
            widget->setGeometry({x,y,size.width,size.height});x+=size.width+kWidgetGap;rowHeight=std::max(rowHeight,size.height);
        }else{
            const auto position=clamped(card.topLeft(),card.size());
            if(position!=card.topLeft())widget->setGeometry({position.x,position.y,card.width,card.height});
        }
    }
    updateBlur();
}

void WidgetLayer::paint(ui::Painter& painter)
{
    if ((!m_dragWidget && !m_dropHover) || m_flow)
        return;
    const ui::RectF area = m_workArea.width > 0 ? m_workArea : localRect();
    if (area.width <= 0 || area.height <= 0)
        return;

    const ui::Theme& theme = widgetTheme(this);

    // A focus grid drawn only while a card is in hand. Its lines sit where a
    // card's edges may settle — at kWidgetInset plus whole cells — so each
    // line marks a real landing column or row. Lines near the dragged card
    // glow brighter and fade to nothing farther away, giving the resting
    // desktop a clean look and the drag a clear "focus" pull.
    const ui::RectF focus = m_dragPreview.width > 0 ? m_dragPreview : ui::RectF {0, 0, 1, 1};
    const double cx = focus.x + focus.width / 2;
    const double cy = focus.y + focus.height / 2;
    // Distance at which a line becomes essentially invisible (~0.25 alpha).
    const double reach = kWidgetCell * 1.35;
    const double maxAlpha = theme.darkMode ? 0.55 : 0.42;
    auto fade = [&](double distance) -> double {
        if (distance >= reach)
            return 0.0;
        return maxAlpha * std::exp(-(distance * distance) / (2.0 * reach * reach / 9.0));
    };

    const ui::Color ink = theme.highlight;
    const double firstX = area.x + kWidgetInset;
    const double firstY = area.y + kWidgetInset;
    for (double x = firstX; x <= area.right() + 0.5; x += kWidgetCell) {
        const double alpha = fade(std::abs(x - cx));
        if (alpha <= 0.01)
            continue;
        painter.drawVerticalLine(x, area.y, area.height, ink.withAlpha(alpha), 1);
    }
    for (double y = firstY; y <= area.bottom() + 0.5; y += kWidgetCell) {
        const double alpha = fade(std::abs(y - cy));
        if (alpha <= 0.01)
            continue;
        painter.drawHorizontalLine(area.x, y, area.width, ink.withAlpha(alpha), 1);
    }

    // The outline just outside the card marks the cell it will settle into.
    if (m_dragPreview.width > 0 && m_dragPreview.height > 0) {
        const ui::RectF outline = m_dragPreview.adjusted(-3, -3, 6, 6);
        painter.drawRoundedRect(outline, {kWidgetRadius + 3, 0, ui::Corners::Continuous},
                                ui::Color {0, 0, 0, 0}, 1.5,
                                theme.highlight.withAlpha(theme.darkMode ? 0.60 : 0.45));
    }
}

void WidgetLayer::setWidgetSize(DesktopWidget* widget,WidgetSize size)
{
    const auto spec=widgetSizeSpec(size);const auto position=clamped(widget->geometry().topLeft(),spec);
    widget->setSize(size);widget->setGeometry({position.x,position.y,spec.width,spec.height});
    layout();updateBlur();if(onChanged)onChanged();
}

void WidgetLayer::moveWidget(DesktopWidget* widget,ui::PointF position,bool finished)
{
    const auto card=widget->geometry();
    if(m_flow){
        widget->setGeometry({position.x,position.y,card.width,card.height});
        if(!finished)return;
        std::stable_sort(m_widgets.begin(),m_widgets.end(),[](auto* a,auto* b){
            const double ay=a->geometry().y+a->geometry().height/2,by=b->geometry().y+b->geometry().height/2;
            return ay==by?a->geometry().x<b->geometry().x:ay<by;
        });
        layout();if(onChanged)onChanged();return;
    }
    // While dragging the card follows its snapped cell, and the layer paints
    // the desktop grid behind it so the alignment is visible.
    const ui::PointF where = clamped(snapped(position), card.size());
    widget->setGeometry({where.x, where.y, card.width, card.height});
    if (!finished && !m_dragWidget && onCardDragStarted)
        onCardDragStarted();
    const bool wasDragging = m_dragWidget != nullptr;
    m_dragWidget = finished ? nullptr : widget;
    m_dragPreview = finished ? ui::RectF() : ui::RectF {where.x, where.y, card.width, card.height};
    if (finished && wasDragging && onCardDragEnded)
        onCardDragEnded();
    updateBlur();
    if (finished && onChanged) onChanged();
    requestPaint();
}

namespace {
const WidgetDragPayload* dragPayload(const ui::DropOffer& offer)
{
    const ui::DragSource* source = offer.localSource();
    if (!source || !source->context)
        return nullptr;
    return static_cast<const WidgetDragPayload*>(source->context);
}
} // namespace

bool WidgetLayer::canDrop(const ui::DropOffer& offer) const
{
    return dragPayload(offer) != nullptr;
}

void WidgetLayer::dragEnter(const ui::DragEvent& event)
{
    dragUpdate(event);
}

uint32_t WidgetLayer::dragUpdate(const ui::DragEvent& event)
{
    const WidgetDragPayload* payload = dragPayload(*event.offer);
    if (!payload)
        return ui::NoAction;
    const ui::SizeF spec = widgetSizeSpec(payload->size);
    const ui::PointF where = clamped(snapped({event.position.x - spec.width / 2,
                                              event.position.y - spec.height / 2}), spec);
    m_dropHover = true;
    m_dragPreview = ui::RectF {where.x, where.y, spec.width, spec.height};
    requestPaint();
    return ui::CopyAction;
}

void WidgetLayer::dragLeave()
{
    m_dropHover = false;
    m_dragPreview = {};
    requestPaint();
}

uint32_t WidgetLayer::drop(const ui::DragEvent& event)
{
    const WidgetDragPayload* payload = dragPayload(*event.offer);
    m_dropHover = false;
    m_dragPreview = {};
    requestPaint();
    if (!payload)
        return ui::NoAction;
    const ui::SizeF spec = widgetSizeSpec(payload->size);
    const ui::PointF where = clamped(snapped({event.position.x - spec.width / 2,
                                              event.position.y - spec.height / 2}), spec);
    DesktopWidget* widget = create({payload->kind, payload->size, where.x, where.y});
    if (!widget)
        return ui::NoAction;
    widget->setEditing(m_editing);
    updateBlur();
    if (onChanged)
        onChanged();
    return ui::CopyAction;
}

void WidgetLayer::showWidgetMenu(DesktopWidget* widget,ui::PointF windowPosition)
{
    if(!m_window)return;
    m_menu=std::make_unique<ui::Menu>();auto* menu=m_menu.get();
    menu->addItem(tr("Remove Widget"),[this,widget]{removeWidgetDeferred(widget);});
    if(widget->configurable()){
        auto alive=widget->alive();
        menu->addItem(tr("Widget Settings…"),[widget,alive]{if(*alive)widget->configure();});
    }
    auto* sizes=menu->addSubmenu(tr("Widget Size"));
    for(auto size:{WidgetSize::Small,WidgetSize::Medium,WidgetSize::Large}){
        const char* label=size==WidgetSize::Small?tr("Small"):size==WidgetSize::Medium?tr("Medium"):tr("Large");
        const auto index=sizes->addItem(label,[this,widget,size]{setWidgetSize(widget,size);});sizes->setItemChecked(index,widget->size()==size);
    }
    menu->addSeparator();menu->addItem(tr("Edit Widgets…"),[this]{if(onEditWidgets)onEditWidgets();});
    menu->popup(m_window,windowPosition);
}

void WidgetLayer::updateBlur()
{
    if(!m_window||m_flow)return;
    const bool gallery=m_galleryBlur.width>0&&m_galleryBlur.height>0;
    const bool cards=isVisible()&&!m_widgets.empty();
    auto clear=[this]{m_window->setBackgroundGlass(std::nullopt);m_window->setBackgroundBlur({},0);m_window->setBackgroundBlurShape(ui::Path());};
    if((!gallery&&!cards)||!m_window->backgroundGlassAvailable()){clear();return;}
    ui::Path shape;auto bounds=gallery?m_galleryBlur:m_widgets.front()->blurRect();
    if(gallery)shape.addRoundedRect(m_galleryBlur,24,24);
    if(cards)for(auto* widget:m_widgets){
        const auto card=widget->blurRect();shape.addRoundedRect(card,kWidgetRadius,kWidgetRadius);
        const double right=std::max(bounds.right(),card.right()),bottom=std::max(bounds.bottom(),card.bottom());
        bounds.x=std::min(bounds.x,card.x);bounds.y=std::min(bounds.y,card.y);bounds.width=right-bounds.x;bounds.height=bottom-bounds.y;
    }
    bounds=bounds.adjusted(-48,-48,48,48);const auto area=localRect();const auto origin=mapToWindow(area.topLeft());
    const ui::RectF windowArea{origin.x,origin.y,area.width,area.height};
    const double right=std::min(bounds.right(),windowArea.right()),bottom=std::min(bounds.bottom(),windowArea.bottom());
    bounds.x=std::max(bounds.x,windowArea.x);bounds.y=std::max(bounds.y,windowArea.y);bounds.width=std::max(0.0,right-bounds.x);bounds.height=std::max(0.0,bottom-bounds.y);
    if(bounds.width<=0||bounds.height<=0){clear();return;}
    auto glass=ui::popupGlass(ui::Theme::current().darkMode);glass.tintAlpha=.28;glass.blurSigma=12;glass.displacement=8;
    m_window->setBackgroundGlass(glass);m_window->setTranslucentSubpixelText(false);m_window->setBackgroundBlur(bounds,0);m_window->setBackgroundBlurShape(shape);
}

void WidgetLayer::retranslate()
{
    for(auto* widget:m_widgets)widget->retranslate();
}
} // namespace fm
