// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/statusbar/status_bar_window.h"
#include "shell/dock/dock_settings.h"
#include "shell/taskbar_host.h"
#include "ui/painter.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>

#include <sys/epoll.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/locale.h"
#include "core/main_loop.h"
#include "input/seat.h"
#include "input/xkb_tracker.h"
#include "shell/shell_data.h"
#include "shell/shell_window.h"
#include "shell/wallpaper/wallpaper.h"
#include "shell/statusbar/clock_format.h"
#include "shell/statusbar/fcitx_status.h"
#include "shell/statusbar/shelf_tray.h"
#include "shell/statusbar/status_bar.h"
#include "shell/statusbar/device_usage.h"
#include "shell/statusbar/status_bar_backdrop.h"
#include "shell/statusbar/status_icon.h"
#include "shell/statusbar/status_items_view.h"
#include "shell/statusbar/system_tray_view.h"
#include "shell/statusbar/vpn_notifier.h"
#include "ui/embedded_window.h"
#include "ui/cell_layout.h"
#include "ui/path.h"
#include "ui/theme.h"
#include "wm/status_items.h"
#include "wm/window.h"
#include "wm/window_manager.h"

namespace Lingmo::Shell {

using Panel = StatusBarPanels::Panel;

// The bar's row; a press between its items closes every popup.
class StatusBarWindow::Root final : public ui::RowLayout
{
public:
    explicit Root(StatusBarWindow *bar)
        : m_bar(bar)
    {
        setName("statusbar");
        setSpacing(0);
    }

    bool acceptsPointer() const override { return true; }

protected:
    void pointerPress(const ui::PointerEvent &) override { m_bar->closePopups(); }

    void layout() override
    {
        ui::RowLayout::layout();
        // A theme change lays every window out again; the system's dark
        // mode is the bar's fallback.
        if (ui::Theme::generation() != m_themeGeneration) {
            m_themeGeneration = ui::Theme::generation();
            core::mainLoop()->post([bar = m_bar, alive = std::weak_ptr<bool>(m_bar->m_alive)] {
                if (alive.lock())
                    bar->updateLook();
            });
        }
    }

    // The plate moves with its item, wherever in the row it sits, and so do
    // the applications' items.
    void childrenLaidOut() override
    {
        if (m_bar->m_statusItems)
            m_bar->m_statusItems->placeItems();
        m_bar->updateGlass();
    }

private:
    StatusBarWindow *m_bar;
    uint64_t m_themeGeneration = 0;
};

// The menu bar's slot: what it holds fills it.
class MenuSlot final : public ui::View
{
protected:
    void layout() override
    {
        for (const auto &child : children())
            child->setGeometry(localRect());
    }
};

StatusBarWindow::StatusBarWindow(Shell *shell, std::unique_ptr<StatusBar> statusBar)
    : m_shell(shell)
    , m_statusBar(std::move(statusBar))
    , m_backdrop(std::make_unique<StatusBarBackdrop>())
{
    base::dbus::Connection *bus = m_shell->bus();
    m_vpnNotifier = std::make_unique<VpnNotifier>(bus);
    m_vpnNotifier->openSettings = [shell] { shell->openSettings({"-m", "vpn"}); };
    m_window = std::make_unique<ShellWindow>(shell, wm::WindowRole::Panel);
    m_window->setFocusPolicy(wm::FocusPolicy::NoFocus);
    m_window->window()->setBackgroundColor(ui::Color {0, 0, 0, 0});
    auto root = std::make_unique<Root>(this);
    m_root = root.get();

    // Empty until the menu bar's component plugs in.
    m_menuSlot = m_root->addChild<MenuSlot>();
    m_menuSlot->setName("menubar");
    ui::LayoutHints fill;
    fill.fillWidth = true;
    fill.fillHeight = true;
    m_menuSlot->setLayoutHints(fill);
    m_menuSlot->setClipsChildren(true);

    m_agentControl = m_root->addChild<StopItem>(this);
    m_agentControl->setName("agent-control");
    m_agentControl->setVisible(false);
    m_agentControl->onClicked = [this](const ui::PointerEvent &) {
        closePopups();
        if (onStopAgentControl)
            onStopAgentControl();
    };

    m_statusItems = m_root->addChild<StatusItemsView>(
            this, shell->windowManager() ? shell->windowManager()->statusItems() : nullptr);
    m_statusItems->setName("status-items");
    m_statusItems->onWidthChanged = [this] { layoutRow(); };

    SystemTrayView::Host trayHost;
    trayHost.closePanels = [this] { closePanels(); };
    trayHost.closeMenuBar = [this] {
        if (m_menuBar)
            m_menuBar->closeMenu();
    };
    trayHost.closePopups = [this] { closePopups(); };
    trayHost.availableGeometry = [this] { return availableGeometry(); };
    trayHost.origin = [this] {
        const base::Point origin = activeWindow()->geometry().topLeft();
        return ui::PointF {double(origin.x()), double(origin.y())};
    };
    m_tray = m_root->addChild<SystemTrayView>(this, &m_statusBar->systemTray(), std::move(trayHost));
    m_tray->setName("tray");
    m_tray->onCountChanged = [this] { layoutRow(); };

    const auto statusIcon = [this](const char *name, Panel panel) {
        StatusIcon *icon = m_root->addChild<StatusIcon>(this);
        icon->setName(name);
        icon->onClicked = [this, panel](const ui::PointerEvent &) { togglePanel(panel); };
        icon->onPreferredWidthChanged = [this] { layoutRow(); };
        return icon;
    };
    m_volume = statusIcon("volume", Panel::Volume);
    m_network = statusIcon("network", Panel::Network);
    m_battery = statusIcon("battery", Panel::Battery);
    m_battery->setIconWidth(iconSize() + 6);
    m_control = statusIcon("control", Panel::ControlCenter);
    m_control->setIconName("control");
    m_notification = statusIcon("notifications", Panel::NotificationCenter);
    m_notification->setIconName("notifications");
    m_notification->setVisible(false);
    // The recording capsule: right of the tray, left of the clock.
    m_recordingItem = m_root->addChild<RecordingItem>(this);
    m_recordingItem->onPreferredWidthChanged = [this] { layoutRow(); };
    m_recordingItem->onClicked = [this](const ui::PointerEvent &) {
        if (m_recordingActive && onStopRecording)
            onStopRecording();
    };
    m_recordingTimer.setInterval(std::chrono::seconds(1));
    m_recordingTimer.onTimeout = [this] {
        ++m_recordingSeconds;
        m_recordingItem->setElapsed(m_recordingSeconds);
    };
    m_search = m_root->addChild<StatusIcon>(this);
    m_search->setName("taskbar-search");
    m_search->setGlyph("search");
    m_search->setLabel(Lingmo::i18n::tr("Search"));
    m_search->onClicked = [this](const ui::PointerEvent &) {
        // The focused search overlay, org.lingmo.Search, not the launcher's
        // own search field; the shell token lets its field take focus.
        if (base::dbus::Connection *bus = m_statusBar->sessionBus())
            base::dbus::Proxy(bus, "org.lingmo.Search", "/org/lingmo/Search", "org.lingmo.Search")
                    .send("toggle", m_shell->activationToken());
    };
    m_search->setVisible(false);
    m_clock = m_root->addChild<ClockItem>(this);
    m_clock->onClicked = [this](const ui::PointerEvent &) {
        // On the taskbar the capsule stops the recording; the clock always
        // opens the notification centre.
        if (m_recordingActive && !m_efficientMode) {
            closePopups();
            if (onStopRecording)
                onStopRecording();
        } else {
            togglePanel(Panel::NotificationCenter);
        }
    };
    m_clock->onPreferredWidthChanged = [this] { layoutRow(); };

    // The efficient-mode shelf replaces the tray and the clock with one row of
    // ChromeOS-style chips; normal mode keeps both and hides this.
    m_shelfTray = m_root->addChild<ShelfTray>(this);
    m_shelfTray->setVisible(false);
    m_shelfTray->onPreferredWidthChanged = [this] { layoutRow(); };
    m_shelfTray->onChipClicked = [this](ShelfTray::Chip chip) {
        switch (chip) {
        case ShelfTray::Chip::Layout:
            // The fcitx5 tray's left click toggles the input method; without
            // fcitx the chip has no input method to switch.
            if (m_fcitx && m_fcitx->available())
                m_fcitx->toggle();
            else
                togglePanel(Panel::ControlCenter);
            break;
        case ShelfTray::Chip::Count:
        case ShelfTray::Chip::Date:
            togglePanel(Panel::NotificationCenter);
            break;
        default:
            togglePanel(Panel::ControlCenter);
            break;
        }
    };

    if (bus) {
        m_fcitx = std::make_unique<FcitxStatus>(bus);
        m_subscriptions.push_back(m_fcitx->changed.connect([this] {
            updateShelfTray();
            layoutRow();
        }));
    }

    m_window->setContentView(std::move(root));

    // The clock, in the primary language's words.
    m_clockFd = timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC | TFD_NONBLOCK);
    if (m_clockFd >= 0) {
        m_clockWatch = core::mainLoop()->watch(m_clockFd, EPOLLIN, [this](uint32_t) {
            uint64_t expirations = 0;
            // Fails with ECANCELED when the system time was set.
            [[maybe_unused]] const ssize_t size = read(m_clockFd, &expirations, sizeof(expirations));
            updateClock();
        });
    }
    m_subscriptions.push_back(m_statusBar->timeFormatChanged.connect([this] { updateClock(); }));

    Battery &battery = m_statusBar->battery();
    m_subscriptions.push_back(battery.changed.connect([this] { updateBattery(); }));
    m_subscriptions.push_back(battery.showPercentageChanged.connect([this] { updateBattery(); }));

    m_subscriptions.push_back(m_backdrop->changed.connect([this] { updateLook(); }));
    m_subscriptions.push_back(
            m_statusBar->statusSettings().blurSigmaChanged.connect([this] { updateGlass(); }));
    m_subscriptions.push_back(
            m_statusBar->statusSettings().opacityChanged.connect([this] { updateGlass(); }));
    if (bus)
        setDeviceUsage(DeviceUsage::create(&m_shell->tasks()));
    m_subscriptions.push_back(m_shell->outputsChanged.connect([this] { updateGeometry(); }));
    // The theme's dark mode stands in while nothing behind the bar was judged.
    m_subscriptions.push_back(m_window->mappedChanged.connect([this] { updateLook(); }));

    updateGeometry();
    updateGlass();
    updateBattery();
    updateIndicators();
    updateLook();
    updateClock();
    m_window->show();
    if (wm::StatusItems *items = m_shell->windowManager() ? m_shell->windowManager()->statusItems() : nullptr) {
        items->setBar(m_window->surface(), m_window->shellSurface());
        m_subscriptions.push_back(items->committed.connect([this] { activeWindow()->requestFrame(); }));
        updateStatusItemLimits();
        updateLook();
    }
}

StatusBarWindow::~StatusBarWindow()
{
    m_modeChanged.reset();
    m_subscriptions.clear();
    m_panelSubscriptions.clear();
    m_indicatorsChanged.reset();
    m_deviceUsageChanged.reset();
    m_backdrop->follow(nullptr);
    if (m_taskbarRoot && m_taskbarHost) {
        std::unique_ptr<ui::View> root = m_taskbarHost->takeTaskbarStatusArea();
        if (root) {
            auto *taskbarRoot = static_cast<Root *>(root.get());
            while (!taskbarRoot->children().empty()) {
                ui::View *child = taskbarRoot->children().front().get();
                m_root->addChild(taskbarRoot->takeChild(child));
            }
        }
        m_taskbarRoot = nullptr;
    }
    if (wm::StatusItems *items = m_shell->windowManager() ? m_shell->windowManager()->statusItems() : nullptr)
        items->setBar(nullptr, nullptr);
    m_window.reset();
    if (m_clockWatch)
        core::mainLoop()->unwatch(m_clockWatch);
    if (m_clockFd >= 0)
        close(m_clockFd);
}

int StatusBarWindow::taskbarWidth() const
{
    double width = 12;
    for (const auto &child : activeRoot()->children()) {
        if (child.get() != m_menuSlot && child->isVisible())
            width += std::max(0.0, child->layoutHints().preferredWidth);
    }
    const auto *output = m_shell->output({});
    return std::clamp(int(std::ceil(width)), 1, output ? std::max(1, output->bounds.width() * 2 / 3) : 600);
}

void StatusBarWindow::followDesktopMode(DockSettings &settings, TaskbarHost &taskbar)
{
    m_dockSettings = &settings;
    m_taskbarHost = &taskbar;
    const auto apply = [this, &settings] {
        const bool efficient = settings.efficientMode();
        if (efficient == m_efficientMode) return;
        closePopups();
        m_efficientMode = efficient;
        moveStatusAreaToTaskbar(efficient);
        if (efficient) {
            m_window->setBackgroundBlur(base::Rect(), 0);
            m_barBlurApplied = false;
            m_barBlurRect = {};
            m_barBlurGlass = {};
            m_blurPlate = {};
        }
        if (m_menuBar) m_menuBar->closeMenu();
        m_menuSlot->setVisible(!efficient);
        // ChromeOS-style shelf hides the dedicated control-center, notification
        // and volume icons in efficient mode. The clock opens the notification
        // centre, the launcher holds quick settings, and audio panels appear
        // only when needed.
        m_notification->setVisible(false);
        m_control->setVisible(!efficient);
        m_volume->setVisible(!efficient);
        // The tray keeps its own chip on the shelf, three icons wide at most.
        m_tray->setEfficient(efficient);
        m_statusBar->appMenuRegistrar().setEnabled(!efficient);
        if (wm::StatusItems *items = m_shell->windowManager()
                                             ? m_shell->windowManager()->statusItems()
                                             : nullptr) {
            ShellWindow *host = activeWindow();
            items->setBar(host->surface(), host->shellSurface());
        }
        updateClock();
        updateShelfTray();
        // The recording indicator moves between the clock's plate and the
        // taskbar's capsule with the mode.
        setRecording(m_recordingActive);
        updateScale();
        layoutRow();
        updateGeometry();
        updateStatusItemLimits();
        updateLook();
    };
    m_modeChanged = settings.efficientModeChanged.connect(apply);
    m_subscriptions.push_back(settings.taskbarSearchChanged.connect([this] { layoutRow(); }));
    m_subscriptions.push_back(settings.taskbarHeightChanged.connect([this] { updateScale(); }));
    m_subscriptions.push_back(settings.iconSizeChanged.connect([this] { updateScale(); }));
    apply();
}

ShellWindow *StatusBarWindow::activeWindow() const
{
    return m_efficientMode && m_taskbarHost ? m_taskbarHost->window() : m_window.get();
}

void StatusBarWindow::moveStatusAreaToTaskbar(bool taskbar)
{
    if (taskbar) {
        auto root = std::make_unique<Root>(this);
        m_taskbarRoot = root.get();
        while (!m_root->children().empty()) {
            ui::View *child = m_root->children().front().get();
            root->addChild(m_root->takeChild(child));
        }
        m_taskbarHost->setTaskbarStatusArea(std::move(root), [this] {
            m_taskbarRoot = nullptr;
            m_taskbarHost = nullptr;
            m_dockSettings = nullptr;
        });
        return;
    }

    std::unique_ptr<ui::View> root = m_taskbarHost->takeTaskbarStatusArea();
    if (!root)
        return;
    auto *taskbarRoot = static_cast<Root *>(root.get());
    while (!taskbarRoot->children().empty()) {
        ui::View *child = taskbarRoot->children().front().get();
        m_root->addChild(taskbarRoot->takeChild(child));
    }
    m_taskbarRoot = nullptr;
}

void StatusBarWindow::updateGeometry()
{
    if (m_geometryUpdating) return;
    const Shell::Output *output = m_shell->output({});
    if (!output) return;
    m_geometryUpdating = true;
    m_window->setOutput(output->name);
    if (m_efficientMode) {
        const int width = taskbarWidth();
        const base::Rect panel = m_taskbarHost->panelRect();
        // The taskbar's alignment moves its application group, not the status
        // area: the tray, the clock and the notification button keep the
        // right end, where a taskbar's are expected.
        const int x = panel.right() - width;
        if (m_taskbarRoot)
            m_taskbarRoot->setGeometry({double(x), double(panel.y()), double(width), double(panel.height())});
        // The bar's own surface keeps a single pixel so it stays mapped while
        // the taskbar draws the status area. It parks on the output's far
        // corner, flush with the taskbar's right end, so that its position
        // still reports the output's size instead of a fixed origin. Nothing
        // reads it in this mode: it paints nothing, takes no input, holds no
        // exclusive zone and blurs nothing.
        m_window->setGeometry(base::Rect(output->bounds.right(), output->bounds.bottom() - 1, 1, 1));
        m_window->clearExclusiveZone();
        m_window->setInputRegion(base::Region{});
        m_window->setBackgroundBlur(base::Rect(), 0);
        taskbarWidthChanged(width);
    } else {
        m_window->setGeometry(base::Rect(output->bounds.x(), output->bounds.y(), output->bounds.width(), kHeight));
        m_window->setExclusiveZone(wm::ScreenEdge::Top, kHeight);
        m_window->setInputRegion(std::nullopt);
    }
    updateGlass(); updateStatusItemLimits();
    m_geometryUpdating = false;
}

void StatusBarWindow::updateStatusItemLimits()
{
    wm::StatusItems *items = m_shell->windowManager() ? m_shell->windowManager()->statusItems() : nullptr;
    if (!items || !m_window)
        return;
    // An item may take up to a third of the bar.
    ShellWindow *host = activeWindow();
    const base::Rect geometry = host->geometry();
    items->setBarOrigin(geometry.topLeft());
    const int barHeight = m_dockSettings ? m_dockSettings->taskbarHeight()
                                         : DockSettings::kDefaultTaskbarHeight;
    items->setLimits(m_efficientMode ? barHeight : kHeight,
                     std::max(kHeight, geometry.width() / 3));
}

void StatusBarWindow::setWallpaper(Wallpaper *wallpaper)
{
    m_wallpaper = wallpaper;
    m_backdrop->follow(wallpaper);
    updateLook();
}

bool StatusBarWindow::lightContentsAt(const ui::RectF& rect) const
{
    if (m_efficientMode) return ui::Theme::current().darkMode;
    if(!m_wallpaper || !m_window || rect.width<=0 || rect.height<=0)return lightContents();
    const auto geometry=m_window->geometry();
    const auto sample=m_wallpaper->sampleBehind({rect.x+geometry.x(),rect.y+geometry.y(),rect.width,rect.height});
    if(!sample.valid)return lightContents();
    return BarBackdrop::prefersWhite(BarBackdrop::relativeLuminance(sample.red,sample.green,sample.blue));
}

bool StatusBarWindow::lightContents() const
{
    if (m_efficientMode) return ui::Theme::current().darkMode;
    return m_lightContents;
}

bool StatusBarWindow::panelOpen() const
{
    for (StatusBarPanels *panels : m_panels) {
        for (Panel panel : {Panel::ControlCenter, Panel::Network, Panel::Bluetooth, Panel::Volume, Panel::Battery,
                            Panel::NotificationCenter}) {
            if (panels->hasPanel(panel) && panels->isOpen(panel))
                return true;
        }
    }
    return false;
}

void StatusBarWindow::updateLook()
{
    // What is behind the bar decides; the system's dark mode while nothing
    // has been judged.
    const bool light = m_efficientMode ? ui::Theme::current().darkMode
            : m_backdrop->isValid() ? m_backdrop->useLightForeground() : ui::Theme::current().darkMode;
    m_lightContents = light;
    if (m_menuBar)
        m_menuBar->barChanged();
    m_tray->barChanged();
    m_statusItems->barChanged();
    if (wm::StatusItems *items = m_shell->windowManager() ? m_shell->windowManager()->statusItems() : nullptr) {
        items->setAppearance(light, textColor().argb());
    }
    for (StatusIcon *icon : {m_volume, m_network, m_battery, m_control, m_notification})
        icon->updateLook();
    m_recordingItem->updateLook();
    m_clock->updateLook();
    updateShelfTray();
    m_agentControl->updateLook();
}

void StatusBarWindow::platePainted()
{
    updateGlass();
}

static const BarItem *findPlate(const ui::View *view)
{
    if (!view->isVisible())
        return nullptr;
    if (const auto *item = dynamic_cast<const BarItem *>(view); item && item->isPlateShown())
        return item;
    for (const auto &child : view->children()) {
        if (const BarItem *item = findPlate(child.get()))
            return item;
    }
    return nullptr;
}

void StatusBarWindow::updateGlass()
{
    if (!m_window || !m_root)
        return;
    if (m_efficientMode)
        return;
    const StatusBarSettings &settings = m_statusBar->statusSettings();
    const double sigma = settings.blurSigma();
    const double opacity = settings.opacity();
    // A clear bar keeps the plate's own blur for its popups, as it always had.
    if (sigma <= 0.0 || opacity <= 0.0) {
        if (m_barBlurApplied) {
            m_barBlurApplied = false;
            m_barBlurRect = {};
            m_barBlurGlass = {};
            m_blurPlate = {};
            m_window->setBackgroundBlur(base::Rect(), 0);
        }
        updatePlateBlur();
        return;
    }
    const base::Rect geometry = m_window->geometry();
    const base::Rect rect(0, 0, geometry.width(), geometry.height());
    render::GlassParams glass;
    glass.enabled = false;
    glass.plainSigma = float(sigma);
    glass.opacity = float(opacity);
    if (m_barBlurApplied && rect == m_barBlurRect && m_barBlurGlass == glass)
        return;
    m_barBlurApplied = true;
    m_barBlurRect = rect;
    m_barBlurGlass = glass;
    // One blur, the bar's: the plate's fill still marks the open item.
    m_blurPlate = {};
    m_window->setBackgroundBlur(rect, 0, glass);
}

void StatusBarWindow::updatePlateBlur()
{
    if (!m_window || !m_root || m_barBlurApplied)
        return;
    // A surface has one blur, and one plate shows at a time: opening a panel
    // or a menu closes the others.
    const BarItem *item = findPlate(activeRoot());
    ui::RectF plate = item ? item->plateRect() : ui::RectF();
    if (plate.width > 0 && plate.height > 0) {
        const ui::PointF origin = item->mapToWindow({plate.x, plate.y});
        plate = {origin.x, origin.y, plate.width, plate.height};
    } else {
        plate = {};
    }
    if (plate == m_blurPlate)
        return;
    m_blurPlate = plate;
    if (plate.width <= 0) {
        activeWindow()->setBackgroundBlur(base::Rect(), 0);
        return;
    }
    // The rectangle in whole logical pixels; the shape clips the blur to the
    // plate as drawn, which sits on fractional ones at most scales.
    const double radius = ui::Theme::current().smallRadius;
    const int left = int(std::floor(plate.x));
    const int top = int(std::floor(plate.y));
    const base::Rect rect(left, top, int(std::ceil(plate.x + plate.width)) - left,
                          int(std::ceil(plate.y + plate.height)) - top);
    ui::Path shape;
    shape.addRoundedRect(plate, radius, radius);
    activeWindow()->setBackgroundBlur(rect, int(std::lround(radius)), {}, shape);
}

void StatusBarWindow::updateBattery()
{
    const Battery &battery = m_statusBar->battery();
    m_battery->showBattery(battery, battery.showPercentage());
    updateShelfTray();
    layoutRow();
}

std::string StatusBarWindow::keyboardLayoutCode() const
{
    std::string name;
    if (const input::Seat *seat = m_shell ? m_shell->seat() : nullptr) {
        if (const input::XkbTracker *tracker = seat->xkbTracker())
            name = tracker->layoutName();
    }
    // The tracker compiles xkb's built-in default (us) when the settings say
    // nothing, and so does the shelf.
    if (name.empty())
        return "US";
    const size_t dash = name.find('-');
    if (dash != std::string::npos)
        name.resize(dash);
    for (char &c : name)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    if (name.size() > 3)
        name.resize(3);
    return name;
}

void StatusBarWindow::updateShelfTray()
{
    if (!m_shelfTray)
        return;
    const Battery &battery = m_statusBar->battery();
    // The bar's own artwork takes the variant that contrasts with its contents.
    const std::string variant = lightContents() ? "statusbar/dark/" : "statusbar/light/";
    m_shelfTray->setBattery(shellDataFile(variant + battery.iconSource()), battery.isAvailable());
    if (m_fcitx && m_fcitx->available()) {
        // The icon fcitx5's tray shows; the layout text stays as its fallback.
        m_shelfTray->setLayoutIcon(m_fcitx->iconName());
        m_shelfTray->setLayoutCode(m_fcitx->label().empty() ? keyboardLayoutCode() : m_fcitx->label());
    } else {
        m_shelfTray->setLayoutIcon(std::string());
        m_shelfTray->setLayoutCode(efficientMode() ? keyboardLayoutCode() : std::string());
    }
    m_shelfTray->updateLook();
}

void StatusBarWindow::updateNotificationCount()
{
    int count = 0;
    for (StatusBarPanels *panels : m_panels)
        count = std::max(count, panels->notificationCount());
    if (m_shelfTray)
        m_shelfTray->setNotificationCount(count);
}

void StatusBarWindow::setIndicators(StatusBarIndicators *indicators)
{
    m_indicatorsChanged.reset();
    m_indicators = indicators;
    if (m_indicators)
        m_indicatorsChanged = m_indicators->changed.connect([this] { updateIndicators(); });
    updateIndicators();
}

void StatusBarWindow::updateIndicators()
{
    const StatusBarIndicators::Audio audio = m_indicators ? m_indicators->audio() : StatusBarIndicators::Audio();
    // The efficient-mode shelf hides the volume icon (ChromeOS-style); the top
    // bar still shows it when audio is present.
    m_volume->setVisible(!m_efficientMode && audio.hasSink);
    const double level = audio.hasSink ? audio.volume * 100.0 : -1;
    const char *volumeIcon = level <= 0 ? "audio-volume-muted-symbolic"
            : level <= 25              ? "audio-volume-low-symbolic"
            : level <= 75              ? "audio-volume-medium-symbolic"
                                       : "audio-volume-high-symbolic";
    m_volume->setIconName(audio.hasSink && !audio.muted ? volumeIcon : "audio-volume-muted-symbolic");

    m_network->showNetwork(m_indicators ? m_indicators->network() : StatusBarIndicators::Network());

    layoutRow();
}

void StatusBarWindow::setDeviceUsage(std::unique_ptr<DeviceUsage> usage)
{
    m_deviceUsageChanged.reset();
    m_deviceUsage = std::move(usage);
    const auto update = [this] {
        // Camera before microphone before system audio.
        const DeviceUsage *usage = m_deviceUsage.get();
        m_control->setIndicatorColor(usage && usage->camera()            ? std::optional<ui::Color>(ui::accent::green)
                                     : usage && usage->microphone()    ? std::optional<ui::Color>(ui::accent::orange)
                                     : usage && usage->systemAudio()   ? std::optional<ui::Color>(ui::accent::purple)
                                                                       : std::nullopt);
        layoutRow();
    };
    if (m_deviceUsage)
        m_deviceUsageChanged = m_deviceUsage->usesChanged.connect(update);
    update();
}

void StatusBarWindow::setRecording(bool recording)
{
    m_recordingActive = recording;
    if (m_efficientMode) {
        // The taskbar shows a capsule beside the tray; the clock keeps its
        // colours.
        m_clock->setRecording(false);
        m_recordingSeconds = 0;
        m_recordingItem->setElapsed(0);
        m_recordingItem->setRecording(recording);
        if (recording)
            m_recordingTimer.start();
        else
            m_recordingTimer.stop();
    } else {
        m_recordingItem->setRecording(false);
        m_recordingTimer.stop();
        m_clock->setRecording(recording);
    }
    m_clock->setToolTip(recording && !m_efficientMode ? Lingmo::i18n::tr("Stop Screen Recording")
                                                     : std::string());
    layoutRow();
}

void StatusBarWindow::setAgentControl(bool active)
{
    m_agentControl->setVisible(active);
    layoutRow();
}

void StatusBarWindow::updateScale()
{
    // The taskbar's icons follow its height; the status area follows the same
    // ratio, so the tray never looks pinned to a bar that grew around it.
    const double scale = m_efficientMode && m_dockSettings
            ? std::clamp(double(m_dockSettings->iconSize()) / DockSettings::kTaskbarIconSize, 0.75, 1.75)
            : 1.0;
    if (std::abs(scale - this->scale()) < 1e-6)
        return;
    setScale(scale);
    const double icon = iconSize();
    if (m_battery)
        m_battery->setIconWidth(icon + 6);
    for (StatusIcon *item : {m_volume, m_network, m_control, m_notification, m_search}) {
        if (item)
            item->setIconWidth(icon);
    }
    if (m_tray) {
        m_tray->requestLayout();
        m_tray->requestPaint();
    }
    if (m_statusItems)
        m_statusItems->requestLayout();
    if (m_agentControl)
        m_agentControl->requestLayout();
    if (m_recordingItem)
        m_recordingItem->requestLayout();
    if (m_clock)
        m_clock->requestLayout();
    if (m_shelfTray) {
        updateShelfTray();
        m_shelfTray->requestLayout();
    }
    layoutRow();
    updateStatusItemLimits();
}

void StatusBarWindow::layoutRow()
{
    // Not before every item exists.
    if (!m_clock)
        return;
    const auto preferred = [](ui::View *view, double width) {
        ui::LayoutHints hints;
        hints.preferredWidth = width;
        hints.fillHeight = true;
        if (view->layoutHints().preferredWidth != width || !view->layoutHints().fillHeight)
            view->setLayoutHints(hints);
    };
    preferred(m_agentControl, m_agentControl->preferredWidth());
    m_statusItems->setVisible(!m_efficientMode && m_statusItems->count() > 0);
    preferred(m_statusItems, m_statusItems->preferredWidth());
    m_tray->setVisible(m_tray->preferredWidth() > 0);
    preferred(m_tray, m_tray->preferredWidth());
    for (StatusIcon *icon : {m_volume, m_network, m_battery, m_control, m_notification})
        preferred(icon, icon->preferredWidth());
    preferred(m_recordingItem, m_recordingItem->preferredWidth());
    preferred(m_clock, m_clock->preferredWidth());
    m_clock->setVisible(!m_efficientMode);
    if (m_shelfTray) {
        m_shelfTray->setVisible(m_efficientMode);
        preferred(m_shelfTray, m_shelfTray->preferredWidth());
    }
    if (m_efficientMode) {
        // ChromeOS's shelf keeps only its chips on the bar: the tray, the
        // Wi-Fi and the control icons live in the panels the chips open.
        for (StatusIcon *icon : {m_volume, m_network, m_battery, m_control, m_notification})
            icon->setVisible(false);
    } else {
        m_control->setVisible(true);
    }
    if (m_search) {
        m_search->setVisible(m_efficientMode && m_dockSettings
                             && m_dockSettings->taskbarSearch() == DockSettings::SearchShown);
        m_search->setChipBackground(m_efficientMode);
        preferred(m_search, m_search->preferredWidth());
    }
    activeRoot()->requestLayout();
    if (m_efficientMode) updateGeometry();
}

void StatusBarWindow::updateClock()
{
    const auto now = std::chrono::system_clock::now();
    const int64_t seconds = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    const base::Locale locale(m_statusBar->timeLocale());
    const base::DateTime dateTime = base::DateTime::fromSecondsSinceEpoch(seconds);
    const bool twentyFour = m_statusBar->twentyFourTime();
    m_clock->setText(locale.toString(dateTime, m_efficientMode ? (twentyFour ? "HH:mm" : "h:mm AP")
                                                              : m_statusBar->timeFormat()));
    if (m_shelfTray) {
        // The shelf separates the date from the time, as ChromeOS does. A month
        // name that ends in 月 is Chinese, whose date carries its 日.
        std::string date = locale.toString(dateTime, "MMM d");
        if (date.find("月") != std::string::npos) {
            date.erase(std::remove(date.begin(), date.end(), ' '), date.end());
            date += "日";
        }
        m_shelfTray->setTime(locale.toString(dateTime, twentyFour ? "HH:mm" : "h:mm AP"));
        m_shelfTray->setDate(std::move(date));
    }
    armClock();
}

void StatusBarWindow::armClock()
{
    if (m_clockFd < 0)
        return;
    timespec now {};
    clock_gettime(CLOCK_REALTIME, &now);
    const time_t period = ClockFormat::showsSeconds(m_statusBar->timeFormat()) ? 1 : 60;
    itimerspec spec {};
    spec.it_value.tv_sec = (now.tv_sec / period + 1) * period;
    timerfd_settime(m_clockFd, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &spec, nullptr);
}

void StatusBarWindow::addPanels(StatusBarPanels *panels)
{
    if (!panels || std::find(m_panels.begin(), m_panels.end(), panels) != m_panels.end())
        return;
    m_panels.push_back(panels);
    m_panelSubscriptions.push_back(panels->panelsChanged.connect([this] { updateChecked(); }));
    m_panelCountSubscriptions.push_back(
            panels->notificationCountChanged.connect([this] { updateNotificationCount(); }));
    updateChecked();
    updateNotificationCount();
}

void StatusBarWindow::removePanels(StatusBarPanels *panels)
{
    const auto it = std::find(m_panels.begin(), m_panels.end(), panels);
    if (it == m_panels.end())
        return;
    const size_t index = size_t(it - m_panels.begin());
    m_panelSubscriptions.erase(m_panelSubscriptions.begin() + index);
    m_panelCountSubscriptions.erase(m_panelCountSubscriptions.begin() + index);
    m_panels.erase(it);
    updateChecked();
    updateNotificationCount();
}

StatusBarPanels *StatusBarWindow::panelsFor(Panel panel) const
{
    for (StatusBarPanels *panels : m_panels) {
        if (panels->hasPanel(panel))
            return panels;
    }
    return nullptr;
}

BarItem *StatusBarWindow::itemFor(Panel panel) const
{
    // The shelf's chips stand in for every tray item in efficient mode.
    if (m_efficientMode && m_shelfTray)
        return m_shelfTray;
    switch (panel) {
    case Panel::ControlCenter:
        return m_control;
    case Panel::Network:
        return m_network;
    case Panel::Bluetooth:
        return m_control;
    case Panel::Volume:
        return m_volume;
    case Panel::Battery:
        return m_battery;
    case Panel::NotificationCenter:
        return m_clock;
    }
    return nullptr;
}

void StatusBarWindow::updateChecked()
{
    m_clock->setChecked(false);
    m_notification->setChecked(false);
    for (Panel panel : {Panel::ControlCenter, Panel::Network, Panel::Volume, Panel::Battery,
                        Panel::NotificationCenter}) {
        StatusBarPanels *panels = panelsFor(panel);
        if (BarItem *item = itemFor(panel))
            item->setChecked(panels && panels->isOpen(panel));
    }
}

void StatusBarWindow::togglePanel(Panel panel)
{
    StatusBarPanels *panels = panelsFor(panel);
    if (!panels)
        return;
    const bool wasOpen = panels->isOpen(panel);
    closePopups();
    if (wasOpen)
        return;
    BarItem *item = itemFor(panel);
    if (!item)
        return;
    ui::RectF shape;
    if (m_efficientMode && item == m_shelfTray) {
        // The panel hangs under the chip that opened it, not the whole row.
        shape = m_shelfTray->chipRect(panel == Panel::NotificationCenter ? ShelfTray::Chip::Date
                                                                        : ShelfTray::Chip::Time);
    } else {
        shape = {0, 0, item->geometry().width, item->geometry().height};
    }
    const ui::PointF origin = item->mapToWindow({shape.x, shape.y});
    const base::Rect anchor(int(std::lround(origin.x)), int(std::lround(origin.y)),
                            int(std::lround(shape.width)), int(std::lround(shape.height)));
    panels->openPanel(panel, activeWindow(), anchor);
}

void StatusBarWindow::closePanels()
{
    for (StatusBarPanels *panels : m_panels)
        panels->closePanels();
}

void StatusBarWindow::closePopups()
{
    closePanels();
    if (m_menuBar)
        m_menuBar->closeMenu();
    m_tray->closeMenu();
    m_tray->closeOverflow();
}

StatusBarMenuBarHost StatusBarWindow::menuBarHost()
{
    StatusBarMenuBarHost host;
    host.bar = this;
    host.statusBar = m_statusBar.get();
    host.closePanels = [this] { closePanels(); };
    host.closeTrayMenu = [this] { m_tray->closeMenu(); };
    host.availableGeometry = [this] { return availableGeometry(); };
    return host;
}

void StatusBarWindow::setMenuBar(std::unique_ptr<StatusBarMenuBar> menuBar)
{
    if (m_menuBar) {
        m_menuBar->closeMenu();
        m_menuBar->setVisible(false);
        std::shared_ptr<ui::View> retired(m_menuSlot->takeChild(m_menuBar));
        core::mainLoop()->post([retired] {});
        m_menuBar = nullptr;
    }
    if (!menuBar)
        return;
    m_menuBar = menuBar.get();
    m_menuSlot->addChild(std::move(menuBar));
    m_menuBar->barChanged();
    m_menuSlot->requestLayout();
}

ui::RectF StatusBarWindow::availableGeometry() const
{
    // The menus stay inside the work area the shell reserves.
    ShellWindow *host = activeWindow();
    const Shell::Output *output = m_shell->output(host->outputName());
    if (!output)
        return {};
    const base::Rect area = m_shell->workArea(*output);
    const base::Point origin = host->geometry().topLeft();
    return {double(area.x() - origin.x()), double(area.y() - origin.y()), double(area.width()),
            double(area.height())};
}

} // namespace Lingmo::Shell
