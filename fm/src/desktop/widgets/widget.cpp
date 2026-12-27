// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktop/widgets/widget.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>

#include <curl/curl.h>

#include "base/event_loop.h"
#include "base/dbus.h"
#include "base/settings.h"
#include "core/config.h"
#include "ui/dialog_window.h"
#include "ui/layout.h"
#include "ui/label.h"
#include "ui/text_field.h"
#include "base/i18n.h"
#include "desktop/widgets/calendarwidget.h"
#include "desktop/widgets/batterywidget.h"
#include "desktop/widgets/clockwidget.h"
#include "desktop/widgets/nowplayingwidget.h"
#include "desktop/widgets/noteswidget.h"
#include "desktop/widgets/weatherwidget.h"
#include "desktop/widgets/systemwidget.h"
#include "desktop/widgets/worldclockwidget.h"
#include "desktop/widgets/countdownwidget.h"
#include "desktop/widgets/countdown_config.h"
#include "desktop/widgets/networkspeedwidget.h"
#include "desktop/widgets/todowidget.h"
#include "desktop/widgets/launcherwidget.h"
#include "desktop/widgets/widgetlayer.h"
#include "desktop/widgets/widgetstyle.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "ui/window.h"

namespace fm {

bool widgetMonochrome(const ui::View* view)
{
    for (auto* p=view; p; p=p->parent())
        if (const auto* layer=dynamic_cast<const WidgetLayer*>(p)) return layer->monochrome();
    return false;
}
ui::Theme widgetTheme(const ui::View* view)
{
    auto theme=ui::Theme::current();
    if (widgetMonochrome(view)) {
        theme.highlight=theme.text.withAlpha(.72);
        theme.highlightedText=theme.background;
    }
    return theme;
}


namespace {

constexpr double kRemoveInset = 8;
constexpr double kRemoveSize = 22;
constexpr double kDragDistance = 4;
constexpr double kContentPaddingX = widgetstyle::kPadding;
constexpr double kContentPaddingY = widgetstyle::kPadding;

ui::PointF removeCentre(const ui::RectF&)
{
    // macOS puts the edit control at the card's top-left, a white disc with a
    // dark minus.
    return {kRemoveInset + kRemoveSize / 2, kRemoveInset + kRemoveSize / 2};
}

} // namespace

DesktopWidget::DesktopWidget(WidgetLayer& layer, WidgetKind kind, WidgetSize size)
    : m_layer(layer)
    , m_kind(kind)
    , m_size(size)
{
    setTracksHover(true);
    setClipsChildren(true);
    setChildClipRadius(kWidgetRadius);
    setCursorShape(ui::CursorShape::Default);
    std::vector<std::string> command;
    switch (kind) {
    case WidgetKind::Clock: case WidgetKind::WorldClock: command={"lingmo-clock"}; break;
    case WidgetKind::Calendar: command={"lingmo-calendar"}; break;
    case WidgetKind::System: case WidgetKind::NetworkSpeed: command={"lingmo-system-monitor"}; break;
    case WidgetKind::Battery: command={"lingmo-settings","-m","battery"}; break;
    case WidgetKind::Weather: command={"lingmo-settings","-m","desktopwidgets"}; break;
    default: break;
    }
    if (!command.empty()) {
        setToolTip(Lingmo::I18n::dtr("lingmo-filemanager","Click to open · Drag to move · Right-click for options"));
        onClicked=[command] {
            auto* bus=base::dbus::Connection::session();
            if(bus)base::dbus::Proxy(bus,"org.lingmo.AppRuntime","/AppRuntime","org.lingmo.AppRuntime")
                .send("launchCommand",command.front(),command,std::string(),std::string());
        };
    }
}

DesktopWidget::~DesktopWidget()
{
    // Guard every deferred callback against a widget that has gone away: the
    // settings dialog's Save runs after the card can be removed, and it must
    // not touch a dead card. Closing the dialog here also routes its window
    // through the deferred release, never a raw delete of a shown window.
    *m_alive = false;
    if (m_configDialog)
        m_configDialog->close();
}

bool DesktopWidget::configurable() const
{
    return m_kind==WidgetKind::WorldClock || m_kind==WidgetKind::Countdown || m_kind==WidgetKind::Launcher;
}
void DesktopWidget::configure()
{
    auto tr=[](const char* text){return Lingmo::I18n::dtr("lingmo-filemanager",text);};
    if(!window() || !configurable())return;
    if(m_configDialog && m_configDialog->window()){m_configDialog->show();return;}
    // The desktop is a trusted window on its own Wayland connection: it cannot
    // be the transient parent of a dialog on the application's connection, so
    // the dialog opens parentless, like the desktop's delete/empty-trash
    // confirmations (which also pass a null parent).
    m_configDialog=std::make_unique<ui::DialogWindow>(nullptr,tr("Widget Settings"),420);
    auto* column=m_configDialog->setContent<ui::Column>();column->setMargins({16,16,16,16});column->setSpacing(10);
    base::Settings settings(fm::settingsFile());
    auto* error=column->addChild<ui::Label>();error->setWrap(true);error->setLayoutHints({.fillWidth=true});error->setColor(ui::accent::red);
    auto* save=column->addChild<ui::DialogButton>(tr("Save"),true);
    auto alive=m_alive;

    if(m_kind==WidgetKind::Countdown){
        // Each card keeps its own event, target time and accent colour, under
        // Countdown/<instanceId>/, falling back to the legacy shared keys.
        const std::string prefix=m_id.empty()?std::string("Countdown/"):"Countdown/"+m_id+"/";
        const std::string nameKey=prefix+"Name",targetKey=prefix+"Target",accentKey=prefix+"Accent";
        column->addChild<ui::Label>(tr("Event name"));
        auto* name=column->addChild<ui::TextField>(settings.stringValue(nameKey,settings.stringValue("Countdown/Name",std::string())));
        name->setLayoutHints({.fillWidth=true});
        column->addChild<ui::Label>(tr("Target date and time"));
        auto* date=column->addChild<DateField>();date->setLayoutHints({.fillWidth=true});
        date->setValue(settings.stringValue(targetKey,settings.stringValue("Countdown/TargetDate",std::string())));
        column->addChild<ui::Label>(tr("Accent colour"));
        auto* accent=column->addChild<AccentPicker>();accent->setLayoutHints({.fillWidth=true});
        const std::string accentStr=settings.stringValue(accentKey,std::string());
        if(accentStr.size()==6&&std::all_of(accentStr.begin(),accentStr.end(),[](char c){return std::isxdigit(static_cast<unsigned char>(c));}))
            accent->setAccent(ui::Color::rgb(std::stoul(accentStr,nullptr,16)));
        save->onClicked=[this,alive,error,name,date,accent,nameKey,targetKey,accentKey]{
            if(!*alive)return;
            (void)error;
            base::Settings s(fm::settingsFile());
            s.setValue(nameKey,name->text());
            s.setValue(targetKey,date->value());
            const std::string hex=accent->accentHex();
            if(hex.empty())s.remove(accentKey);else s.setValue(accentKey,hex);
            s.sync();
            m_layer.retranslate();m_configDialog->close();
        };
    } else {
        std::vector<std::pair<std::string,ui::TextField*>> fields;
        auto field=[&](const std::string& key,const std::string& label,const std::string& fallback){
            column->addChild<ui::Label>(label);
            auto* entry=column->addChild<ui::TextField>(settings.stringValue(key,fallback));entry->setLayoutHints({.fillWidth=true});
            fields.emplace_back(key,entry);
        };
        if(m_kind==WidgetKind::WorldClock){
            const char* defaults[]={"America/New_York","Europe/London","Asia/Shanghai","Asia/Tokyo"};
            for(int i=0;i<4;++i)field("WorldClock/Zone"+std::to_string(i+1),std::string(tr("Time zone"))+" "+std::to_string(i+1),defaults[i]);
            auto* note=column->addChild<ui::Label>(tr("Use IANA names such as Asia/Shanghai. Leave a field empty to hide that city."));note->setWrap(true);note->setLayoutHints({.fillWidth=true});
        } else field("Launcher/Pins",tr("Application IDs, separated by commas"),"lingmo-filemanager,lingmo-settings,lingmo-terminal");
        save->onClicked=[this,alive,fields,error]{
            if(!*alive)return;
            if(m_kind==WidgetKind::WorldClock)for(const auto& [key,field]:fields)if(!field->text().empty()&&!worldClockTime(field->text(),std::time(nullptr)).valid){error->setText(Lingmo::I18n::tr("Enter a valid IANA time zone."));return;}
            base::Settings settings(fm::settingsFile());for(const auto& [key,field]:fields)settings.setValue(key,field->text());settings.sync();
            m_layer.retranslate();m_configDialog->close();
        };
    }
    m_configDialog->show();
}

void DesktopWidget::setSize(WidgetSize size)
{
    if (m_size == size) return;
    // The layer owns geometry and the matching glass mask; update together.
    m_size = size;
    requestLayout(); requestPaint();

}

void DesktopWidget::setInstanceId(std::string id)
{
    if (m_id == id)
        return;
    m_id = std::move(id);
    instanceIdChanged();
}

WidgetPlacement DesktopWidget::placement() const
{
    const ui::RectF card = geometry();
    return {m_kind, m_size, card.x, card.y, m_id};
}

void DesktopWidget::setEditing(bool editing)
{
    if (m_editing == editing)
        return;
    m_editing = editing;
    setTransform({});
    setLayered(false);
    requestPaint();
}

ui::RectF DesktopWidget::blurRect() const
{
    const ui::RectF card = localRect();
    const ui::PointF origin = mapToWindow(card.topLeft());
    return {origin.x, origin.y, card.width, card.height};
}

void DesktopWidget::retranslate()
{
    retranslateContent();
    requestLayout();
    requestPaint();
}

ui::RectF DesktopWidget::contentRect() const
{
    const ui::RectF card = localRect();
    return {kContentPaddingX, kContentPaddingY, std::max(0.0, card.width - kContentPaddingX * 2),
            std::max(0.0, card.height - kContentPaddingY * 2)};
}

bool DesktopWidget::frosted() const
{
    const ui::Window* window = this->window();
    return window && window->backgroundGlassAvailable();
}

ui::CursorShape DesktopWidget::cursorShape() const
{
    if (m_dragging)
        return ui::CursorShape::Grabbing;
    return m_hovered ? (m_editing ? ui::CursorShape::Grab : onClicked ? ui::CursorShape::Pointer : ui::CursorShape::Default) : ui::CursorShape::Default;
}

void DesktopWidget::layout()
{
    ui::View::layout();
    layoutContent();
}

void DesktopWidget::paint(ui::Painter& painter)
{
    const ui::Theme& theme = widgetTheme(this);
    const ui::RectF card = localRect();
    // The compositor blurs the card's silhouette behind the window; the fill is
    // a light tint over it. Without the blur the card is its own background.
    // Apple's full-colour widgets read as near-opaque white cards; the glass
    // only tints them toward the wallpaper.
    ui::Color fill;
    if (frosted()) fill = theme.darkMode ? ui::Color{28, 28, 30, 220} : ui::Color{255, 255, 255, 225};
    else fill = theme.darkMode ? ui::Color{28, 28, 30, 255} : ui::Color{255, 255, 255, 255};
    if (m_hovered && !m_dragging)
        fill = fill.lighter(theme.darkMode ? 1.06 : 1.01);

    const double shadowBlur = m_dragging ? 30 : m_hovered ? 24 : 18;
    const int shadowAlpha = theme.darkMode ? (m_dragging ? 140 : m_hovered ? 110 : 80)
                                           : (m_dragging ? 80 : m_hovered ? 50 : 30);
    painter.drawShadow(card, kWidgetRadius, shadowBlur, ui::Color {0, 0, 0, uint8_t(shadowAlpha)},
                       {0, m_dragging ? 10.0 : m_hovered ? 4.0 : 3.0});
    const ui::Color border = m_editing ? theme.highlight
            : (m_hovered || m_dragging) ? theme.text.withAlpha(0.14)
                                        : theme.text.withAlpha(0.06);
    painter.drawRoundedRect(card, {kWidgetRadius, 0, ui::Corners::Continuous}, fill,
                            m_editing ? 1.5 : 1.0, border);

    if (!m_editing) {
        // A hairline where the light catches the top of the card.
        const int highlightAlpha = frosted() ? (theme.darkMode ? 22 : 60)
                                             : (theme.darkMode ? 18 : 40);
        painter.drawHorizontalLine(card.x + kWidgetRadius, card.y + 0.5,
                                   std::max(0.0, card.width - kWidgetRadius * 2),
                                   ui::Color {255, 255, 255, uint8_t(highlightAlpha)}, 1);
    }

    paintContent(painter);

    // Weather, Notes, Clock and Countdown paint their own card background over
    // the chrome; restore the hover/edit ring on top of it.
    if (m_hovered || m_dragging || m_editing)
        painter.drawRoundedRect(card, {kWidgetRadius, 0, ui::Corners::Continuous},
                                ui::Color {0, 0, 0, 0}, m_editing ? 1.5 : 1.0, border);

    if (m_editing) {
        const ui::PointF centre = removeCentre(card);
        const ui::RectF button {centre.x - kRemoveSize / 2, centre.y - kRemoveSize / 2, kRemoveSize,
                                kRemoveSize};
        painter.fillEllipse(button, ui::Color {255, 255, 255, 238});
        painter.strokeRoundedRect(button, button.height / 2, ui::Color {0, 0, 0, 34}, 1);
        painter.drawHorizontalLine(button.x + 6, std::round(button.y + button.height / 2),
                                   std::max(0.0, button.width - 12), ui::Color {38, 38, 40, 235}, 2);
    }
}

void DesktopWidget::pointerEnter()
{
    m_hovered = true;
    requestPaint();
}

void DesktopWidget::pointerLeave()
{
    m_hovered = false;
    requestPaint();
}

void DesktopWidget::hoverChanged()
{
    m_hovered = isHovered();
    requestPaint();
}

void DesktopWidget::pointerPress(const ui::PointerEvent& event)
{
    m_layer.raiseWidget(this);
    if (event.button == ui::MouseButton::Right) {
        m_layer.showWidgetMenu(this, mapToWindow(event.position));
        return;
    }
    if (event.button != ui::MouseButton::Left)
        return;
    if (m_editing) {
        const ui::PointF centre = removeCentre(localRect());
        const ui::RectF button {centre.x - kRemoveSize / 2, centre.y - kRemoveSize / 2, kRemoveSize,
                                kRemoveSize};
        if (button.contains(event.position)) {
            // The card is this event's receiver: remove it once the event is
            // over, not under the pointer's own dispatch.
            m_layer.removeWidgetDeferred(this);
            return;
        }
    }
    m_pressed = true;
    m_dragging = false;
    m_pressWindow = mapToWindow(event.position);
    m_dragOrigin = geometry().topLeft();
}

void DesktopWidget::pointerMove(const ui::PointerEvent& event)
{
    if (!m_pressed)
        return;
    const ui::PointF current = mapToWindow(event.position);
    const ui::PointF delta = current - m_pressWindow;
    if (!m_dragging && (std::abs(delta.x) > kDragDistance || std::abs(delta.y) > kDragDistance))
        m_dragging = true;
    if (!m_dragging)
        return;
    m_layer.moveWidget(this, {m_dragOrigin.x + delta.x, m_dragOrigin.y + delta.y}, false);

}

void DesktopWidget::pointerRelease(const ui::PointerEvent& event)
{
    if (!m_pressed)
        return;
    const bool dragged = m_dragging;
    m_pressed = false;
    m_dragging = false;
    if (dragged) {
        m_layer.moveWidget(this, geometry().topLeft(), true);
    } else if (!m_editing && onClicked && localRect().contains(event.position)) {
        onClicked();
    }
    (void)event;
    requestPaint();
}

std::unique_ptr<DesktopWidget> createDesktopWidget(WidgetLayer& layer, WidgetKind kind, WidgetSize size)
{
    switch (kind) {
    case WidgetKind::Clock:
        return std::make_unique<ClockWidget>(layer, size);
    case WidgetKind::Calendar:
        return std::make_unique<CalendarWidget>(layer, size);
    case WidgetKind::System:
        return std::make_unique<SystemWidget>(layer, size);
    case WidgetKind::Battery:
        return std::make_unique<BatteryWidget>(layer, size);
    case WidgetKind::NowPlaying:
        return std::make_unique<NowPlayingWidget>(layer, size);
    case WidgetKind::Notes:
        return std::make_unique<NotesWidget>(layer, size);
    case WidgetKind::Weather:
        return std::make_unique<WeatherWidget>(layer, size);
    case WidgetKind::WorldClock:
        return std::make_unique<WorldClockWidget>(layer, size);
    case WidgetKind::Countdown:
        return std::make_unique<CountdownWidget>(layer, size);
    case WidgetKind::NetworkSpeed:
        return std::make_unique<NetworkSpeedWidget>(layer, size);
    case WidgetKind::Todo:
        return std::make_unique<TodoWidget>(layer, size);
    case WidgetKind::Launcher:
        return std::make_unique<LauncherWidget>(layer, size);
    }
    return nullptr;
}

} // namespace fm
