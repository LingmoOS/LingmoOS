// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include "clockwindow.h"
#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/paths.h"
#include "base/settings.h"
#include "clockcore.h"
#include "globalmenu.h"
#include "ui/application.h"
#include "ui/about_dialog.h"
#include "ui/animation.h"
#include "ui/check_box.h"
#include "ui/combo_box.h"
#include "ui/dialog_window.h"
#include "ui/event.h"
#include "ui/image_view.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/menu.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/popup_glass.h"
#include "ui/scroll_view.h"
#include "ui/segmented_control.h"
#include "ui/switch.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/view.h"
#include "ui/window_header.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <spawn.h>
#include <sstream>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

#ifndef CLOCK_DATA_DIR
#define CLOCK_DATA_DIR ""
#endif

extern char** environ;

using namespace Lingmo::ui;
using Lingmo::I18n::tr;
using Lingmo::I18n::format;
using Lingmo::base::EventLoop;

namespace Clock {
namespace {

constexpr double kHeaderHeight = 56;
constexpr double kCardGap = 18;
constexpr double kPi = std::numbers::pi;

bool animationsEnabled() {
    return Application::instance()->platform() != Application::Platform::Headless;
}

std::string assetPath(const std::string& name) {
    const std::string local = std::string(CLOCK_DATA_DIR) + "/" + name;
    if (std::filesystem::exists(local))
        return local;
    return "/usr/share/lingmo-clock/" + name;
}

std::string worldAsset(bool dark) {
    return assetPath(dark ? "world-dark.svg" : "world-light.svg");
}

std::string localZone() {
    if (const char* tz = std::getenv("TZ"); tz && *tz)
        return tz;
    std::error_code error;
    const auto target = std::filesystem::read_symlink("/etc/localtime", error);
    if (!error) {
        const std::string path = target.string();
        const std::string marker = "zoneinfo/";
        const auto at = path.find(marker);
        if (at != std::string::npos)
            return path.substr(at + marker.size());
    }
    return "UTC";
}

std::string clock12(int hour, int minute) {
    int shown = hour % 12;
    if (shown == 0)
        shown = 12;
    std::ostringstream out;
    out << shown << ':' << std::setfill('0') << std::setw(2) << minute << (hour < 12 ? " AM" : " PM");
    return out.str();
}

// The status bar owns the session's clock format; its settings file is the
// same source the shell reads.
bool systemUses24HourClock() {
    Lingmo::base::Settings settings(Lingmo::base::paths::configHome() + "/lingmo/shell.conf");
    return settings.boolValue("Statusbar/TwentyFourTime", false);
}

std::string wallTime(int hour, int minute, bool twentyFour) {
    if (!twentyFour)
        return clock12(hour, minute);
    std::ostringstream out;
    out << std::setfill('0') << std::setw(2) << hour << ':' << std::setw(2) << minute;
    return out.str();
}

std::string stopwatchTime(std::chrono::nanoseconds value) {
    const auto hundredths = std::max<int64_t>(0, value.count()) / 10'000'000;
    const auto hours = hundredths / 360000;
    const auto minutes = (hundredths / 6000) % 60;
    const auto seconds = (hundredths / 100) % 60;
    const auto centis = hundredths % 100;
    std::ostringstream out;
    if (hours)
        out << hours << ':';
    out << std::setfill('0') << std::setw(2) << minutes << ':' << std::setw(2) << seconds << '.' << std::setw(2)
        << centis;
    return out.str();
}

std::string countdownTime(std::chrono::nanoseconds value) {
    const auto total = std::max<int64_t>(0, value.count()) / 1'000'000'000;
    const auto hours = total / 3600;
    const auto minutes = (total / 60) % 60;
    const auto seconds = total % 60;
    std::ostringstream out;
    if (hours)
        out << hours << ':' << std::setfill('0') << std::setw(2) << minutes << ':' << std::setw(2) << seconds;
    else
        out << minutes << ':' << std::setfill('0') << std::setw(2) << seconds;
    return out.str();
}

const char* dayName(int index) {
    switch (index) {
    case 0:
        return tr("Mon");
    case 1:
        return tr("Tue");
    case 2:
        return tr("Wed");
    case 3:
        return tr("Thu");
    case 4:
        return tr("Fri");
    case 5:
        return tr("Sat");
    default:
        return tr("Sun");
    }
}

std::string repeatSummary(const Alarm& alarm) {
    if (!alarm.recurring || alarm.weekdays == 0)
        return tr("Never");
    if (alarm.weekdays == 0x7f)
        return tr("Every Day");
    if (alarm.weekdays == 0x1f)
        return tr("Weekdays");
    if (alarm.weekdays == 0x60)
        return tr("Weekends");
    std::string text;
    for (int day = 0; day < 7; ++day) {
        if (!(alarm.weekdays & (1u << day)))
            continue;
        if (!text.empty())
            text += ", ";
        text += dayName(day);
    }
    return text;
}

struct SoundPreset {
    const char* label;
    const char* path;
};

const SoundPreset kSounds[] = {
    {tr("Default"), ""},
    {tr("Alarm Clock"), "/usr/share/sounds/freedesktop/stereo/alarm-clock-elapsed.oga"},
    {tr("Bell"), "/usr/share/sounds/freedesktop/stereo/bell.oga"},
    {tr("Complete"), "/usr/share/sounds/freedesktop/stereo/complete.oga"},
    {tr("Message"), "/usr/share/sounds/freedesktop/stereo/message.oga"},
};

std::vector<std::string> soundNames() {
    std::vector<std::string> names;
    for (const auto& sound : kSounds)
        names.push_back(sound.label);
    return names;
}

int soundIndex(const std::string& path) {
    for (size_t i = 0; i < std::size(kSounds); ++i) {
        if (path == kSounds[i].path)
            return int(i);
    }
    return 0;
}

std::string soundPath(int index) {
    if (index < 0 || index >= int(std::size(kSounds)))
        return {};
    return kSounds[index].path;
}

std::string soundName(const std::string& path) {
    return kSounds[soundIndex(path)].label;
}

void notify(const std::string& title, const std::string& body, const std::string& sound) {
    auto* bus = Application::instance()->sessionBus();
    if (bus) {
        auto call = bus->newMethodCall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                       "org.freedesktop.Notifications", "Notify");
        call.append(std::string("Lingmo Clock"), uint32_t(0), std::string("alarm-clock"), title, body,
                    std::vector<std::string>{std::string("dismiss"), std::string(tr("Dismiss"))},
                    Lingmo::base::dbus::VariantMap{}, int32_t(0));
        bus->send(call);
    }
    const std::string file = sound.empty() ? "/usr/share/sounds/freedesktop/stereo/complete.oga" : sound;
    pid_t pid = 0;
    char* argv[] = {const_cast<char*>("paplay"), const_cast<char*>(file.c_str()), nullptr};
    if (posix_spawnp(&pid, "paplay", nullptr, nullptr, argv, environ) == 0) {
        std::thread([pid] {
            int status = 0;
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
            }
        }).detach();
    }
}

void rescheduleAlarms() {
    auto* bus = Application::instance()->sessionBus();
    if (!bus)
        return;
    bus->send(bus->newMethodCall("org.lingmo.Clock", "/org/lingmo/Clock", "org.lingmo.Clock", "Reschedule"));
}

template<typename T>
void clearChildren(T* view) {
    while (!view->children().empty())
        view->takeChild(view->children().back().get());
}

std::vector<ZoneMatch> popularCities() {
    struct Entry {
        const char* city;
        const char* zone;
    };
    static const Entry entries[] = {
        {"Anchorage", "America/Anchorage"},     {"Cupertino", "America/Los_Angeles"},
        {"New York", "America/New_York"},       {"São Paulo", "America/Sao_Paulo"},
        {"London", "Europe/London"},            {"Paris", "Europe/Paris"},
        {"Cape Town", "Africa/Johannesburg"},   {"Mumbai", "Asia/Kolkata"},
        {"Shenzhen", "Asia/Shanghai"},          {"Tokyo", "Asia/Tokyo"},
        {"Sydney", "Australia/Sydney"},         {"Auckland", "Pacific/Auckland"},
    };
    std::vector<ZoneMatch> matches;
    const std::string local = localZone();
    double latitude = 0, longitude = 0;
    zoneCoordinates(local, latitude, longitude);
    matches.push_back({tr("Local time"), local, latitude, longitude});
    for (const auto& entry : entries) {
        latitude = 0;
        longitude = 0;
        zoneCoordinates(entry.zone, latitude, longitude);
        matches.push_back({entry.city, entry.zone, latitude, longitude});
    }
    return matches;
}

int numberFrom(const TextField* field, int fallback) {
    try {
        if (field->text().empty())
            return fallback;
        return std::stoi(field->text());
    } catch (...) {
        return fallback;
    }
}

// ---- small controls -------------------------------------------------------

class GlyphButton : public View
{
  public:
    GlyphButton(std::string glyph, double size = 30) : m_size(size) {
        m_label = addChild<Label>(std::move(glyph));
        m_label->setTextAlignment(Label::TextAlignment::Center);
        m_label->setVerticallyCentered(true);
        m_label->setFontSize(size >= 28 ? 15 : 13);
        m_label->setWeight(600);
        setTracksHover(true);
    }

    void setGlyph(std::string glyph) { m_label->setText(std::move(glyph)); }
    std::function<void()> onClicked;

    SizeF sizeHint() const override { return {m_size, m_size}; }
    bool acceptsPointer() const override { return true; }
    CursorShape cursorShape() const override { return CursorShape::Pointer; }

  protected:
    void layout() override { m_label->setGeometry(localRect()); }
    void hoverChanged() override { requestPaint(); }
    void paint(Painter& painter) override {
        if (!isHovered())
            return;
        painter.fillEllipse(localRect(), Theme::current().text.withAlpha(0.08));
    }
    void pointerPress(const PointerEvent&) override {
        m_pressed = true;
        requestPaint();
    }
    void pointerRelease(const PointerEvent& event) override {
        m_pressed = false;
        requestPaint();
        if (isEnabled() && localRect().contains(event.position) && onClicked)
            onClicked();
    }

  private:
    Label* m_label;
    double m_size;
    bool m_pressed = false;
};

class PillButton : public View
{
  public:
    PillButton(std::string text, Color background, Color foreground)
        : m_background(background), m_foreground(foreground) {
        m_label = addChild<Label>(std::move(text));
        m_label->setTextAlignment(Label::TextAlignment::Center);
        m_label->setVerticallyCentered(true);
        m_label->setFontSize(14);
        m_label->setWeight(600);
        m_label->setColor(m_foreground);
        setTracksHover(true);
    }

    void setText(std::string text) { m_label->setText(std::move(text)); }
    void setBackground(Color color) {
        m_background = color;
        requestPaint();
    }
    std::function<void()> onClicked;

    SizeF sizeHint() const override { return {116, 40}; }
    bool acceptsPointer() const override { return isEnabled(); }
    CursorShape cursorShape() const override { return CursorShape::Pointer; }

  protected:
    void layout() override { m_label->setGeometry(localRect()); }
    void hoverChanged() override { requestPaint(); }
    void enabledChanged() override { requestPaint(); }
    void paint(Painter& painter) override {
        const double radius = geometry().height / 2;
        Color color = m_background;
        if (isHovered() && m_pressed)
            color = color.darker(0.9);
        else if (isHovered())
            color = color.lighter(1.08);
        if (!isEnabled())
            color = color.withAlpha(0.35);
        painter.fillRoundedRect(localRect(), radius, color);
    }
    void pointerPress(const PointerEvent&) override {
        m_pressed = true;
        requestPaint();
    }
    void pointerRelease(const PointerEvent& event) override {
        m_pressed = false;
        requestPaint();
        if (localRect().contains(event.position) && onClicked)
            onClicked();
    }

  private:
    Label* m_label;
    Color m_background;
    Color m_foreground;
    bool m_pressed = false;
};

class CityRow : public View
{
  public:
    CityRow(std::string city, std::string zone) {
        m_city = addChild<Label>(std::move(city));
        m_city->setFontSize(14);
        m_city->setWeight(500);
        m_city->setVerticallyCentered(true);
        m_zone = addChild<Label>(std::move(zone));
        m_zone->setFontSize(12);
        m_zone->setColor(ColorRecipe{Theme::current().text.withAlpha(0.45)});
        m_zone->setElide(Label::Elide::Middle);
        m_zone->setVerticallyCentered(true);
        setTracksHover(true);
    }

    std::function<void()> onClicked;
    SizeF sizeHint() const override { return {360, 38}; }
    bool acceptsPointer() const override { return true; }
    CursorShape cursorShape() const override { return CursorShape::Pointer; }

  protected:
    void layout() override {
        m_city->setGeometry({10, 0, geometry().width * 0.45, geometry().height});
        m_zone->setGeometry({10 + geometry().width * 0.45, 0, geometry().width * 0.55 - 20, geometry().height});
    }
    void hoverChanged() override { requestPaint(); }
    void paint(Painter& painter) override {
        if (isHovered())
            painter.fillRoundedRect(localRect(), 8, Theme::current().text.withAlpha(0.06));
    }
    void pointerRelease(const PointerEvent& event) override {
        if (localRect().contains(event.position) && onClicked)
            onClicked();
    }

  private:
    Label* m_city = nullptr;
    Label* m_zone = nullptr;
};

class DayCircle : public View
{
  public:
    explicit DayCircle(std::string text) {
        m_label = addChild<Label>(std::move(text));
        m_label->setTextAlignment(Label::TextAlignment::Center);
        m_label->setVerticallyCentered(true);
        m_label->setFontSize(11);
        m_label->setWeight(600);
        setTracksHover(true);
    }

    bool isChecked() const { return m_checked; }
    void setChecked(bool checked) {
        m_checked = checked;
        applyColor();
        requestPaint();
    }
    std::function<void(bool)> onToggled;

    SizeF sizeHint() const override { return {34, 34}; }
    bool acceptsPointer() const override { return true; }
    CursorShape cursorShape() const override { return CursorShape::Pointer; }

  protected:
    void layout() override { m_label->setGeometry(localRect()); }
    void hoverChanged() override { requestPaint(); }
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        const Color accent = Color::rgb(0x0A84FF);
        Color fill = m_checked ? accent : theme.text.withAlpha(isHovered() ? 0.14 : 0.08);
        painter.fillEllipse(localRect(), fill);
    }
    void pointerRelease(const PointerEvent& event) override {
        if (!localRect().contains(event.position))
            return;
        m_checked = !m_checked;
        applyColor();
        requestPaint();
        if (onToggled)
            onToggled(m_checked);
    }

  private:
    void applyColor() {
        m_label->setColor(ColorRecipe{m_checked ? Color::rgb(0xFFFFFF) : Theme::current().text.withAlpha(0.8)});
    }

    Label* m_label = nullptr;
    bool m_checked = false;
};

class AnalogFace : public View
{
  public:
    AnalogFace() {
        for (int hour = 1; hour <= 12; ++hour) {
            auto* numeral = addChild<Label>(std::to_string(hour));
            numeral->setFontSize(10);
            numeral->setWeight(500);
            numeral->setTextAlignment(Label::TextAlignment::Center);
            numeral->setVerticallyCentered(true);
            m_numerals.push_back(numeral);
        }
        applyInk();
    }

    void setTime(int hour, int minute, int second) {
        m_hour = hour;
        m_minute = minute;
        m_second = second;
        requestPaint();
    }
    void setNight(bool night) {
        if (night == m_night)
            return;
        m_night = night;
        applyInk();
        requestPaint();
    }
    bool night() const { return m_night; }
    bool acceptsPointer() const override { return false; }

  protected:
    void layout() override {
        const double cx = geometry().width / 2;
        const double cy = geometry().height / 2;
        const double radius = std::min(geometry().width, geometry().height) / 2;
        const double numeralRadius = radius * 0.70;
        for (int hour = 1; hour <= 12; ++hour) {
            const double angle = hour * 30.0 * kPi / 180.0;
            m_numerals[size_t(hour - 1)]->setGeometry(
                {cx + std::sin(angle) * numeralRadius - 10, cy - std::cos(angle) * numeralRadius - 8, 20, 16});
        }
    }
    void paint(Painter& painter) override {
        const double radius = std::min(geometry().width, geometry().height) / 2;
        const PointF center{geometry().width / 2, geometry().height / 2};
        const RectF face{center.x - radius, center.y - radius, radius * 2, radius * 2};
        const Color ink = m_night ? Color::rgb(0xFFFFFF) : Color::rgb(0x2B2B2E);
        painter.fillEllipse(face, m_night ? Color::rgb(0x0A0A0C) : Color::rgb(0xFFFFFF));
        painter.strokeRoundedRect(face, radius, ink.withAlpha(0.12), 1, Corners::Circular);
        for (int tick = 0; tick < 60; ++tick) {
            const double angle = tick * 6.0 * kPi / 180.0;
            const bool major = tick % 5 == 0;
            const double inner = radius - (major ? 8 : 4);
            painter.drawLine({center.x + std::sin(angle) * inner, center.y - std::cos(angle) * inner},
                             {center.x + std::sin(angle) * (radius - 2), center.y - std::cos(angle) * (radius - 2)},
                             ink.withAlpha(major ? 0.75 : 0.30), major ? 1.4 : 0.9);
        }
        const double hourAngle = ((m_hour % 12) + m_minute / 60.0) * 30.0 * kPi / 180.0;
        const double minuteAngle = (m_minute + m_second / 60.0) * 6.0 * kPi / 180.0;
        const double secondAngle = m_second * 6.0 * kPi / 180.0;
        painter.drawLine(center, {center.x + std::sin(hourAngle) * radius * 0.44,
                                  center.y - std::cos(hourAngle) * radius * 0.44},
                         ink, 2.4);
        painter.drawLine(center, {center.x + std::sin(minuteAngle) * radius * 0.68,
                                  center.y - std::cos(minuteAngle) * radius * 0.68},
                         ink, 1.6);
        painter.drawLine(center, {center.x + std::sin(secondAngle) * radius * 0.74,
                                  center.y - std::cos(secondAngle) * radius * 0.74},
                         Color::rgb(0xFF9F0A), 1.2);
        painter.fillEllipse({center.x - 2.5, center.y - 2.5, 5, 5}, Color::rgb(0xFF9F0A));
    }

  private:
    void applyInk() {
        const Color ink = m_night ? Color::rgb(0xFFFFFF) : Color::rgb(0x2B2B2E);
        for (auto* numeral : m_numerals)
            numeral->setColor(ColorRecipe{ink});
    }

    std::vector<Label*> m_numerals;
    int m_hour = 0;
    int m_minute = 0;
    int m_second = 0;
    bool m_night = false;
};

class StopwatchFace : public View
{
  public:
    void setSeconds(double seconds) {
        m_seconds = seconds;
        requestPaint();
    }
    bool acceptsPointer() const override { return false; }

  protected:
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        const double radius = std::min(geometry().width, geometry().height) / 2 - 4;
        const PointF center{geometry().width / 2, geometry().height / 2};
        painter.fillEllipse({center.x - radius, center.y - radius, radius * 2, radius * 2},
                            theme.darkMode ? Color::rgb(0x141416) : Color::rgb(0xFFFFFF));
        painter.strokeRoundedRect({center.x - radius, center.y - radius, radius * 2, radius * 2}, radius,
                                  theme.text.withAlpha(0.08), 1);
        for (int tick = 0; tick < 60; ++tick) {
            const double angle = tick * 6.0 * kPi / 180.0;
            const bool major = tick % 5 == 0;
            const double inner = radius - (major ? 12 : 6);
            painter.drawLine({center.x + std::sin(angle) * inner, center.y - std::cos(angle) * inner},
                             {center.x + std::sin(angle) * (radius - 3), center.y - std::cos(angle) * (radius - 3)},
                             theme.text.withAlpha(major ? 0.55 : 0.22), major ? 1.5 : 1.0);
        }
        const double minuteAngle = std::fmod(m_seconds, 3600.0) / 60.0 * 6.0 * kPi / 180.0;
        const double secondAngle = std::fmod(m_seconds, 60.0) * 6.0 * kPi / 180.0;
        painter.drawLine(center, {center.x + std::sin(minuteAngle) * radius * 0.55,
                                  center.y - std::cos(minuteAngle) * radius * 0.55},
                         theme.text, 3.0);
        painter.drawLine(center, {center.x + std::sin(secondAngle) * radius * 0.80,
                                  center.y - std::cos(secondAngle) * radius * 0.80},
                         Color::rgb(0xFF9F0A), 2.0);
        painter.fillEllipse({center.x - 3, center.y - 3, 6, 6}, Color::rgb(0xFF9F0A));
    }

  private:
    double m_seconds = 0;
};

class LapHeader : public View
{
  public:
    LapHeader() {
        const char* names[] = {tr("Lap"), tr("Split"), tr("Total")};
        for (int i = 0; i < 3; ++i) {
            auto* label = addChild<Label>(names[i]);
            label->setFontSize(11);
            label->setWeight(600);
            label->setColor(ColorRecipe{Theme::current().text.withAlpha(0.45)});
            m_labels.push_back(label);
        }
    }

  protected:
    void layout() override {
        const double column = geometry().width / 3;
        for (int i = 0; i < 3; ++i)
            m_labels[i]->setGeometry({i * column, 0, column, geometry().height});
    }

  private:
    std::vector<Label*> m_labels;
};

class LapRow : public View
{
  public:
    LapRow(std::string number, std::string split, std::string total, bool fastest, bool slowest) {
        auto add = [this, fastest, slowest](const std::string& text, int index) {
            auto* label = addChild<Label>(text);
            label->setFontSize(13);
            label->setVerticallyCentered(true);
            if (index == 0)
                label->setWeight(600);
            if (fastest)
                label->setColor(ColorRecipe{Color::rgb(0x30D158)});
            else if (slowest)
                label->setColor(ColorRecipe{Color::rgb(0xFF5C6D)});
            m_labels.push_back(label);
        };
        add(std::move(number), 0);
        add(std::move(split), 1);
        add(std::move(total), 2);
    }

    SizeF sizeHint() const override { return {520, 30}; }

  protected:
    void layout() override {
        const double column = geometry().width / 3;
        for (int i = 0; i < 3; ++i)
            m_labels[i]->setGeometry({i * column, 0, column, geometry().height});
    }
    void paint(Painter& painter) override {
        painter.drawLine({0, geometry().height - 0.5}, {geometry().width, geometry().height - 0.5},
                         Theme::current().text.withAlpha(0.06), 1);
    }

  private:
    std::vector<Label*> m_labels;
};

// ---- world clock ---------------------------------------------------------

class WorldCard : public View
{
  public:
    WorldCard(WorldClock clock) : m_clock(std::move(clock)) {
        setName("world-card");
        m_face = addChild<AnalogFace>();
        m_city = addChild<Label>();
        m_city->setTextAlignment(Label::TextAlignment::Center);
        m_city->setFontSize(13);
        m_city->setWeight(600);
        m_city->setElide(Label::Elide::Right);
        m_offset = addChild<Label>();
        m_offset->setTextAlignment(Label::TextAlignment::Center);
        m_offset->setFontSize(11);
        m_offset->setColor(ColorRecipe{Theme::current().text.withAlpha(0.55)});
        m_sunrise = addChild<Label>();
        m_sunrise->setTextAlignment(Label::TextAlignment::Center);
        m_sunrise->setFontSize(11);
        m_sunrise->setColor(ColorRecipe{Theme::current().text.withAlpha(0.55)});
        m_remove = addChild<GlyphButton>("×", 22);
        m_remove->setName("world-remove");
        m_remove->setVisible(false);
        m_remove->onClicked = [this] {
            if (onRemove)
                onRemove(m_clock.id);
        };
        setTracksHover(true);
        m_hasCoordinates = zoneCoordinates(m_clock.zone, m_latitude, m_longitude);
        refresh(systemUses24HourClock());
    }

    SizeF sizeHint() const override { return {206, 210}; }
    bool acceptsPointer() const override { return true; }

    std::function<void(const std::string&)> onRemove;
    std::function<void(WorldCard*, double)> onDragMove;
    std::function<void(WorldCard*, double)> onDragEnd;

    const WorldClock& clock() const { return m_clock; }

    void refresh(bool twentyFourHour) {
        const auto now = std::chrono::system_clock::now();
        const auto parts = localTimeParts(m_clock.zone, now);
        m_face->setTime(parts[0], parts[1], parts[2]);
        if (m_hasCoordinates)
            m_face->setNight(!sunIsUp(m_latitude, m_longitude, now));
        if (twentyFourHour != m_twentyFour) {
            m_twentyFour = twentyFourHour;
            m_sunriseDay = -1;
        }
        const std::string city = m_clock.city + ", " + cityTime(m_clock.zone, now, m_twentyFour);
        if (m_city->text() != city)
            m_city->setText(city);
        const auto steady = std::chrono::steady_clock::now();
        if (m_lastOffset.time_since_epoch().count() == 0 || steady - m_lastOffset > std::chrono::seconds(30)) {
            m_lastOffset = steady;
            m_offset->setText(dayOffsetLine(m_clock.zone, now));
        }
        int day = 0;
        {
            const std::time_t raw = std::chrono::system_clock::to_time_t(now);
            std::tm tm{};
            localtime_r(&raw, &tm);
            day = tm.tm_yday;
        }
        if (day != m_sunriseDay) {
            m_sunriseDay = day;
            const std::string rise = sunriseTime(m_clock.zone, now, m_twentyFour);
            m_sunrise->setText(rise.empty() ? tr("No sunrise today")
                                            : std::string(tr("Sunrise")) + ": " + rise);
        }
    }

  protected:
    void layout() override {
        const double width = geometry().width;
        m_face->setGeometry({width / 2 - 55, 14, 110, 110});
        m_city->setGeometry({12, 132, width - 24, 20});
        m_offset->setGeometry({12, 154, width - 24, 18});
        m_sunrise->setGeometry({12, 174, width - 24, 18});
        m_remove->setGeometry({6, 6, 22, 22});
    }
    void hoverChanged() override {
        m_remove->setVisible(isHovered());
        requestPaint();
    }
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        const RectF card = localRect();
        painter.drawOuterShadow(card.adjusted(1, 2, -1, -2), 14, 6, Color{0, 0, 0, 30}, {0, 2});
        painter.fillRoundedRect(card, 14, theme.darkMode ? theme.secondBackground : Color::rgb(0xFFFFFF));
        painter.strokeRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), 14,
                                  theme.text.withAlpha(isHovered() ? 0.14 : 0.08), 1);
    }
    void pointerPress(const PointerEvent& event) override {
        m_pressed = true;
        m_dragging = false;
        m_pressX = windowPoint(event).x;
    }
    void pointerMove(const PointerEvent& event) override {
        if (!m_pressed)
            return;
        const double delta = windowPoint(event).x - m_pressX;
        if (!m_dragging && std::abs(delta) > 6) {
            m_dragging = true;
            if (parent())
                parent()->raiseChild(this);
        }
        if (m_dragging) {
            setTransform({{delta, 0}, 1});
            setOpacity(0.92);
            if (onDragMove)
                onDragMove(this, geometry().x + transform().translation.x + event.position.x);
        }
    }
    void pointerRelease(const PointerEvent& event) override {
        const bool dragged = m_dragging;
        m_pressed = false;
        m_dragging = false;
        const double parentX = geometry().x + transform().translation.x + event.position.x;
        setTransform({});
        setOpacity(1);
        if (dragged && onDragEnd)
            onDragEnd(this, parentX);
        requestPaint();
    }
    PointF windowPoint(const PointerEvent& event) const {
        PointF point = event.position;
        for (const View* view = this; view; view = view->parent()) {
            point += view->geometry().topLeft();
            point += view->transform().translation;
        }
        return point;
    }

  private:
    WorldClock m_clock;
    AnalogFace* m_face = nullptr;
    Label* m_city = nullptr;
    Label* m_offset = nullptr;
    Label* m_sunrise = nullptr;
    GlyphButton* m_remove = nullptr;
    std::chrono::steady_clock::time_point m_lastOffset{};
    int m_sunriseDay = -1;
    bool m_twentyFour = false;
    bool m_hasCoordinates = false;
    double m_latitude = 0;
    double m_longitude = 0;
    bool m_pressed = false;
    bool m_dragging = false;
    double m_pressX = 0;
};

PointF projectPoint(SizeF size, double latitude, double longitude) {
    const double drawWidth = std::max(size.width, size.height * 2.0);
    const double drawHeight = drawWidth / 2.0;
    const double offsetX = (size.width - drawWidth) / 2;
    const double offsetY = (size.height - drawHeight) / 2;
    return {(longitude + 180.0) / 360.0 * drawWidth + offsetX,
            (90.0 - latitude) / 180.0 * drawHeight + offsetY};
}

class MapNight : public View
{
  public:
    void setPhase(double declination, double sunLongitude) {
        if (m_hasPhase && declination == m_declination && sunLongitude == m_sunLongitude)
            return;
        m_hasPhase = true;
        m_declination = declination;
        m_sunLongitude = sunLongitude;
        requestPaint();
    }
    bool acceptsPointer() const override { return false; }

  protected:
    void paint(Painter& painter) override {
        if (!m_hasPhase)
            return;
        const double declination = m_declination * kPi / 180.0;
        const double sinDeclination = std::sin(declination);
        const double cosDeclination = std::cos(declination);
        const double step = 0.5;
        for (double longitude = -180.0; longitude < 180.0; longitude += step) {
            const double hourAngle = (longitude - m_sunLongitude) * kPi / 180.0;
            const double cosine = cosDeclination * std::cos(hourAngle);
            const double alpha = std::atan2(cosine, sinDeclination);
            std::vector<double> bounds{-kPi / 2, kPi / 2};
            for (const double raw : {-alpha, kPi - alpha}) {
                double latitude = std::remainder(raw, 2.0 * kPi);
                if (latitude > kPi / 2)
                    latitude = kPi - latitude;
                else if (latitude < -kPi / 2)
                    latitude = -kPi - latitude;
                bounds.push_back(latitude);
            }
            std::sort(bounds.begin(), bounds.end());
            bounds.erase(std::unique(bounds.begin(), bounds.end(),
                                     [](double a, double b) { return std::abs(a - b) < 1e-5; }),
                         bounds.end());
            const double x1 = projectPoint({geometry().width, geometry().height}, 0, longitude).x;
            const double x2 = projectPoint({geometry().width, geometry().height}, 0, std::min(180.0, longitude + step)).x;
            for (size_t i = 0; i + 1 < bounds.size(); ++i) {
                const double middle = (bounds[i] + bounds[i + 1]) / 2;
                if (sinDeclination * std::sin(middle) + cosine * std::cos(middle) >= 0)
                    continue;
                const PointF top = projectPoint({geometry().width, geometry().height}, bounds[i + 1] * 180.0 / kPi, longitude);
                const PointF bottom = projectPoint({geometry().width, geometry().height}, bounds[i] * 180.0 / kPi, longitude);
                if (bottom.y > top.y)
                    painter.fillRect({x1, top.y, x2 - x1, bottom.y - top.y}, Color{0, 0, 0, 44});
            }
        }
        const double sunLatitude = m_declination * kPi / 180.0;
        const double sunLongitude = m_sunLongitude * kPi / 180.0;
        const double ex = -std::sin(sunLongitude);
        const double ey = std::cos(sunLongitude);
        const double nx = -std::sin(sunLatitude) * std::cos(sunLongitude);
        const double ny = -std::sin(sunLatitude) * std::sin(sunLongitude);
        const double nz = std::cos(sunLatitude);
        Path path;
        bool started = false;
        double previousLongitude = 0;
        for (int degree = 0; degree <= 360; ++degree) {
            const double angle = degree * kPi / 180.0;
            const double px = nx * std::cos(angle) + ex * std::sin(angle);
            const double py = ny * std::cos(angle) + ey * std::sin(angle);
            const double pz = nz * std::cos(angle);
            const double latitude = std::asin(std::clamp(pz, -1.0, 1.0)) * 180.0 / kPi;
            const double longitude = std::atan2(py, px) * 180.0 / kPi;
            if (!started || std::abs(longitude - previousLongitude) > 90.0)
                path.moveTo(projectPoint({geometry().width, geometry().height}, latitude, longitude));
            else
                path.lineTo(projectPoint({geometry().width, geometry().height}, latitude, longitude));
            previousLongitude = longitude;
            started = true;
        }
        const Color line = Theme::current().darkMode ? Color{255, 255, 255, 165} : Color::rgb(0x7A7A80).withAlpha(0.7);
        painter.strokePath(path, line, 1.2);
    }

  private:
    bool m_hasPhase = false;
    double m_declination = 0;
    double m_sunLongitude = 0;
};

class WorldCardStrip : public View
{
  public:
    void setCards(const std::vector<WorldCard*>& cards) {
        m_cards = cards;
        requestLayout();
    }
    void setDropIndex(int index) {
        if (index == m_dropIndex)
            return;
        m_dropIndex = index;
        requestPaint();
    }

    SizeF sizeHint() const override {
        const double width = m_cards.empty() ? 48.0 : 48.0 + m_cards.size() * 206 + (m_cards.size() - 1) * 16;
        return {width, 238};
    }
    double heightForWidth(double) const override { return 238; }

  protected:
    void layout() override {
        for (size_t i = 0; i < m_cards.size(); ++i)
            m_cards[i]->setGeometry({24 + double(i) * 222, 12, 206, 210});
    }
    void paint(Painter& painter) override {
        if (m_dropIndex < 0)
            return;
        const double x = 24 + m_dropIndex * 222 - 9;
        painter.fillRoundedRect({x, 16, 3, 202}, 1.5, Theme::current().highlight);
    }

  private:
    std::vector<WorldCard*> m_cards;
    int m_dropIndex = -1;
};

class MapDots : public View
{
  public:
    void setDots(std::vector<PointF> dots, Color color) {
        m_dots = std::move(dots);
        m_color = color;
        requestPaint();
    }
    bool acceptsPointer() const override { return false; }

  protected:
    void paint(Painter& painter) override {
        for (const auto& dot : m_dots) {
            painter.fillEllipse({dot.x - 5, dot.y - 5, 10, 10}, m_color.withAlpha(0.18));
            painter.fillEllipse({dot.x - 3, dot.y - 3, 6, 6}, m_color);
        }
    }

  private:
    std::vector<PointF> m_dots;
    Color m_color;
};

class WorldMap : public View
{
  public:
    WorldMap() {
        setName("world-map");
        m_image = addChild<ImageView>();
        m_image->setFillMode(ImageView::FillMode::PreserveAspectCrop);
        m_night = addChild<MapNight>();
        m_night->setName("world-night");
        m_dots = addChild<MapDots>();
    }

    void setClocks(const std::vector<WorldClock>& clocks) {
        clearChildren(this);
        m_labels.clear();
        const auto& theme = Theme::current();
        m_image = addChild<ImageView>();
        m_image->setName("world-image");
        m_image->setFillMode(ImageView::FillMode::PreserveAspectCrop);
        m_image->setSource(worldAsset(theme.darkMode));
        m_dark = theme.darkMode;
        m_night = addChild<MapNight>();
        m_night->setName("world-night");
        m_dots = addChild<MapDots>();
        for (const auto& clock : clocks) {
            double latitude = 0, longitude = 0;
            if (!zoneCoordinates(clock.zone, latitude, longitude))
                continue;
            Pin pin;
            pin.latitude = latitude;
            pin.longitude = longitude;
            pin.zone = clock.zone;
            pin.city = addChild<Label>(clock.city);
            pin.city->setFontSize(11);
            pin.city->setWeight(600);
            pin.time = addChild<Label>();
            pin.time->setFontSize(10);
            pin.time->setColor(ColorRecipe{theme.text.withAlpha(0.6)});
            m_labels.push_back(std::move(pin));
        }
        raiseChild(m_dots);
        m_dotColor = Color::rgb(0xFF9F0A);
        m_lastSolarMinute = -1;
        requestLayout();
        refresh(systemUses24HourClock());
    }

    void refresh(bool twentyFourHour) {
        m_twentyFour = twentyFourHour;
        const auto now = std::chrono::system_clock::now();
        const auto minute =
            std::chrono::duration_cast<std::chrono::minutes>(now.time_since_epoch()).count();
        if (minute != m_lastSolarMinute) {
            m_lastSolarMinute = minute;
            const auto [latitude, longitude] = subsolarPoint(now);
            m_night->setPhase(latitude, longitude);
        }
        for (auto& pin : m_labels) {
            const std::string time = cityTime(pin.zone, now, m_twentyFour);
            if (pin.time->text() != time)
                pin.time->setText(time);
        }
        const auto& theme = Theme::current();
        if (theme.darkMode != m_dark) {
            m_dark = theme.darkMode;
            m_image->setSource(worldAsset(m_dark));
            for (auto& pin : m_labels)
                pin.time->setColor(ColorRecipe{theme.text.withAlpha(0.6)});
            requestLayout();
        }
    }

  protected:
    void layout() override {
        m_image->setGeometry(localRect());
        m_night->setGeometry(localRect());
        m_dots->setGeometry(localRect());
        std::vector<PointF> dots;
        std::vector<RectF> placed;
        for (auto& pin : m_labels) {
            const PointF point = mapPoint(pin.latitude, pin.longitude);
            dots.push_back(point);
            const double labelWidth = 140;
            const bool toLeft = point.x + 8 + labelWidth > geometry().width - 4;
            double labelX = toLeft ? point.x - 8 - labelWidth : point.x + 8;
            labelX = std::clamp(labelX, 4.0, std::max(4.0, geometry().width - labelWidth - 4));
            pin.city->setTextAlignment(toLeft ? Label::TextAlignment::Right : Label::TextAlignment::Left);
            pin.time->setTextAlignment(toLeft ? Label::TextAlignment::Right : Label::TextAlignment::Left);
            RectF label{labelX, std::clamp(point.y - 8, 4.0, std::max(4.0, geometry().height - 36)),
                        labelWidth, 32};
            for (int attempt = 0; attempt < 6; ++attempt) {
                bool clash = false;
                for (const auto& other : placed) {
                    if (label.x < other.x + other.width && label.x + label.width > other.x &&
                        label.y < other.y + other.height && label.y + label.height > other.y) {
                        clash = true;
                        break;
                    }
                }
                if (!clash)
                    break;
                if (attempt == 0)
                    label.y = point.y + 24;
                else if (attempt == 1)
                    label.y = point.y - 40;
                else
                    label.y += 34;
                label.y = std::clamp(label.y, 4.0, std::max(4.0, geometry().height - 36));
            }
            placed.push_back(label);
            pin.city->setGeometry({label.x, label.y, label.width, 16});
            pin.time->setGeometry({label.x, label.y + 15, label.width, 14});
        }
        m_dots->setDots(std::move(dots), m_dotColor);
    }
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        painter.fillRect(localRect(), theme.darkMode ? Color::rgb(0x0B0F14) : Color::rgb(0xF4F5F8));
        for (int longitude = -150; longitude <= 150; longitude += 30) {
            const PointF top = mapPoint(85, longitude);
            const PointF bottom = mapPoint(-85, longitude);
            painter.drawLine(top, bottom, theme.text.withAlpha(0.045), 1);
        }
        for (int latitude = -60; latitude <= 60; latitude += 30) {
            const PointF left = mapPoint(latitude, -178);
            const PointF right = mapPoint(latitude, 178);
            painter.drawLine(left, right, theme.text.withAlpha(0.045), 1);
        }
    }

  private:
    struct Pin {
        Label* city = nullptr;
        Label* time = nullptr;
        double latitude = 0;
        double longitude = 0;
        std::string zone;
    };

    PointF mapPoint(double latitude, double longitude) const {
        return projectPoint({geometry().width, geometry().height}, latitude, longitude);
    }

    ImageView* m_image = nullptr;
    MapNight* m_night = nullptr;
    MapDots* m_dots = nullptr;
    std::vector<Pin> m_labels;
    Color m_dotColor;
    bool m_dark = false;
    bool m_twentyFour = false;
    int64_t m_lastSolarMinute = -1;
};

class WorldPage : public View
{
  public:
    WorldPage(Store& store) : m_store(store) {
        setName("page-world");
        m_map = addChild<WorldMap>();
        m_scroll = addChild<ScrollView>();
        m_scroll->setScrollDirections(true, false);
        m_scroll->setElastic(true);
        auto strip = std::make_unique<WorldCardStrip>();
        m_strip = strip.get();
        m_scroll->setContentView(std::move(strip));
        m_empty = addChild<Label>(tr("Add a city to see its time"));
        m_empty->setFontSize(15);
        m_empty->setColor(ColorRecipe{Theme::current().text.withAlpha(0.45)});
        m_empty->setTextAlignment(Label::TextAlignment::Center);
        m_empty->setVisible(false);
        if (m_store.worldClocks().empty()) {
            WorldClock local;
            local.id = "local";
            local.city = "Local time";
            local.zone = localZone();
            m_store.addWorldClock(local);
        }
        reload();
    }

    void refresh() {
        const auto now = std::chrono::system_clock::now();
        const auto second = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
        if (second == m_lastSecond)
            return;
        m_lastSecond = second;
        const auto steady = std::chrono::steady_clock::now();
        if (m_lastFormatCheck.time_since_epoch().count() == 0 ||
            steady - m_lastFormatCheck > std::chrono::seconds(30)) {
            m_lastFormatCheck = steady;
            m_twentyFour = systemUses24HourClock();
        }
        m_map->refresh(m_twentyFour);
        for (auto* card : m_cards)
            card->refresh(m_twentyFour);
    }

    void onShown() {
        m_lastSecond = 0;
        reload();
    }

    void addCity() {
        if (m_dialog)
            m_dialog->close();
        m_dialog = std::make_unique<DialogWindow>(window(), tr("Add City"), 440);
        DialogWindow* dialog = m_dialog.get();
        dialog->setContent<CityPicker>(popularCities(), [this, dialog](const ZoneMatch& match) {
            WorldClock clock;
            clock.id = match.zone + "#" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
            clock.city = match.city;
            clock.zone = match.zone;
            m_store.addWorldClock(clock);
            dialog->close();
            EventLoop::current()->post([this] { reload(); });
        });
        dialog->show();
    }

  protected:
    void layout() override {
        const double mapHeight = std::max(240.0, geometry().height - 248);
        m_map->setGeometry({0, 0, geometry().width, mapHeight});
        m_scroll->setGeometry({0, mapHeight, geometry().width, std::max(0.0, geometry().height - mapHeight)});
        m_empty->setGeometry({0, mapHeight / 2 - 40, geometry().width, 30});
        m_empty->setVisible(m_cards.empty());
    }

  private:
    class CityPicker : public View
    {
      public:
        CityPicker(std::vector<ZoneMatch> popular, std::function<void(const ZoneMatch&)> picked)
            : m_popular(std::move(popular)), m_picked(std::move(picked)) {
            m_search = addChild<TextField>();
            m_search->setPlaceholder(tr("Search cities"));
            m_search->setName("city-search");
            m_scroll = addChild<ScrollView>();
            m_scroll->setScrollDirections(false, true);
            auto column = std::make_unique<Column>();
            column->setMargins({0, 4, 0, 4});
            m_list = column.get();
            m_scroll->setContentView(std::move(column));
            m_search->onTextChanged = [this] { rebuild(); };
            rebuild();
        }

        SizeF sizeHint() const override { return {408, 380}; }
        double heightForWidth(double) const override { return 380; }

      protected:
        void layout() override {
            m_search->setGeometry({0, 0, geometry().width, 32});
            m_scroll->setGeometry({0, 40, geometry().width, std::max(0.0, geometry().height - 40)});
        }

      private:
        void rebuild() {
            clearChildren(m_list);
            const std::string query = m_search->text();
            const auto matches = query.empty() ? m_popular : searchTimeZones(query);
            for (const auto& match : matches) {
                auto* row = m_list->addChild<CityRow>(match.city, match.zone);
                row->setName("city-row");
                row->setLayoutHints({true, false, 1, Alignment::Default, -1, 38});
                row->onClicked = [this, match] {
                    if (m_picked)
                        m_picked(match);
                };
            }
            m_list->requestLayout();
        }

        std::vector<ZoneMatch> m_popular;
        std::function<void(const ZoneMatch&)> m_picked;
        TextField* m_search = nullptr;
        ScrollView* m_scroll = nullptr;
        Column* m_list = nullptr;
    };

    void reload() {
        m_clocks = m_store.worldClocks();
        std::vector<WorldClock> shown = m_clocks;
        const std::string local = localZone();
        for (auto& clock : shown) {
            if (clock.zone == local)
                clock.city = tr("Local time");
        }
        m_strip->setCards({});
        clearChildren(m_strip);
        m_cards.clear();
        for (size_t i = 0; i < m_clocks.size(); ++i) {
            auto* card = m_strip->addChild<WorldCard>(shown[i]);
            card->onRemove = [this](const std::string& id) {
                m_store.removeWorldClock(id);
                EventLoop::current()->post([this] { reload(); });
            };
            card->onDragMove = [this](WorldCard* dragged, double x) { previewDrop(dragged, x); };
            card->onDragEnd = [this](WorldCard* dragged, double x) { dropCard(dragged, x); };
            m_cards.push_back(card);
        }
        m_strip->setCards(m_cards);
        m_strip->setDropIndex(-1);
        m_map->setClocks(shown);
        m_empty->setVisible(m_clocks.empty());
        requestLayout();
    }

    int dropIndexForX(double x) const {
        if (m_cards.empty())
            return -1;
        const int target = int((x - 24 + 103) / 222);
        return std::clamp(target, 0, int(m_cards.size()) - 1);
    }

    void previewDrop(WorldCard*, double x) {
        m_strip->setDropIndex(dropIndexForX(x));
    }

    void dropCard(WorldCard* dragged, double x) {
        const int target = dropIndexForX(x);
        m_strip->setDropIndex(-1);
        const auto id = dragged->clock().id;
        auto current = std::find_if(m_clocks.begin(), m_clocks.end(), [&](const WorldClock& c) { return c.id == id; });
        if (current == m_clocks.end() || target < 0)
            return;
        const int from = int(current - m_clocks.begin());
        if (target == from) {
            m_strip->requestPaint();
            return;
        }
        const WorldClock moved = *current;
        m_clocks.erase(current);
        m_clocks.insert(m_clocks.begin() + target, moved);
        m_store.reorderWorldClocks(m_clocks);
        EventLoop::current()->post([this] { reload(); });
    }

    Store& m_store;
    WorldMap* m_map = nullptr;
    ScrollView* m_scroll = nullptr;
    WorldCardStrip* m_strip = nullptr;
    Label* m_empty = nullptr;
    std::vector<WorldCard*> m_cards;
    std::vector<WorldClock> m_clocks;
    std::unique_ptr<DialogWindow> m_dialog;
    int64_t m_lastSecond = 0;
    std::chrono::steady_clock::time_point m_lastFormatCheck{};
    bool m_twentyFour = false;
};

// ---- alarms --------------------------------------------------------------

class AlarmCard : public View
{
  public:
    AlarmCard(Alarm alarm) : m_alarm(std::move(alarm)) {
        setName("alarm-card");
        m_time = addChild<Label>(wallTime(m_alarm.hour, m_alarm.minute, systemUses24HourClock()));
        m_time->setFontSize(32);
        m_time->setWeight(300);
        m_name = addChild<Label>(m_alarm.name.empty() ? tr("Alarm") : m_alarm.name);
        m_name->setFontSize(13);
        m_name->setWeight(600);
        m_name->setElide(Label::Elide::Right);
        m_repeat = addChild<Label>(repeatSummary(m_alarm));
        m_repeat->setFontSize(11);
        m_repeat->setColor(ColorRecipe{Theme::current().text.withAlpha(0.55)});
        m_toggle = addChild<Switch>();
        m_toggle->setChecked(m_alarm.enabled);
        m_toggle->onToggled = [this](bool on) {
            m_alarm.enabled = on;
            applyState();
            if (onEnabled)
                onEnabled(m_alarm.id, on);
        };
        m_remove = addChild<GlyphButton>("×", 22);
        m_remove->setName("alarm-remove");
        m_remove->setVisible(false);
        m_remove->onClicked = [this] {
            if (onRemove)
                onRemove(m_alarm.id);
        };
        setTracksHover(true);
        applyState();
    }

    SizeF sizeHint() const override { return {220, 164}; }
    bool acceptsPointer() const override { return true; }
    CursorShape cursorShape() const override { return CursorShape::Pointer; }

    std::function<void(int64_t)> onEdit;
    std::function<void(int64_t)> onRemove;
    std::function<void(int64_t, bool)> onEnabled;

  protected:
    void layout() override {
        const double width = geometry().width;
        m_time->setGeometry({16, 10, width - 70, 42});
        m_name->setGeometry({16, 56, width - 32, 20});
        m_repeat->setGeometry({16, 78, width - 32, 18});
        m_toggle->setGeometry({16, geometry().height - 40, 44, 24});
        m_remove->setGeometry({6, 6, 22, 22});
    }
    void hoverChanged() override {
        m_remove->setVisible(isHovered());
        requestPaint();
    }
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        const RectF card = localRect();
        painter.drawOuterShadow(card.adjusted(1, 2, -1, -2), 14, 6, Color{0, 0, 0, 28}, {0, 2});
        painter.fillRoundedRect(card, 14, theme.darkMode ? theme.secondBackground : Color::rgb(0xFFFFFF));
        painter.strokeRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), 14,
                                  theme.text.withAlpha(isHovered() ? 0.14 : 0.08), 1);
    }
    void pointerRelease(const PointerEvent& event) override {
        if (localRect().contains(event.position) && onEdit)
            onEdit(m_alarm.id);
    }

  private:
    void applyState() {
        const Color color = Theme::current().text.withAlpha(m_alarm.enabled ? 1.0 : 0.4);
        m_time->setColor(ColorRecipe{color});
        m_name->setColor(ColorRecipe{color});
    }

    Alarm m_alarm;
    Label* m_time = nullptr;
    Label* m_name = nullptr;
    Label* m_repeat = nullptr;
    Switch* m_toggle = nullptr;
    GlyphButton* m_remove = nullptr;
};

class AlarmsGrid : public View
{
  public:
    void setAlarms(std::vector<Alarm> alarms) {
        clearChildren(this);
        m_cards.clear();
        for (auto& alarm : alarms) {
            auto* card = addChild<AlarmCard>(alarm);
            card->onEdit = [this](int64_t id) {
                if (onEdit)
                    onEdit(id);
            };
            card->onRemove = [this](int64_t id) {
                if (onRemove)
                    onRemove(id);
            };
            card->onEnabled = [this](int64_t id, bool on) {
                if (onEnabled)
                    onEnabled(id, on);
            };
            m_cards.push_back(card);
        }
        requestLayout();
    }

    std::function<void(int64_t)> onEdit;
    std::function<void(int64_t)> onRemove;
    std::function<void(int64_t, bool)> onEnabled;

    SizeF sizeHint() const override { return {600, 164}; }
    double heightForWidth(double width) const override {
        const int columns = std::max(1, int((width + kCardGap) / (220 + kCardGap)));
        const int rows = m_cards.empty() ? 0 : int((m_cards.size() + columns - 1) / columns);
        return rows == 0 ? 0 : rows * 164 + (rows - 1) * kCardGap;
    }

  protected:
    void layout() override {
        if (m_cards.empty())
            return;
        const int columns = std::max(1, int((geometry().width + kCardGap) / (220 + kCardGap)));
        const double width = (geometry().width - (columns - 1) * kCardGap) / columns;
        for (size_t i = 0; i < m_cards.size(); ++i) {
            const int column = int(i) % columns;
            const int row = int(i) / columns;
            m_cards[i]->setGeometry({column * (width + kCardGap), row * (164 + kCardGap), width, 164});
        }
    }

  private:
    std::vector<AlarmCard*> m_cards;
};

class AlarmsPage : public View
{
  public:
    AlarmsPage(Store& store) : m_store(store) {
        setName("page-alarms");
        m_scroll = addChild<ScrollView>();
        m_scroll->setScrollDirections(false, true);
        auto column = std::make_unique<Column>();
        column->setMargins({28, 24, 28, 24});
        m_column = column.get();
        m_scroll->setContentView(std::move(column));
        m_grid = m_column->addChild<AlarmsGrid>();
        m_grid->setLayoutHints({true, false, 1, Alignment::Default, -1, -1});
        m_grid->onEdit = [this](int64_t id) { editAlarm(id); };
        m_grid->onRemove = [this](int64_t id) {
            m_store.removeAlarm(id);
            rescheduleAlarms();
            EventLoop::current()->post([this] { refresh(); });
        };
        m_grid->onEnabled = [this](int64_t id, bool on) {
            m_store.setAlarmEnabled(id, on);
            rescheduleAlarms();
        };
        m_empty = addChild<Label>(tr("No alarms"));
        m_empty->setFontSize(16);
        m_empty->setColor(ColorRecipe{Theme::current().text.withAlpha(0.45)});
        m_empty->setTextAlignment(Label::TextAlignment::Center);
        refresh();
    }

    void refresh() {
        auto alarms = m_store.alarms();
        std::string signature;
        for (const auto& alarm : alarms) {
            signature += std::to_string(alarm.id) + ":" + std::to_string(alarm.hour) + ":" +
                         std::to_string(alarm.minute) + ":" + std::to_string(alarm.weekdays) + ":" +
                         std::to_string(alarm.enabled) + ":" + alarm.name + ":" + alarm.sound + ";";
        }
        if (signature != m_signature) {
            m_signature = signature;
            m_grid->setAlarms(std::move(alarms));
            m_empty->setVisible(m_grid->children().empty());
            m_grid->requestLayout();
        }
    }

    void onShown() { refresh(); }

    void addAlarm() {
        Alarm alarm;
        const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm tm{};
        localtime_r(&now, &tm);
        alarm.hour = (tm.tm_hour + 1) % 24;
        alarm.minute = 0;
        alarm.name = tr("Alarm");
        alarm.recurring = false;
        alarm.weekdays = 0;
        alarm.nextOccurrenceUtc = nextAlarmOccurrenceUtc(alarm.hour, alarm.minute, 0x7f,
                                                         std::chrono::system_clock::now());
        openEditor(alarm, false);
    }

    void editAlarm(int64_t id) {
        auto alarms = m_store.alarms();
        const auto found = std::find_if(alarms.begin(), alarms.end(), [id](const Alarm& a) { return a.id == id; });
        if (found != alarms.end())
            openEditor(*found, true);
    }

  protected:
    void layout() override {
        m_scroll->setGeometry(localRect());
        m_empty->setGeometry({0, geometry().height / 2 - 20, geometry().width, 28});
        m_empty->setVisible(m_grid->children().empty());
    }

  private:
    void openEditor(const Alarm& alarm, bool existing) {
        if (m_dialog)
            m_dialog->close();
        m_dialog = std::make_unique<DialogWindow>(window(), tr("Alarm"), 460);
        DialogWindow* dialog = m_dialog.get();
        auto* editor = dialog->setContent<AlarmEditor>(alarm, existing);
        editor->onSave = [this, dialog](Alarm value) {
            if (value.name.empty())
                value.name = tr("Alarm");
            m_store.saveAlarm(value);
            rescheduleAlarms();
            dialog->close();
            EventLoop::current()->post([this] { refresh(); });
        };
        editor->onDelete = [this, dialog](int64_t id) {
            m_store.removeAlarm(id);
            rescheduleAlarms();
            dialog->close();
            EventLoop::current()->post([this] { refresh(); });
        };
        editor->onCancel = [dialog] { dialog->close(); };
        dialog->show();
    }

    class AlarmEditor : public View
    {
      public:
        AlarmEditor(const Alarm& alarm, bool existing) : m_alarm(alarm), m_existing(existing) {
            m_twentyFour = systemUses24HourClock();
            const int hour = m_twentyFour ? alarm.hour : (alarm.hour % 12 == 0 ? 12 : alarm.hour % 12);
            std::ostringstream hourText;
            hourText << std::setfill('0') << std::setw(m_twentyFour ? 2 : 1) << hour;
            m_hour = addChild<TextField>(hourText.str());
            m_hour->setName("alarm-hour");
            m_hour->setHorizontallyCentered(true);
            m_hour->setFontSize(38);
            m_hour->setFontWeight(300);
            m_hour->setTextMargins(0, 0);
            m_hour->setMaximumLength(2);
            m_hour->setValidator(numeric);
            std::ostringstream minuteText;
            minuteText << std::setfill('0') << std::setw(2) << alarm.minute;
            m_minute = addChild<TextField>(minuteText.str());
            m_minute->setName("alarm-minute");
            m_minute->setHorizontallyCentered(true);
            m_minute->setFontSize(38);
            m_minute->setFontWeight(300);
            m_minute->setTextMargins(0, 0);
            m_minute->setMaximumLength(2);
            m_minute->setValidator(numeric);
            m_colon = addChild<Label>(":");
            m_colon->setFontSize(36);
            m_colon->setWeight(300);
            m_colon->setTextAlignment(Label::TextAlignment::Center);
            m_period = m_twentyFour ? nullptr
                                    : addChild<SegmentedControl>(std::vector<std::string>{tr("AM"), tr("PM")});
            if (m_period) {
                m_period->setContentHeight(30);
                m_period->setFontSize(12);
                m_period->setCurrentIndex(alarm.hour >= 12 ? 1 : 0);
            }
            m_days.resize(7);
            m_weekdays = alarm.recurring ? alarm.weekdays : 0;
            for (int day = 0; day < 7; ++day) {
                auto* circle = addChild<DayCircle>(dayName(day));
                circle->setChecked(m_weekdays & (1u << day));
                circle->setName("alarm-day");
                circle->onToggled = [this, day](bool on) {
                    if (on)
                        m_weekdays |= uint8_t(1u << day);
                    else
                        m_weekdays &= uint8_t(~(1u << day));
                };
                m_days[day] = circle;
            }
            m_label = addChild<TextField>(alarm.name == tr("Alarm") ? std::string() : alarm.name);
            m_label->setPlaceholder(tr("Label"));
            m_label->setName("alarm-label");
            m_soundLabel = addChild<Label>(tr("Sound"));
            m_soundLabel->setFontSize(13);
            m_soundLabel->setVerticallyCentered(true);
            m_sound = addChild<ComboBox>(soundNames());
            m_sound->setCurrentIndex(soundIndex(alarm.sound));
            m_sound->onActivated = [this](int index) { m_soundPath = soundPath(index); };
            m_soundPath = alarm.sound;
            m_snooze = addChild<CheckBox>(tr("Snooze"));
            m_snooze->setChecked(alarm.snoozeEnabled);
            m_snooze->onToggled = [this](bool on) {
                if (m_snoozeMinutes)
                    m_snoozeMinutes->setEnabled(on);
            };
            m_snoozeItems = {1, 3, 5, 10, 15, 30, 60};
            std::vector<std::string> minutes;
            for (const int value : m_snoozeItems)
                minutes.push_back(format(tr("{n} min"), {{"n", std::to_string(value)}}));
            m_snoozeMinutes = addChild<ComboBox>(minutes);
            m_snoozeMinutes->setCurrentIndex(std::max(0, int(std::find(m_snoozeItems.begin(), m_snoozeItems.end(),
                                                                      alarm.snoozeMinutes) -
                                                          m_snoozeItems.begin())));
            m_snoozeMinutes->setEnabled(alarm.snoozeEnabled);
            if (m_existing) {
                m_delete = addChild<PillButton>(tr("Delete"), themeGray(), Color::rgb(0xFF453A));
                m_delete->setName("alarm-delete");
                m_delete->onClicked = [this] {
                    if (onDelete)
                        onDelete(m_alarm.id);
                };
            }
            m_cancel = addChild<PillButton>(tr("Cancel"), themeGray(), Theme::current().text);
            m_cancel->setName("alarm-cancel");
            m_cancel->onClicked = [this] {
                if (onCancel)
                    onCancel();
            };
            m_save = addChild<PillButton>(tr("Save"), Color::rgb(0x30D158), Color::rgb(0xFFFFFF));
            m_save->setName("alarm-save");
            m_save->onClicked = [this] { save(); };
        }

        SizeF sizeHint() const override { return {428, 336}; }
        double heightForWidth(double) const override { return 336; }

        std::function<void(Alarm)> onSave;
        std::function<void(int64_t)> onDelete;
        std::function<void()> onCancel;

      protected:
        void layout() override {
            const double width = geometry().width;
            const double timeWidth = m_period ? 250 : 160;
            const double left = (width - timeWidth) / 2;
            m_hour->setGeometry({left, 0, 70, 58});
            m_colon->setGeometry({left + 70, 0, 20, 58});
            m_minute->setGeometry({left + 90, 0, 70, 58});
            if (m_period)
                m_period->setGeometry({left + 170, 14, 80, 30});
            const double dayWidth = std::min(7 * 34 + 6 * 6.0, width);
            const double dayLeft = (width - dayWidth) / 2;
            for (int day = 0; day < 7; ++day)
                m_days[day]->setGeometry({dayLeft + day * 40, 74, 34, 34});
            m_label->setGeometry({0, 122, width, 32});
            m_soundLabel->setGeometry({0, 168, 80, 30});
            m_sound->setGeometry({width - 200, 168, 200, 30});
            m_snooze->setGeometry({0, 208, 120, 30});
            m_snoozeMinutes->setGeometry({width - 200, 208, 120, 30});
            if (m_delete)
                m_delete->setGeometry({0, 288, 100, 40});
            m_cancel->setGeometry({width - 236, 288, 100, 40});
            m_save->setGeometry({width - 116, 288, 116, 40});
        }

      private:
        static bool numeric(const std::string& text) {
            return text.size() <= 2 &&
                   std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isdigit(c); });
        }
        static Color themeGray() {
            const auto& theme = Theme::current();
            return theme.darkMode ? Color::rgb(0x3A3A3C) : Color::rgb(0xE6E6E8);
        }
        void save() {
            int hour = 0;
            if (m_twentyFour) {
                hour = std::clamp(numberFrom(m_hour, 0), 0, 23);
            } else {
                hour = std::clamp(numberFrom(m_hour, 12), 1, 12) % 12;
                if (m_period->currentIndex() == 1)
                    hour += 12;
            }
            const int minute = std::clamp(numberFrom(m_minute, 0), 0, 59);
            Alarm value = m_alarm;
            value.hour = hour;
            value.minute = minute;
            value.name = m_label->text().empty() ? tr("Alarm") : m_label->text();
            value.sound = m_soundPath;
            value.snoozeEnabled = m_snooze->isChecked();
            value.snoozeMinutes = m_snoozeItems[size_t(std::max(0, m_snoozeMinutes->currentIndex()))];
            value.recurring = m_weekdays != 0;
            value.weekdays = m_weekdays ? m_weekdays : 0x7f;
            value.nextOccurrenceUtc =
                nextAlarmOccurrenceUtc(value.hour, value.minute, value.weekdays, std::chrono::system_clock::now());
            if (onSave)
                onSave(value);
        }

        Alarm m_alarm;
        bool m_existing;
        bool m_twentyFour = false;
        TextField* m_hour = nullptr;
        TextField* m_minute = nullptr;
        Label* m_colon = nullptr;
        SegmentedControl* m_period = nullptr;
        std::vector<DayCircle*> m_days;
        uint8_t m_weekdays = 0;
        TextField* m_label = nullptr;
        Label* m_soundLabel = nullptr;
        ComboBox* m_sound = nullptr;
        std::string m_soundPath;
        CheckBox* m_snooze = nullptr;
        ComboBox* m_snoozeMinutes = nullptr;
        std::vector<int> m_snoozeItems;
        PillButton* m_delete = nullptr;
        PillButton* m_cancel = nullptr;
        PillButton* m_save = nullptr;
    };

    Store& m_store;
    ScrollView* m_scroll = nullptr;
    Column* m_column = nullptr;
    AlarmsGrid* m_grid = nullptr;
    Label* m_empty = nullptr;
    std::string m_signature;
    std::unique_ptr<DialogWindow> m_dialog;
};

// ---- stopwatch -----------------------------------------------------------

class StopwatchPage : public View
{
  public:
    StopwatchPage() {
        setName("page-stopwatch");
        m_display = addChild<Label>("00:00.00");
        m_display->setName("stopwatch-display");
        m_display->setTextAlignment(Label::TextAlignment::Center);
        m_display->setFontSize(62);
        m_display->setWeight(200);
        if (!Theme::current().fixedFontFamily.empty())
            m_display->setFontFamily(Theme::current().fixedFontFamily);
        m_face = addChild<StopwatchFace>();
        m_face->setName("stopwatch-face");
        m_face->setVisible(false);
        m_header = addChild<LapHeader>();
        m_header->setVisible(false);
        m_scroll = addChild<ScrollView>();
        m_scroll->setScrollDirections(false, true);
        m_scroll->setBarsBelowContent(true);
        auto column = std::make_unique<Column>();
        m_laps = column.get();
        m_scroll->setContentView(std::move(column));
        m_reset = addChild<PillButton>(tr("Reset"), gray(), Theme::current().text);
        m_reset->setName("stopwatch-reset");
        m_reset->onClicked = [this] {
            m_stopwatch.reset();
            m_lastLap = {};
            rebuildLaps();
            update();
        };
        m_lapButton = addChild<PillButton>(tr("Lap"), gray(), Theme::current().text);
        m_lapButton->setName("stopwatch-lap");
        m_lapButton->onClicked = [this] {
            if (!m_stopwatch.running())
                return;
            m_stopwatch.lap();
            m_lastLap = m_stopwatch.elapsed();
            rebuildLaps();
        };
        m_toggle = addChild<PillButton>(tr("Start"), Color::rgb(0x30D158), Color::rgb(0xFFFFFF));
        m_toggle->setName("stopwatch-toggle");
        m_toggle->onClicked = [this] {
            if (m_stopwatch.running())
                m_stopwatch.pause();
            else
                m_stopwatch.start();
            update();
        };
        update();
    }

    void refresh() {
        if (!m_stopwatch.running())
            return;
        update();
    }

    void setAnalog(bool analog) {
        m_analog = analog;
        m_display->setVisible(!analog);
        m_face->setVisible(analog);
        requestLayout();
    }

    bool analog() const { return m_analog; }

  protected:
    void layout() override {
        const double top = m_analog ? 16.0 : 30.0;
        const double faceSize = std::min(300.0, std::max(180.0, geometry().height * 0.42));
        m_display->setGeometry({0, top, geometry().width, 120});
        m_face->setGeometry({geometry().width / 2 - faceSize / 2, top, faceSize, faceSize});
        const double contentWidth = std::min(560.0, geometry().width - 48);
        const double left = (geometry().width - contentWidth) / 2;
        const double headerTop = m_analog ? top + faceSize + 12 : 168;
        m_header->setGeometry({left, headerTop, contentWidth, 26});
        const double controlsTop = geometry().height - 66;
        m_scroll->setGeometry({left, headerTop + 30, contentWidth,
                              std::max(0.0, controlsTop - headerTop - 38)});
        const double buttonWidth = 104;
        const double total = buttonWidth * 3 + 24;
        const double buttonLeft = (geometry().width - total) / 2;
        m_reset->setGeometry({buttonLeft, controlsTop, buttonWidth, 40});
        m_lapButton->setGeometry({buttonLeft + buttonWidth + 12, controlsTop, buttonWidth, 40});
        m_toggle->setGeometry({buttonLeft + (buttonWidth + 12) * 2, controlsTop, buttonWidth, 40});
    }

    void paint(Painter& painter) override {
        painter.fillRect(localRect(), Theme::current().background);
    }

  private:
    static Color gray() {
        const auto& theme = Theme::current();
        return theme.darkMode ? Color::rgb(0x3A3A3C) : Color::rgb(0xE6E6E8);
    }

    void update() {
        const auto elapsed = m_stopwatch.elapsed();
        m_display->setText(stopwatchTime(elapsed));
        m_face->setSeconds(double(elapsed.count()) / 1e9);
        m_toggle->setText(m_stopwatch.running() ? tr("Stop") : tr("Start"));
        m_toggle->setBackground(m_stopwatch.running() ? Color::rgb(0xFF453A) : Color::rgb(0x30D158));
        m_lapButton->setEnabled(m_stopwatch.running());
        m_reset->setEnabled(!m_stopwatch.running() && (elapsed.count() > 0 || !m_stopwatch.laps().empty()));
        m_header->setVisible(!m_stopwatch.laps().empty());
        requestPaint();
    }

    void rebuildLaps() {
        clearChildren(m_laps);
        const auto& laps = m_stopwatch.laps();
        if (laps.empty()) {
            m_header->setVisible(false);
            m_scroll->requestLayout();
            update();
            return;
        }
        std::vector<std::chrono::nanoseconds> splits;
        splits.reserve(laps.size());
        std::chrono::nanoseconds previous{};
        for (const auto& lap : laps) {
            splits.push_back(lap - previous);
            previous = lap;
        }
        int fastest = -1;
        int slowest = -1;
        if (splits.size() >= 2) {
            fastest = 0;
            slowest = 0;
            for (size_t i = 1; i < splits.size(); ++i) {
                if (splits[i] < splits[size_t(fastest)])
                    fastest = int(i);
                if (splits[i] > splits[size_t(slowest)])
                    slowest = int(i);
            }
            if (splits[size_t(fastest)] == splits[size_t(slowest)])
                fastest = slowest = -1;
        }
        for (size_t i = laps.size(); i-- > 0;) {
            auto* row = m_laps->addChild<LapRow>(std::to_string(i + 1), stopwatchTime(splits[i]),
                                                 stopwatchTime(laps[i]), int(i) == fastest, int(i) == slowest);
            row->setLayoutHints({true, false, 1, Alignment::Default, -1, 30});
        }
        m_header->setVisible(true);
        m_laps->requestLayout();
        m_scroll->requestLayout();
        update();
    }

    Stopwatch m_stopwatch;
    std::chrono::nanoseconds m_lastLap{};
    Label* m_display = nullptr;
    StopwatchFace* m_face = nullptr;
    LapHeader* m_header = nullptr;
    ScrollView* m_scroll = nullptr;
    Column* m_laps = nullptr;
    PillButton* m_reset = nullptr;
    PillButton* m_lapButton = nullptr;
    PillButton* m_toggle = nullptr;
    bool m_analog = false;
};

// ---- timers --------------------------------------------------------------

struct TimerRuntime {
    int64_t id = 0;
    std::string label;
    std::string sound;
    std::chrono::steady_clock::time_point started;
    std::chrono::nanoseconds total{};
    std::chrono::nanoseconds remaining{};
    bool running = true;
};

std::chrono::nanoseconds remainingOf(const TimerRuntime& timer) {
    if (!timer.running)
        return timer.remaining;
    const auto elapsed = std::chrono::steady_clock::now() - timer.started;
    return std::max(std::chrono::nanoseconds{}, timer.remaining - elapsed);
}

class NumberField : public TextField
{
  public:
    using TextField::TextField;

    std::function<void(int)> onStep;

    int value() const {
        try {
            return text().empty() ? 0 : std::stoi(text());
        } catch (...) {
            return 0;
        }
    }

  protected:
    bool keyPress(const KeyEvent& event) override {
        if (event.key == key::Up || event.key == key::Down) {
            const int next = std::clamp(value() + (event.key == key::Up ? 1 : -1), 0, 99);
            setText(std::to_string(next));
            selectAll();
            return true;
        }
        return TextField::keyPress(event);
    }
};

class TimerRing : public View
{
  public:
    void setFraction(double fraction) {
        m_fraction = std::clamp(fraction, 0.0, 1.0);
        requestPaint();
    }
    void setActive(bool active) {
        m_active = active;
        requestPaint();
    }
    bool acceptsPointer() const override { return false; }

  protected:
    void paint(Painter& painter) override {
        const double size = std::min(geometry().width, geometry().height);
        const double radius = size / 2 - 5;
        const PointF center{geometry().width / 2, geometry().height / 2};
        const RectF circle{center.x - radius, center.y - radius, radius * 2, radius * 2};
        Path background;
        background.arcTo(circle, 0, 360);
        painter.strokePath(background, Theme::current().text.withAlpha(0.10), 4);
        Path arc;
        arc.arcTo(circle, -90, -360 * m_fraction);
        painter.strokePath(arc, (m_active ? Color::rgb(0xFF9F0A) : Theme::current().text.withAlpha(0.3)), 4);
    }

  private:
    double m_fraction = 1;
    bool m_active = true;
};

class TimerCard : public View
{
  public:
    TimerCard(const TimerRuntime& timer, std::function<void()> toggle, std::function<void()> remove) {
        setName("timer-card");
        m_ring = addChild<TimerRing>();
        m_remaining = addChild<Label>();
        m_remaining->setFontSize(28);
        m_remaining->setWeight(300);
        if (!Theme::current().fixedFontFamily.empty())
            m_remaining->setFontFamily(Theme::current().fixedFontFamily);
        m_label = addChild<Label>(timer.label.empty() ? tr("Timer") : timer.label);
        m_label->setFontSize(12);
        m_label->setWeight(600);
        m_label->setColor(ColorRecipe{Theme::current().text.withAlpha(0.55)});
        m_sound = addChild<Label>(soundName(timer.sound));
        m_sound->setFontSize(11);
        m_sound->setColor(ColorRecipe{Theme::current().text.withAlpha(0.4)});
        m_toggle = addChild<GlyphButton>(timer.running ? "Ⅱ" : "▶", 28);
        m_toggle->onClicked = std::move(toggle);
        m_remove = addChild<GlyphButton>("×", 28);
        m_remove->onClicked = std::move(remove);
        setTracksHover(true);
        refresh(timer);
    }

    SizeF sizeHint() const override { return {560, 92}; }
    bool acceptsPointer() const override { return false; }

    void refresh(const TimerRuntime& timer) {
        const auto remaining = remainingOf(timer);
        m_remaining->setText(countdownTime(remaining));
        m_remaining->setColor(ColorRecipe{Theme::current().text.withAlpha(timer.running ? 1.0 : 0.4)});
        m_ring->setFraction(timer.total.count() > 0 ? double(remaining.count()) / double(timer.total.count()) : 0);
        m_ring->setActive(timer.running);
        m_toggle->setGlyph(timer.running ? "Ⅱ" : "▶");
    }

  protected:
    void layout() override {
        m_ring->setGeometry({14, 14, 64, 64});
        m_remaining->setGeometry({94, 14, 300, 38});
        m_label->setGeometry({94, 54, 260, 18});
        m_sound->setGeometry({94 + 270, 54, 150, 18});
        m_toggle->setGeometry({geometry().width - 78, 32, 28, 28});
        m_remove->setGeometry({geometry().width - 42, 32, 28, 28});
    }
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        painter.fillRoundedRect(localRect(), 14, theme.darkMode ? theme.secondBackground : Color::rgb(0xFFFFFF));
        painter.strokeRoundedRect(localRect().adjusted(0.5, 0.5, -0.5, -0.5), 14, theme.text.withAlpha(0.08), 1);
    }
    void hoverChanged() override { requestPaint(); }

  private:
    TimerRing* m_ring = nullptr;
    Label* m_remaining = nullptr;
    Label* m_label = nullptr;
    Label* m_sound = nullptr;
    GlyphButton* m_toggle = nullptr;
    GlyphButton* m_remove = nullptr;
};

class TimerPicker : public View
{
  public:
    TimerPicker() {
        static const char* units[] = {tr("hr"), tr("min"), tr("sec")};
        for (int i = 0; i < 3; ++i) {
            auto* label = addChild<Label>(units[i]);
            label->setFontSize(11);
            label->setWeight(600);
            label->setColor(ColorRecipe{Theme::current().text.withAlpha(0.45)});
            label->setTextAlignment(Label::TextAlignment::Center);
            m_units.push_back(label);
        }
        m_hours = makeField("timer-hours");
        m_minutes = makeField("timer-minutes");
        m_seconds = makeField("timer-seconds");
        m_colons.resize(2);
        for (int i = 0; i < 2; ++i) {
            auto* colon = addChild<Label>(":");
            colon->setFontSize(44);
            colon->setWeight(200);
            colon->setTextAlignment(Label::TextAlignment::Center);
            colon->setVerticallyCentered(true);
            m_colons[i] = colon;
        }
        m_hint = addChild<Label>(tr("Set a time"));
        m_hint->setFontSize(12);
        m_hint->setColor(ColorRecipe{Theme::current().text.withAlpha(0.45)});
        m_hint->setTextAlignment(Label::TextAlignment::Center);
        m_label = addChild<TextField>();
        m_label->setPlaceholder(tr("Timer"));
        m_label->setName("timer-label");
        m_label->setHorizontallyCentered(true);
        m_soundLabel = addChild<Label>(tr("When Timer Ends"));
        m_soundLabel->setFontSize(13);
        m_soundLabel->setVerticallyCentered(true);
        m_sound = addChild<ComboBox>(soundNames());
        m_sound->setName("timer-sound");
        m_sound->onActivated = [this](int index) { m_soundPath = soundPath(index); };
        m_back = addChild<GlyphButton>("‹", 30);
        m_back->setName("timers-back");
        m_back->onClicked = [this] {
            if (onBack)
                onBack();
        };
        m_back->setVisible(false);
        m_cancel = addChild<PillButton>(tr("Cancel"), gray(), Theme::current().text);
        m_cancel->setName("timer-cancel");
        m_cancel->onClicked = [this] {
            if (onCancel)
                onCancel();
        };
        m_start = addChild<PillButton>(tr("Start"), Color::rgb(0x30D158), Color::rgb(0xFFFFFF));
        m_start->setName("add-timer");
        m_start->onClicked = [this] { start(); };
        for (auto* field : {m_hours, m_minutes, m_seconds})
            field->onTextChanged = [this] { updateHint(); };
    }

    void setCanBack(bool canBack) { m_back->setVisible(canBack); }
    void setPreset(int hours, int minutes, int seconds) {
        m_hours->setText(hours ? std::to_string(hours) : std::string());
        m_minutes->setText(minutes ? std::to_string(minutes) : std::string());
        m_seconds->setText(seconds ? std::to_string(seconds) : std::string());
    }
    void focusHours() { m_hours->setFocus(); }

    std::function<void(int64_t, std::string, std::string)> onStart;
    std::function<void()> onCancel;
    std::function<void()> onBack;

    SizeF sizeHint() const override { return {620, 380}; }
    double heightForWidth(double) const override { return 380; }

  protected:
    void layout() override {
        const double width = geometry().width;
        const double group = 420;
        const double left = (width - group) / 2;
        const double fieldWidth = 120;
        const double gap = (group - fieldWidth * 3) / 2;
        const double top = std::max(20.0, (geometry().height - 300) / 2);
        TextField* fields[] = {m_hours, m_minutes, m_seconds};
        for (int i = 0; i < 3; ++i) {
            const double x = left + i * (fieldWidth + gap);
            m_units[i]->setGeometry({x, top, fieldWidth, 16});
            fields[i]->setGeometry({x, top + 24, fieldWidth, 84});
            if (i < 2)
                m_colons[i]->setGeometry({x + fieldWidth, top + 24, gap, 84});
        }
        m_hint->setGeometry({left, top + 116, group, 18});
        m_label->setGeometry({left, top + 150, group, 32});
        m_soundLabel->setGeometry({left, top + 198, 150, 30});
        m_sound->setGeometry({left + group - 220, top + 198, 220, 30});
        m_cancel->setGeometry({left + 180, top + 258, 104, 40});
        m_start->setGeometry({left + group - 104, top + 258, 104, 40});
        m_back->setGeometry({16, 16, 30, 30});
    }
    void paint(Painter& painter) override {
        const auto& theme = Theme::current();
        painter.fillRect(localRect(), theme.background);
        for (auto* field : {m_hours, m_minutes, m_seconds}) {
            if (!field->hasFocus())
                continue;
            const RectF rect = field->geometry();
            painter.fillRoundedRect(rect.adjusted(-10, -8, 10, 8), 16, theme.text.withAlpha(0.06));
        }
    }

  private:
    static Color gray() {
        const auto& theme = Theme::current();
        return theme.darkMode ? Color::rgb(0x3A3A3C) : Color::rgb(0xE6E6E8);
    }
    NumberField* makeField(const char* name) {
        auto* field = addChild<NumberField>();
        field->setName(name);
        field->setPlaceholder("0");
        field->setHorizontallyCentered(true);
        field->setFontSize(46);
        field->setFontWeight(200);
        field->setTextMargins(0, 0);
        field->setMaximumLength(2);
        field->setValidator([](const std::string& text) {
            return text.size() <= 2 &&
                   std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isdigit(c); });
        });
        return field;
    }
    void updateHint() {
        const int hours = m_hours->value();
        const int minutes = m_minutes->value();
        const int seconds = m_seconds->value();
        m_hint->setText(format(tr("{h} hours {m} minutes {s} seconds"),
                               {{"h", std::to_string(hours)},
                                {"m", std::to_string(minutes)},
                                {"s", std::to_string(seconds)}}));
        m_hint->setColor(ColorRecipe{Theme::current().text.withAlpha(0.45)});
    }
    void start() {
        const int hours = std::clamp(m_hours->value(), 0, 99);
        const int minutes = std::clamp(m_minutes->value(), 0, 59);
        const int seconds = std::clamp(m_seconds->value(), 0, 59);
        const int64_t total = int64_t(hours) * 3600 + minutes * 60 + seconds;
        if (total <= 0) {
            m_hint->setText(tr("Set a time"));
            m_hint->setColor(ColorRecipe{Color::rgb(0xFF5C6D)});
            return;
        }
        if (onStart)
            onStart(total, m_label->text(), m_soundPath);
        m_hours->setText({});
        m_minutes->setText({});
        m_seconds->setText({});
        m_label->setText({});
        updateHint();
        m_hours->setFocus();
    }

    NumberField* m_hours = nullptr;
    NumberField* m_minutes = nullptr;
    NumberField* m_seconds = nullptr;
    std::vector<Label*> m_units;
    std::vector<Label*> m_colons;
    Label* m_hint = nullptr;
    TextField* m_label = nullptr;
    Label* m_soundLabel = nullptr;
    ComboBox* m_sound = nullptr;
    std::string m_soundPath;
    GlyphButton* m_back = nullptr;
    PillButton* m_cancel = nullptr;
    PillButton* m_start = nullptr;
};

class TimersPage : public View
{
  public:
    TimersPage() {
        setName("page-timers");
        m_picker = addChild<TimerPicker>();
        m_picker->onStart = [this](int64_t seconds, std::string label, std::string sound) {
            startTimer(seconds, std::move(label), std::move(sound));
        };
        m_picker->onCancel = [this] {
            if (m_timers.empty()) {
                m_picker->setPreset(0, 0, 0);
                return;
            }
            showList();
        };
        m_picker->onBack = [this] {
            if (!m_timers.empty())
                showList();
        };
        m_scroll = addChild<ScrollView>();
        m_scroll->setScrollDirections(false, true);
        auto column = std::make_unique<Column>();
        column->setSpacing(12);
        column->setMargins({24, 24, 24, 24});
        m_list = column.get();
        m_scroll->setContentView(std::move(column));
        showPicker();
    }

    void refresh() {
        bool finished = false;
        for (auto& [id, timer] : m_timers) {
            (void)id;
            if (timer.running && remainingOf(timer).count() == 0) {
                timer.running = false;
                notify(timer.label.empty() ? tr("Timer") : timer.label, tr("Timer"), timer.sound);
                finished = true;
            }
        }
        if (finished) {
            for (auto it = m_timers.begin(); it != m_timers.end();) {
                if (remainingOf(it->second).count() == 0)
                    it = m_timers.erase(it);
                else
                    ++it;
            }
            if (m_timers.empty())
                showPicker();
            else
                rebuild();
        }
        for (auto* card : m_cards) {
            auto found = m_timers.find(m_cardIds[card]);
            if (found != m_timers.end())
                card->refresh(found->second);
        }
    }

    void onShown() { refresh(); }

    void showAddMenu(View* anchor) {
        m_addMenu = std::make_unique<Menu>();
        m_addMenu->addItem(tr("Custom Timer"), [this] {
            showPicker();
            m_picker->setPreset(0, 0, 0);
            m_picker->focusHours();
        });
        m_addMenu->addSeparator();
        const int presets[] = {1, 5, 10, 15, 30, 60};
        for (const int minutes : presets) {
            const std::string label =
                format(tr("{n} minute(s)"), {{"n", std::to_string(minutes)}});
            m_addMenu->addItem(label, [this, minutes] { startTimer(int64_t(minutes) * 60, {}, {}); });
        }
        m_addMenu->popupFor(anchor, 6);
    }

  protected:
    void layout() override {
        m_picker->setGeometry(localRect());
        m_scroll->setGeometry(localRect());
    }
    void paint(Painter& painter) override {
        painter.fillRect(localRect(), Theme::current().background);
    }

  private:
    void showPicker() {
        m_listMode = false;
        m_picker->setVisible(true);
        m_scroll->setVisible(false);
        m_picker->setCanBack(!m_timers.empty());
        requestLayout();
    }
    void showList() {
        m_listMode = true;
        m_picker->setVisible(false);
        m_scroll->setVisible(true);
        requestLayout();
    }
    void startTimer(int64_t seconds, std::string label, std::string sound) {
        TimerRuntime timer;
        timer.id = ++m_nextId;
        timer.label = label.empty() ? tr("Timer") : std::move(label);
        timer.sound = std::move(sound);
        timer.started = std::chrono::steady_clock::now();
        timer.total = std::chrono::seconds(seconds);
        timer.remaining = timer.total;
        timer.running = true;
        m_timers[timer.id] = timer;
        showList();
        rebuild();
    }
    void rebuild() {
        clearChildren(m_list);
        m_cards.clear();
        m_cardIds.clear();
        for (auto& [id, timer] : m_timers) {
            auto* card =
                m_list->addChild<TimerCard>(timer, [this, id] { toggleTimer(id); }, [this, id] { removeTimer(id); });
            card->setLayoutHints({true, false, 1, Alignment::Default, -1, 92});
            m_cards.push_back(card);
            m_cardIds[card] = id;
        }
        m_list->requestLayout();
    }
    void toggleTimer(int64_t id) {
        auto found = m_timers.find(id);
        if (found == m_timers.end())
            return;
        auto& timer = found->second;
        if (timer.running) {
            timer.remaining = remainingOf(timer);
            timer.running = false;
        } else {
            timer.started = std::chrono::steady_clock::now();
            timer.running = true;
        }
        EventLoop::current()->post([this] { rebuild(); });
    }
    void removeTimer(int64_t id) {
        m_timers.erase(id);
        EventLoop::current()->post([this] {
            if (m_timers.empty())
                showPicker();
            else
                rebuild();
        });
    }

    TimerPicker* m_picker = nullptr;
    ScrollView* m_scroll = nullptr;
    Column* m_list = nullptr;
    std::vector<TimerCard*> m_cards;
    std::map<TimerCard*, int64_t> m_cardIds;
    std::map<int64_t, TimerRuntime> m_timers;
    std::unique_ptr<Menu> m_addMenu;
    int64_t m_nextId = 0;
    bool m_listMode = false;
};

// ---- window shell --------------------------------------------------------

class ClockRoot;

class ClockHeader : public View
{
  public:
    ClockHeader() {
        m_local = addChild<GlyphButton>("⋯", 30);
        m_local->setName("local-menu");
        m_local->onClicked = [this] {
            if (onLocal)
                onLocal();
        };
        m_tabs = addChild<TabBar>(std::vector<std::string>{tr("World Clock"), tr("Alarms"), tr("Stopwatch"),
                                                           tr("Timers")});
        m_tabs->setName("clock-tabs");
        m_tabs->setContentHeight(32);
        m_tabs->setFontSize(13);
        m_add = addChild<GlyphButton>("+", 30);
        m_add->setName("page-add");
        m_add->onClicked = [this] {
            if (onAdd)
                onAdd(m_add);
        };
    }

    TabBar* tabs() const { return m_tabs; }
    GlyphButton* addButton() const { return m_add; }
    GlyphButton* localButton() const { return m_local; }

    void setLocalVisible(bool visible) { m_local->setVisible(visible); }
    void setAddVisible(bool visible) { m_add->setVisible(visible); }

    std::function<void()> onLocal;
    std::function<void(View*)> onAdd;
    std::function<void()> onHoverChanged;

  protected:
    void layout() override {
        const double centreY = std::floor(geometry().height / 2);
        m_local->setGeometry({10, centreY - 15, 30, 30});
        const double fullWidth = parent() ? parent()->geometry().width : geometry().width;
        const double width = std::min(430.0, std::max(300.0, geometry().width - 200));
        const double centred = std::clamp((fullWidth - width) / 2, 56.0, geometry().width - width - 48);
        m_tabs->setGeometry({centred, centreY - 17, width, 34});
        m_add->setGeometry({geometry().width - 42, centreY - 15, 30, 30});
    }
    void hoverChanged() override {
        requestPaint();
        if (onHoverChanged)
            onHoverChanged();
    }

  private:
    GlyphButton* m_local = nullptr;
    TabBar* m_tabs = nullptr;
    GlyphButton* m_add = nullptr;
};

class ClockRoot : public View
{
  public:
    ClockRoot(Store& store, GlobalMenu* menu) : m_store(store), m_menu(menu) {
        m_header = addChild<WindowHeader>(kHeaderHeight);
        m_header->setName("window-header");
        m_content = m_header->setContent<ClockHeader>();
        m_header->setMinimizeVisible(true);
        m_header->setMaximizeVisible(true);
        m_header->setButtonsCentered(true);
        m_host = addChild<View>();
        m_world = m_host->addChild<WorldPage>(m_store);
        m_alarms = m_host->addChild<AlarmsPage>(m_store);
        m_stopwatch = m_host->addChild<StopwatchPage>();
        m_timers = m_host->addChild<TimersPage>();
        m_pages = {{"world", m_world}, {"alarms", m_alarms}, {"stopwatch", m_stopwatch}, {"timers", m_timers}};
        for (const auto& [id, page] : m_pages) {
            (void)id;
            page->setVisible(false);
        }
        m_content->tabs()->onCurrentChanged = [this](int index) {
            const char* ids[] = {"world", "alarms", "stopwatch", "timers"};
            if (index >= 0 && index < 4)
                openPage(ids[index]);
        };
        m_content->onAdd = [this](View* anchor) { triggerAdd(anchor); };
        m_content->onLocal = [this] { showLocalMenu(); };
        if (m_menu) {
            m_content->setLocalVisible(!m_menu->available());
            m_menuSubscription = m_menu->availabilityChanged.connect([this](bool available) {
                m_content->setLocalVisible(!available);
                m_content->requestLayout();
            });
        } else {
            m_content->setLocalVisible(true);
        }
        buildLocalMenu();
        m_current = "world";
        m_world->setVisible(true);
        m_content->tabs()->setCurrentIndex(0);
        m_world->onShown();
        auto& loop = Application::instance()->loop();
        m_tick = loop.startTimer(std::chrono::milliseconds(33), true, [this] { refresh(); });
    }

    ~ClockRoot() override {
        Application::instance()->loop().stopTimer(m_tick);
        m_menuSubscription.reset();
    }

    void openPage(const std::string& id) {
        auto found = m_pages.find(id);
        if (found == m_pages.end())
            return;
        if (m_current == id) {
            showPage(found->second);
            return;
        }
        m_current = id;
        for (const auto& [pageId, page] : m_pages)
            page->setVisible(pageId == id);
        static const char* ids[] = {"world", "alarms", "stopwatch", "timers"};
        for (int i = 0; i < 4; ++i) {
            if (id == ids[i])
                m_content->tabs()->setCurrentIndex(i);
        }
        m_content->setAddVisible(id != "stopwatch");
        m_content->requestLayout();
        showPage(found->second);
        animateIn(found->second);
        refreshMenuChecks();
    }

    void setAnalog(bool analog) {
        m_stopwatch->setAnalog(analog);
        refreshMenuChecks();
        if (m_current != "stopwatch")
            openPage("stopwatch");
    }

    bool analog() const { return m_stopwatch->analog(); }

    int pageIndex() const {
        const std::string ids[] = {"world", "alarms", "stopwatch", "timers"};
        for (int i = 0; i < 4; ++i) {
            if (m_current == ids[i])
                return i;
        }
        return 0;
    }

  protected:
    void layout() override {
        m_header->setGeometry({0, 0, geometry().width, kHeaderHeight});
        m_host->setGeometry({0, kHeaderHeight, geometry().width, std::max(0.0, geometry().height - kHeaderHeight)});
        for (const auto& [id, page] : m_pages) {
            (void)id;
            page->setGeometry(m_host->localRect());
        }
        if (Window* surface = window())
            surface->setBackgroundBlur({0, 0, geometry().width, geometry().height}, Theme::current().windowRadius);
    }
    void paint(Painter& painter) override {
        painter.fillRect({0, kHeaderHeight, geometry().width, geometry().height - kHeaderHeight},
                         Theme::current().background);
    }

  private:
    void showPage(View* page) {
        if (page == m_world)
            m_world->onShown();
        else if (page == m_alarms)
            m_alarms->onShown();
        else if (page == m_stopwatch)
            m_stopwatch->refresh();
        else if (page == m_timers)
            m_timers->onShown();
    }
    void refresh() {
        m_timers->refresh();
        if (m_current == "world")
            m_world->refresh();
        else if (m_current == "stopwatch")
            m_stopwatch->refresh();
    }
    void triggerAdd(View* anchor) {
        if (m_current == "world")
            m_world->addCity();
        else if (m_current == "alarms")
            m_alarms->addAlarm();
        else if (m_current == "timers")
            m_timers->showAddMenu(anchor);
    }
    void animateIn(View* page) {
        if (!animationsEnabled() || !window())
            return;
        page->setOpacity(0);
        page->setTransform({{0, 10}, 1});
        m_fade = std::make_unique<Animation>(window());
        m_fade->setDuration(std::chrono::milliseconds(180));
        m_fade->setEasing(Animation::Easing::OutCubic);
        m_fade->onUpdate = [page](double value) {
            page->setOpacity(value);
            page->setTransform({{0, 10 * (1 - value)}, 1});
        };
        m_fade->onFinished = [page] {
            page->setOpacity(1);
            page->setTransform({});
        };
        m_fade->start();
    }
    void buildLocalMenu() {
        m_localMenu = std::make_unique<Menu>();
        m_localMenu->addItem(tr("World Clock"), [this] { openPage("world"); });
        m_localMenu->addItem(tr("Alarms"), [this] { openPage("alarms"); });
        m_localMenu->addItem(tr("Stopwatch"), [this] { openPage("stopwatch"); });
        m_localMenu->addItem(tr("Timers"), [this] { openPage("timers"); });
        m_localMenu->addSeparator();
        m_localDigital = m_localMenu->addItem(tr("Digital Stopwatch"), [this] { setAnalog(false); });
        m_localAnalog = m_localMenu->addItem(tr("Analog Stopwatch"), [this] { setAnalog(true); });
        m_localMenu->addSeparator();
        m_localMenu->addItem(tr("About Clock"), [this] { openAbout(); });
        m_localMenu->addItem(tr("Quit"), [] { Application::instance()->quit(); });
        refreshMenuChecks();
    }
    void refreshMenuChecks() {
        if (!m_localMenu)
            return;
        m_localMenu->setItemChecked(m_localDigital, !m_stopwatch->analog());
        m_localMenu->setItemChecked(m_localAnalog, m_stopwatch->analog());
    }
    void showLocalMenu() {
        refreshMenuChecks();
        if (m_localMenu)
            m_localMenu->popupFor(m_content->localButton(), 6);
    }
    void openAbout() {
        if (onAbout)
            onAbout();
    }

  public:
    std::function<void()> onAbout;

  private:
    Store& m_store;
    GlobalMenu* m_menu = nullptr;
    Lingmo::base::Subscription m_menuSubscription;
    WindowHeader* m_header = nullptr;
    ClockHeader* m_content = nullptr;
    View* m_host = nullptr;
    WorldPage* m_world = nullptr;
    AlarmsPage* m_alarms = nullptr;
    StopwatchPage* m_stopwatch = nullptr;
    TimersPage* m_timers = nullptr;
    std::map<std::string, View*> m_pages;
    std::string m_current;
    std::unique_ptr<Menu> m_localMenu;
    std::unique_ptr<Animation> m_fade;
    size_t m_localDigital = 0;
    size_t m_localAnalog = 0;
    int m_tick = 0;
};

} // namespace
} // namespace Clock

namespace Clock {
ClockWindow::ClockWindow(std::string storePath, Lingmo::base::dbus::Connection* menuBus)
    : m_store(std::move(storePath)), m_window() {
    m_window.setTitle(tr("Clock"));
    m_window.setRestoresSize("clock");
    m_window.setMinimumSize({860, 560});
    m_window.resize({1100, 760});
    m_about = std::make_unique<AboutDialog>(&m_window);
    m_about->setName(tr("Clock"));
    m_about->setIconSource("lingmo-clock");
    m_about->setDescription(tr("World clock, alarms, stopwatch and timers."));
    auto* bus = menuBus ? menuBus : Application::instance()->sessionBus();
    m_menu = std::make_unique<GlobalMenu>(bus, [this](int32_t id) {
        if (id == 2) {
            Application::instance()->quit();
            return;
        }
        if (id == 11) {
            showAbout();
            return;
        }
        auto* root = dynamic_cast<ClockRoot*>(m_root);
        if (!root)
            return;
        if (id == 4)
            root->openPage("world");
        else if (id == 5)
            root->openPage("alarms");
        else if (id == 6)
            root->openPage("stopwatch");
        else if (id == 7)
            root->openPage("timers");
        else if (id == 9)
            root->setAnalog(false);
        else if (id == 10)
            root->setAnalog(true);
    });
    auto* root = new ClockRoot(m_store, m_menu.get());
    root->onAbout = [this] { showAbout(); };
    m_root = root;
    const auto& theme = Theme::current();
    const bool glass = m_window.backgroundGlassAvailable();
    m_window.setBackgroundColor(glass ? Color{0, 0, 0, 0} : theme.background);
    if (glass) {
        m_window.setBackgroundGlass(popupGlass(theme.darkMode));
        m_window.setBackgroundBlur({0, 0, 1100, 760}, theme.windowRadius);
    } else {
        m_window.setBackgroundGlass(std::nullopt);
        m_window.setBackgroundBlur({}, 0);
    }
    m_window.setContentView(std::unique_ptr<View>(root));
    static const char* pages[] = {"world", "alarms", "stopwatch", "timers"};
    for (int i = 0; i < 4; ++i) {
        m_window.addShortcut(Lingmo::ui::ControlModifier, uint32_t('1' + i),
                             [this, page = std::string(pages[i])] { openPage(page); });
    }
    m_window.addShortcut(Lingmo::ui::ControlModifier, uint32_t('q'), [] { Application::instance()->quit(); });
}

ClockWindow::~ClockWindow() = default;

void ClockWindow::showAbout() {
    m_about->show();
}

void ClockWindow::show() {
    m_window.show();
}

void ClockWindow::openPage(const std::string& id) {
    if (auto* root = dynamic_cast<ClockRoot*>(m_root))
        root->openPage(id);
}

void ClockWindow::setAnalogStopwatch(bool analog) {
    if (auto* root = dynamic_cast<ClockRoot*>(m_root))
        root->setAnalog(analog);
}

} // namespace Clock
