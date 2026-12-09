// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktop/widgets/batterywidget.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/locale.h"
#include "desktop/widgets/widgetstyle.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/theme.h"

static const char* tr(const char* text) { return Lingmo::i18n::dtr("lingmo-filemanager", text); }

namespace fm {

namespace {

constexpr const char* kPowerSupply = "/sys/class/power_supply";
// UPower's device kinds, see its upower.h.
constexpr int kDeviceLinePower = 1;
constexpr int kDeviceBattery = 2;
constexpr int kDeviceMouse = 5;
constexpr int kDeviceKeyboard = 6;
constexpr int kDevicePhone = 8;
constexpr int kDeviceMediaPlayer = 9;
constexpr int kDeviceTablet = 10;
constexpr int kDeviceGamingInput = 12;
constexpr int kDevicePen = 13;
constexpr int kDeviceTouchpad = 14;
constexpr int kDeviceHeadset = 17;
constexpr int kDeviceSpeakers = 18;
constexpr int kDeviceHeadphones = 19;
constexpr int kDeviceOtherAudio = 21;
constexpr int kDeviceWearable = 26;
constexpr int kDeviceBluetooth = 28;

struct BatteryState
{
    bool present = false;
    int capacity = -1;
    std::string status;
};

std::string readValue(const std::filesystem::path& path)
{
    std::ifstream file(path);
    std::string value;
    std::getline(file, value);
    while (!value.empty() && (value.back() == '\n' || value.back() == '\r' || value.back() == ' '))
        value.pop_back();
    return value;
}

BatteryState readBattery()
{
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(kPowerSupply, error)) {
        if (error || !entry.is_directory())
            continue;
        if (readValue(entry.path() / "type") != "Battery")
            continue;
        BatteryState state;
        state.present = true;
        try {
            state.capacity = std::clamp(std::stoi(readValue(entry.path() / "capacity")), 0, 100);
        } catch (...) {
            state.capacity = -1;
        }
        state.status = readValue(entry.path() / "status");
        return state;
    }
    return {};
}

std::string deviceTypeName(int type)
{
    switch (type) {
    case kDeviceMouse:
        return tr("Mouse");
    case kDeviceKeyboard:
    case kDeviceTouchpad:
        return tr("Keyboard");
    case kDevicePhone:
        return tr("Phone");
    case kDeviceMediaPlayer:
        return tr("Media player");
    case kDeviceTablet:
        return tr("Tablet");
    case kDeviceGamingInput:
        return tr("Game controller");
    case kDevicePen:
        return tr("Pencil");
    case kDeviceHeadset:
        return tr("Headset");
    case kDeviceSpeakers:
        return tr("Speaker");
    case kDeviceHeadphones:
    case kDeviceOtherAudio:
        return tr("Headphones");
    case kDeviceWearable:
        return tr("Watch");
    case kDeviceBluetooth:
        return tr("Bluetooth device");
    default:
        return tr("Battery");
    }
}

// The peripherals UPower knows about: the machine's own battery is read from
// sysfs, so only the other devices are listed here.
std::vector<BatteryDevice> readPeripherals()
{
    std::vector<BatteryDevice> devices;
    base::dbus::Connection* bus = base::dbus::Connection::system();
    if (!bus)
        return devices;

    base::dbus::Proxy upower(bus, "org.freedesktop.UPower", "/org/freedesktop/UPower",
                             "org.freedesktop.UPower");
    upower.setTimeout(std::chrono::milliseconds(900));
    const auto paths = upower.call("EnumerateDevices")
                               .value<std::vector<base::dbus::ObjectPath>>();
    if (!paths)
        return devices;

    for (const base::dbus::ObjectPath& path : *paths) {
        base::dbus::Proxy proxy(bus, "org.freedesktop.UPower", path.path,
                                "org.freedesktop.UPower.Device");
        proxy.setTimeout(std::chrono::milliseconds(900));
        const auto properties = proxy.getAll().value<base::dbus::VariantMap>();
        if (!properties)
            continue;
        const base::dbus::VariantMap& map = *properties;
        const auto find = [&map](const char* key) -> const base::dbus::Variant* {
            const auto it = map.find(key);
            return it == map.end() ? nullptr : &it->second;
        };
        const base::dbus::Variant* type = find("Type");
        if (!type)
            continue;
        const auto kind = type->get<uint32_t>();
        if (!kind || int(*kind) == kDeviceLinePower || int(*kind) == kDeviceBattery)
            continue;
        if (const base::dbus::Variant* present = find("IsPresent")) {
            const auto value = present->get<bool>();
            if (value && !*value)
                continue;
        }
        const base::dbus::Variant* percentage = find("Percentage");
        if (!percentage)
            continue;
        const auto charge = percentage->get<double>();
        if (!charge || *charge < 0)
            continue;

        BatteryDevice device;
        device.type = int(*kind);
        device.capacity = std::clamp(int(std::lround(*charge)), 0, 100);
        if (const base::dbus::Variant* state = find("State")) {
            const auto value = state->get<uint32_t>();
            device.charging = value && *value == 2;
        }
        if (const base::dbus::Variant* model = find("Model"))
            device.name = model->value<std::string>();
        if (device.name.empty())
            device.name = deviceTypeName(device.type);
        devices.push_back(std::move(device));
        if (devices.size() == 4)
            break;
    }
    return devices;
}

std::string statusText(const std::string& status)
{
    if (status == "Charging")
        return tr("Charging");
    if (status == "Discharging")
        return tr("On battery");
    if (status == "Full")
        return tr("Full");
    if (status == "Not charging")
        return tr("Not charging");
    return tr("Unknown");
}

void drawDeviceGlyph(ui::Painter& painter, const ui::RectF& rect, int type, ui::Color color)
{
    const double cx = rect.x + rect.width / 2;
    const double cy = rect.y + rect.height / 2;
    const double size = std::min(rect.width, rect.height);
    const double line = std::max(1.2, size * 0.08);

    if (type == kDeviceMouse) {
        painter.drawRoundedRect({cx - size * 0.20, cy - size * 0.34, size * 0.40, size * 0.68},
                                {size * 0.20, 0, ui::Corners::Circular}, ui::Color {0, 0, 0, 0}, line,
                                color);
        painter.drawLine({cx, cy - size * 0.34}, {cx, cy - size * 0.10}, color, line);
        return;
    }
    if (type == kDeviceKeyboard || type == kDeviceTouchpad) {
        painter.drawRoundedRect({cx - size * 0.38, cy - size * 0.20, size * 0.76, size * 0.40},
                                {size * 0.08, 0, ui::Corners::Continuous},
                                ui::Color {0, 0, 0, 0}, line, color);
        for (int i = -1; i <= 1; ++i)
            painter.fillEllipse({cx + i * size * 0.18 - size * 0.04, cy - size * 0.03,
                                 size * 0.08, size * 0.08}, color);
        return;
    }
    if (type == kDevicePhone || type == kDeviceTablet || type == kDeviceMediaPlayer) {
        const double w = type == kDevicePhone ? size * 0.36 : size * 0.50;
        const double h = size * 0.68;
        painter.drawRoundedRect({cx - w / 2, cy - h / 2, w, h},
                                {size * 0.10, 0, ui::Corners::Continuous}, ui::Color {0, 0, 0, 0},
                                line, color);
        painter.drawHorizontalLine(cx - w * 0.18, cy + h * 0.34, w * 0.36, color, line);
        return;
    }
    if (type == kDeviceWearable) {
        painter.drawRoundedRect({cx - size * 0.22, cy - size * 0.22, size * 0.44, size * 0.44},
                                {size * 0.12, 0, ui::Corners::Continuous},
                                ui::Color {0, 0, 0, 0}, line, color);
        painter.drawLine({cx - size * 0.12, cy - size * 0.22}, {cx - size * 0.12, cy - size * 0.36},
                         color, line);
        painter.drawLine({cx + size * 0.12, cy + size * 0.22}, {cx + size * 0.12, cy + size * 0.36},
                         color, line);
        return;
    }
    if (type == kDeviceGamingInput) {
        painter.drawRoundedRect({cx - size * 0.40, cy - size * 0.24, size * 0.80, size * 0.48},
                                {size * 0.22, 0, ui::Corners::Continuous},
                                ui::Color {0, 0, 0, 0}, line, color);
        painter.drawLine({cx - size * 0.24, cy - size * 0.06}, {cx - size * 0.10, cy - size * 0.06},
                         color, line);
        painter.drawLine({cx - size * 0.17, cy - size * 0.13}, {cx - size * 0.17, cy + size * 0.01},
                         color, line);
        painter.fillEllipse({cx + size * 0.16, cy - size * 0.10, size * 0.09, size * 0.09}, color);
        painter.fillEllipse({cx + size * 0.27, cy + size * 0.02, size * 0.09, size * 0.09}, color);
        return;
    }
    if (type == kDeviceHeadphones || type == kDeviceHeadset || type == kDeviceOtherAudio) {
        ui::Path arc;
        arc.arcTo({cx - size * 0.32, cy - size * 0.36, size * 0.64, size * 0.64}, 0, 180);
        painter.strokePath(arc, color, line);
        painter.fillRoundedRect({cx - size * 0.36, cy - size * 0.04, size * 0.14, size * 0.30},
                                size * 0.06, color);
        painter.fillRoundedRect({cx + size * 0.22, cy - size * 0.04, size * 0.14, size * 0.30},
                                size * 0.06, color);
        return;
    }
    if (type == kDeviceSpeakers) {
        painter.drawRoundedRect({cx - size * 0.24, cy - size * 0.40, size * 0.48, size * 0.80},
                                {size * 0.10, 0, ui::Corners::Continuous},
                                ui::Color {0, 0, 0, 0}, line, color);
        ui::Path tweeter;
        tweeter.addEllipse({cx - size * 0.10, cy - size * 0.24, size * 0.20, size * 0.20});
        painter.strokePath(tweeter, color, line);
        ui::Path woofer;
        woofer.addEllipse({cx - size * 0.13, cy + size * 0.08, size * 0.26, size * 0.26});
        painter.strokePath(woofer, color, line);
        return;
    }
    // A generic battery: a rounded cell with a cap.
    painter.drawRoundedRect({cx - size * 0.34, cy - size * 0.20, size * 0.62, size * 0.40},
                            {size * 0.06, 0, ui::Corners::Continuous},
                            ui::Color {0, 0, 0, 0}, line, color);
    painter.fillRoundedRect({cx + size * 0.30, cy - size * 0.08, size * 0.05, size * 0.16},
                            size * 0.02, color);
}

} // namespace

BatteryWidget::BatteryWidget(WidgetLayer& layer, WidgetSize size)
    : DesktopWidget(layer, WidgetKind::Battery, size)
{
    setName("battery-widget");
    m_title = addChild<ui::Label>();
    m_title->setFontSize(widgetstyle::kCaption);
    m_title->setWeight(500);
    m_title->setColor(ui::ColorRecipe(widgetstyle::secondary(widgetTheme(this))));
    m_percent = addChild<ui::Label>();
    m_percent->setWeight(300);
    m_percent->setElide(ui::Label::Elide::Right);
    m_percent->setVerticallyCentered(true);
    m_status = addChild<ui::Label>();
    m_status->setFontSize(widgetstyle::kCaption);
    m_status->setWeight(500);
    m_status->setColor(ui::ColorRecipe(widgetstyle::secondary(widgetTheme(this))));
    for (size_t i = 0; i < m_deviceNames.size(); ++i) {
        m_deviceNames[i] = addChild<ui::Label>();
        m_deviceNames[i]->setElide(ui::Label::Elide::Right);
        m_deviceNames[i]->setVerticallyCentered(true);
        m_devicePercents[i] = addChild<ui::Label>();
        m_devicePercents[i]->setTextAlignment(ui::Label::TextAlignment::Right);
        m_devicePercents[i]->setVerticallyCentered(true);
    }

    m_timer.setInterval(std::chrono::seconds(30));
    m_timer.setSingleShot(false);
    m_timer.onTimeout = [this] { refresh(); };
    m_timer.start();
    refresh();
}

BatteryWidget::~BatteryWidget() = default;

void BatteryWidget::refresh()
{
    const BatteryState state = readBattery();
    m_present = state.present;
    m_capacity = state.capacity;
    m_state = state.status;
    m_devices = readPeripherals();

    const base::Locale& locale = base::Locale::system();
    m_title->setText(tr("Battery"));
    if (!m_present || m_capacity < 0) {
        m_percent->setText(tr("No battery"));
        m_status->setText(std::string());
    } else {
        m_percent->setText(locale.toString(m_capacity, 0) + "%");
        m_status->setText(statusText(m_state));
    }
    for (size_t i = 0; i < m_devices.size() && i < m_deviceNames.size(); ++i) {
        const BatteryDevice& device = m_devices[i];
        m_deviceNames[i]->setText(device.name);
        m_devicePercents[i]->setText(locale.toString(device.capacity, 0) + "%");
    }
    requestLayout();
    requestPaint();
}

void BatteryWidget::layoutContent()
{
    const ui::RectF content = contentRect();
    if (content.width <= 0 || content.height <= 0)
        return;
    const bool small = size() == WidgetSize::Small;
    const bool large = size() == WidgetSize::Large;
    const ui::Theme& theme = widgetTheme(this);

    // Apple's battery widget shows the device in a coloured ring, then the
    // percentage; there is no separate title.
    m_title->setVisible(false);
    const bool list = !small && !m_devices.empty();
    const double gauge = small ? 52.0 : large ? 60.0 : 56.0;
    const double statusHeight = std::max(16.0, m_status->sizeHint().height);

    // A large card with no accessories is a hero reading: ring, percentage
    // and state centred in the card instead of hugging the top-left corner.
    const bool hero = large && !list;
    const double gaugeY = hero
            ? content.y + std::max(0.0, (content.height - gauge - 8 - 80 - 4 - statusHeight) / 2)
            : content.y;
    m_gauge = {hero ? content.x + (content.width - gauge) / 2 : content.x, gaugeY, gauge, gauge};

    const double percentTop = gaugeY + gauge + (hero ? 8 : 6);
    m_percent->setFontSize(m_present ? (small ? 42.0 : list ? (large ? 34.0 : 28.0) : hero ? 64.0 : 52.0)
                                    : 18.0);
    m_percent->setWeight(400);
    m_percent->setVerticallyCentered(true);
    m_percent->setColor(ui::ColorRecipe(theme.text));
    m_percent->setTextAlignment(hero ? ui::Label::TextAlignment::Center
                                     : ui::Label::TextAlignment::Left);
    // The reading needs room for "100%" even beside the list, so the left
    // column is wider than the ring.
    const double percentWidth = list ? (large ? 108.0 : 100.0) : content.width;
    m_percent->setGeometry({content.x, percentTop, percentWidth,
                            list ? 42.0
                                 : hero ? 80.0
                                        : std::max(0.0, content.bottom() - statusHeight - 6 -
                                                             percentTop)});

    m_status->setFontSize(widgetstyle::kCaption);
    m_status->setWeight(500);
    m_status->setColor(ui::ColorRecipe(widgetstyle::secondary(theme)));
    m_status->setTextAlignment(hero ? ui::Label::TextAlignment::Center
                                    : ui::Label::TextAlignment::Left);
    m_status->setGeometry({content.x, hero ? percentTop + 84 : content.bottom() - statusHeight,
                           percentWidth, statusHeight});

    const int rows = list ? int(std::min<size_t>(m_devices.size(), m_deviceNames.size())) : 0;
    const double listX = content.x + (list ? percentWidth : gauge) + 16;
    const double listWidth = std::max(0.0, content.right() - listX);
    const double rowHeight = rows > 0 ? std::min(44.0, content.height / double(rows)) : 0;
    const double listTop = content.y + std::max(0.0, (content.height - rowHeight * rows) / 2);
    for (size_t i = 0; i < m_deviceNames.size(); ++i) {
        const bool show = int(i) < rows;
        m_deviceNames[i]->setVisible(show);
        m_devicePercents[i]->setVisible(show);
        if (!show) {
            m_deviceIcons[i] = {};
            continue;
        }
        const double y = listTop + rowHeight * double(i);
        const double icon = 24;
        m_deviceIcons[i] = {listX, y + (rowHeight - icon) / 2, icon, icon};
        m_deviceNames[i]->setFontSize(large ? 14 : 13);
        m_deviceNames[i]->setWeight(500);
        m_deviceNames[i]->setColor(ui::ColorRecipe(theme.text));
        m_deviceNames[i]->setGeometry({listX + icon + 10, y,
                                       std::max(0.0, listWidth - icon - 10 - 48), rowHeight});
        m_devicePercents[i]->setFontSize(large ? 14 : 13);
        m_devicePercents[i]->setWeight(500);
        m_devicePercents[i]->setColor(ui::ColorRecipe(widgetstyle::secondary(theme)));
        m_devicePercents[i]->setGeometry({content.right() - 46, y, 46, rowHeight});
    }
}

void BatteryWidget::paintContent(ui::Painter& painter)
{
    if (m_gauge.width <= 0)
        return;
    const ui::Theme& theme = widgetTheme(this);

    ui::Color ringColor;
    if (!m_present)
        ringColor = theme.text.withAlpha(0.22);
    else if (widgetMonochrome(this))
        ringColor = theme.text;
    else if (m_capacity >= 0 && m_capacity <= 20 && m_state != "Charging")
        ringColor = widgetstyle::systemOrange();
    else
        ringColor = widgetstyle::systemGreen();

    // A quiet track for the whole ring, then the charge as an arc from twelve
    // o'clock, the way the system gauge reads.
    ui::Path track;
    track.addEllipse(m_gauge);
    painter.strokePath(track, theme.text.withAlpha(theme.darkMode ? 0.18 : 0.10), 4.0);
    if (m_present && m_capacity > 0) {
        ui::Path arc;
        arc.arcTo(m_gauge, 90, -3.6 * double(m_capacity));
        painter.strokePath(arc, ringColor, 4.0);
    }

    // The device inside the ring, a laptop outline as the system uses.
    const double cx = m_gauge.x + m_gauge.width / 2;
    const double cy = m_gauge.y + m_gauge.height / 2;
    const double w = m_gauge.width;
    const ui::Color ink = theme.text.withAlpha(0.88);
    const ui::RectF screen {cx - w * 0.19, cy - w * 0.17, w * 0.38, w * 0.28};
    painter.drawRoundedRect(screen, {2.5, 0, ui::Corners::Circular}, ui::Color {0, 0, 0, 0}, 2.0, ink);
    painter.drawHorizontalLine(cx - w * 0.26, cy + w * 0.16, w * 0.52, ink, 2.0);

    if (size() == WidgetSize::Small)
        return;
    for (size_t i = 0; i < m_devices.size() && i < m_deviceNames.size(); ++i) {
        if (!m_deviceNames[i]->isVisible())
            continue;
        drawDeviceGlyph(painter, m_deviceIcons[i], m_devices[i].type,
                        widgetMonochrome(this) ? theme.text
                                               : theme.text.withAlpha(theme.darkMode ? 0.88 : 0.76));
    }
}

void BatteryWidget::retranslateContent()
{
    refresh();
}

} // namespace fm
