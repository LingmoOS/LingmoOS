// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <chrono>
#include <ctime>
#include <memory>
#include <string>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/paths.h"
#include "base/settings.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/hero.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/rowcombobox.h"
#include "widgets/rowicon.h"
#include "widgets/sections.h"
#include "widgets/standardbutton.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace Lingmo::ui;
using Lingmo::i18n::tr;

namespace settings {

namespace {

// The desktop's widgets live in the file manager's desktop window; this asks
// its D-Bus service to open the gallery there.
void openWidgetGallery()
{
    dbus::Proxy(dbus::Connection::session(), "org.lingmo.FileManager", "/FileManager",
                "org.lingmo.FileManager")
            .send("EditWidgets");
}

void saveWeatherCity(const std::string& city)
{
    base::Settings settings(base::paths::lingmoConfig("filemanager"));
    if (city.empty())
        settings.remove("Weather/City");
    else
        settings.setValue("Weather/City", city);
    settings.sync();
    dbus::Proxy(dbus::Connection::session(), "org.lingmo.FileManager", "/FileManager",
                "org.lingmo.FileManager")
            .send("RefreshWidgets");
}

// A small desktop with the weather, clock and calendar widgets, painted in
// the theme's flat surfaces; hidden desktop widgets fade back.
class WidgetPreview : public View
{
public:
    void setState(bool visible, int colorStyle)
    {
        if (m_visible == visible && m_style == colorStyle)
            return;
        m_visible = visible;
        m_style = colorStyle;
        requestPaint();
    }

    SizeF sizeHint() const override { return {200, 112}; }

protected:
    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const double radius = 12;
        const Color ink = theme.text;

        painter.fillRoundedRect(bounds, radius, theme.alternateBackground, themeCorners());
        painter.strokeRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5,
                                  theme.text.withAlpha(theme.darkMode ? 0.22 : 0.12),
                                  painter.borderWidth(1), themeCorners());

        const Color cardSurface = theme.background;
        const Color accent = m_style == 1 ? ink.withAlpha(0.5) : theme.highlight;
        const double opacity = m_visible ? 1.0 : 0.38;
        painter.multiplyOpacity(opacity);
        painter.save();
        painter.clipRoundedRect(bounds, radius, themeCorners());

        // Weather card: three lines standing for the city, temperature and
        // condition, with the accent mark on the left.
        const RectF weather{bounds.x + 12, bounds.y + 12, 86, 44};
        painter.fillRoundedRect(weather, 9, cardSurface, themeCorners());
        painter.strokeRoundedRect(weather.adjusted(0.5, 0.5, -0.5, -0.5), 8.5,
                                  ink.withAlpha(theme.darkMode ? 0.18 : 0.10), painter.borderWidth(1), themeCorners());
        painter.fillRoundedRect({weather.x + 10, weather.y + 11, 14, 14}, 4, accent.withAlpha(0.85));
        painter.fillRoundedRect({weather.x + 32, weather.y + 12, 34, 4}, 2, ink.withAlpha(0.72));
        painter.fillRoundedRect({weather.x + 32, weather.y + 21, 22, 3}, 1.5, ink.withAlpha(0.38));
        painter.fillRoundedRect({weather.x + 12, weather.y + 32, 44, 3}, 1.5, ink.withAlpha(0.26));

        // Clock widget: an analog face at the real local time.
        const RectF clockCard{bounds.x + bounds.width - 12 - 62, bounds.y + 12, 62, 62};
        painter.fillRoundedRect(clockCard, 9, cardSurface, themeCorners());
        painter.strokeRoundedRect(clockCard.adjusted(0.5, 0.5, -0.5, -0.5), 8.5,
                                  ink.withAlpha(theme.darkMode ? 0.18 : 0.10), painter.borderWidth(1), themeCorners());
        const PointF centre{clockCard.x + clockCard.width / 2, clockCard.y + clockCard.height / 2};
        const double faceR = 21;
        painter.drawRoundedRect({centre.x - faceR, centre.y - faceR, faceR * 2, faceR * 2},
                                {faceR, 0, Corners::Circular}, Color {0, 0, 0, 0},
                                painter.borderWidth(1), ink.withAlpha(0.18));
        const auto nowPoint = std::chrono::system_clock::now();
        const std::time_t now = std::chrono::system_clock::to_time_t(nowPoint);
        const double fraction = std::chrono::duration<double>(nowPoint.time_since_epoch()).count()
                - static_cast<double>(now);
        std::tm tm{};
        localtime_r(&now, &tm);
        const double seconds = tm.tm_hour * 3600.0 + tm.tm_min * 60.0 + tm.tm_sec + fraction;
        // Same face as the clock widget and the Date & Time page, scaled down.
        const double unit = faceR / 50.0;
        for (int i = 0; i < 60; ++i) {
            const double angle = i * M_PI / 30;
            const bool hour = i % 5 == 0;
            const double inner = faceR * (hour ? 0.80 : 0.87);
            painter.drawLine({centre.x + std::sin(angle) * inner, centre.y - std::cos(angle) * inner},
                             {centre.x + std::sin(angle) * faceR * 0.96, centre.y - std::cos(angle) * faceR * 0.96},
                             ink.withAlpha(hour ? 0.62 : 0.28), (hour ? 2.0 : 1.0) * unit);
        }
        const auto hand = [&](double degrees, double length, double width, Color color) {
            const double angle = (degrees - 90.0) * M_PI / 180.0;
            painter.drawLine(centre, {centre.x + std::cos(angle) * faceR * length,
                                      centre.y + std::sin(angle) * faceR * length},
                             color, width * unit);
        };
        hand(std::fmod(seconds, 43200.0) / 3600.0 * 30.0, 0.45, 4.5, ink);
        hand(std::fmod(seconds, 3600.0) / 60.0 * 6.0, 0.68, 3.0, ink);
        hand(std::fmod(seconds, 60.0) * 6.0, 0.82, 1.4, accent);
        painter.fillEllipse({centre.x - 4 * unit, centre.y - 4 * unit, 8 * unit, 8 * unit}, accent);
        painter.fillEllipse({centre.x - 1.6 * unit, centre.y - 1.6 * unit, 3.2 * unit, 3.2 * unit}, cardSurface);

        // A wide calendar/notes card along the bottom.
        const RectF notes{bounds.x + 12, bounds.y + bounds.height - 12 - 30, bounds.width - 24, 30};
        painter.fillRoundedRect(notes, 9, cardSurface, themeCorners());
        painter.strokeRoundedRect(notes.adjusted(0.5, 0.5, -0.5, -0.5), 8.5,
                                  ink.withAlpha(theme.darkMode ? 0.18 : 0.10), painter.borderWidth(1), themeCorners());
        painter.fillRoundedRect({notes.x + 10, notes.y + 9, 4, 12}, 2, accent);
        painter.fillRoundedRect({notes.x + 20, notes.y + 9, 52, 4}, 2, ink.withAlpha(0.70));
        painter.fillRoundedRect({notes.x + 20, notes.y + 17, 34, 3}, 1.5, ink.withAlpha(0.36));
        for (int i = 0; i < 4; ++i)
            painter.fillRoundedRect({notes.right() - 16 - i * 9, notes.y + 11, 4, 8}, 2,
                                    ink.withAlpha(i == 0 ? 0.30 : 0.14));
        painter.restore();
    }

private:
    bool m_visible = true;
    int m_style = 0;
};

class DesktopWidgetsPage : public Page
{
public:
    explicit DesktopWidgetsPage(SettingsWindow& window)
        : Page(window, tr("Desktop Widgets"))
    {
        buildHero();

        Section* appearance = content()->addChild<Section>(tr("Widget appearance"));
        Card* appearanceCard = appearance->addChild<Card>(Card::Style::List);
        base::Settings config(base::paths::lingmoConfig("filemanager"));
        auto* visible = appearanceCard->addChild<SwitchRow>(tr("Show widgets on desktop"));
        visible->setName("desktopwidgets:visible");
        visible->setLeading<RowIcon>("appearance.svg", accent::blue);
        visible->setChecked(config.boolValue("DesktopWidgets/visible", true));
        visible->onToggled = [this](bool value) {
            base::Settings config(base::paths::lingmoConfig("filemanager"));
            config.setValue("DesktopWidgets/visible", value);
            config.sync();
            dbus::Proxy(dbus::Connection::session(), "org.lingmo.FileManager", "/FileManager",
                        "org.lingmo.FileManager").send("RefreshWidgets");
            updateHero();
        };
        auto* inCenter = appearanceCard->addChild<SwitchRow>(tr("Show widgets in Notification Center"));
        inCenter->setLeading<RowIcon>("notifications.svg", accent::purple);
        inCenter->setChecked(config.boolValue("NotificationWidgets/visible", true));
        inCenter->onToggled = [this](bool value) {
            base::Settings config(base::paths::lingmoConfig("filemanager"));
            config.setValue("NotificationWidgets/visible", value);
            config.sync();
            updateHero();
        };
        auto* styleRow = appearanceCard->addChild<ListRow>(tr("Widget color style"));
        styleRow->setInteractive(false);
        styleRow->setLeading<RowIcon>("appearance.svg", accent::green);
        auto* style = styleRow->addContent<RowComboBox>(
                std::vector<std::string>{tr("Automatic"), tr("Monochrome"), tr("Full Color")});
        style->setName("desktopwidgets:color-style");
        style->setCurrentIndex(std::clamp(int(config.intValue("DesktopWidgets/colorMode", 0)), 0, 2));
        style->onActivated = [this](int value) {
            base::Settings config(base::paths::lingmoConfig("filemanager"));
            config.setValue("DesktopWidgets/colorMode", value);
            config.sync();
            dbus::Proxy(dbus::Connection::session(), "org.lingmo.FileManager", "/FileManager",
                        "org.lingmo.FileManager").send("RefreshWidgets");
            updateHero();
        };
        appearance->addChild<Footnote>(
                tr("Automatic uses monochrome when another window is active. Editing widgets restores color. "
                   "Hidden widgets keep their layout and content."));

        Section* weatherSection = content()->addChild<Section>(tr("Weather"));
        Card* weather = weatherSection->addChild<Card>(Card::Style::List);
        ListRow* cityRow = weather->addChild<ListRow>(tr("Weather city"));
        cityRow->setLeading<RowIcon>("display.svg", accent::orange);
        cityRow->setHighlightOnPress(false);
        TextField* city = cityRow->addContent<TextField>();
        city->setName("desktopwidgets:weather-city");
        city->setPlaceholder(tr("City name"));
        city->setText(base::Settings(base::paths::lingmoConfig("filemanager")).stringValue("Weather/City"));
        city->onEditingFinished = [this, city] {
            saveWeatherCity(city->text());
            updateHero();
        };
        city->onAccepted = [this, city] {
            saveWeatherCity(city->text());
            updateHero();
        };

        // Icons section: new icon position
        const int currentCorner = int(
                base::Settings(base::paths::lingmoConfig("filemanager")).intValue("Desktop/iconCorner", 0));
        Section* iconsSection = content()->addChild<Section>(tr("Icons"));
        Card* iconsCard = iconsSection->addChild<Card>(Card::Style::List);
        ListRow* cornerRow = iconsCard->addChild<ListRow>(tr("New icon position"));
        cornerRow->setLeading<RowIcon>("appearance.svg", accent::grey);
        cornerRow->setHighlightOnPress(false);
        cornerRow->setInteractive(false);
        RowComboBox* cornerCombo = cornerRow->addContent<RowComboBox>(
                std::vector<std::string>{tr("Top Right"), tr("Top Left"), tr("Bottom Left"), tr("Bottom Right")});
        cornerCombo->setCurrentIndex(currentCorner);
        cornerCombo->onActivated = [](int index) {
            dbus::Proxy(dbus::Connection::session(), "org.lingmo.FileManager", "/FileManager",
                        "org.lingmo.FileManager")
                    .send("SetIconCorner", int32_t(index));
        };

        StandardButton* edit = content()->addChild<StandardButton>(tr("Edit Widgets…"));
        edit->setName("desktopwidgets:edit");
        edit->onClicked = [] { openWidgetGallery(); };

        auto* editCenter = content()->addChild<StandardButton>(tr("Edit Notification Widgets…"));
        editCenter->onClicked = [] {
            dbus::Proxy(dbus::Connection::session(), "org.lingmo.FileManager", "/FileManager",
                        "org.lingmo.FileManager").send("EditNotificationWidgets");
        };
        content()->addChild<Footnote>(
                tr("Notification Center has its own widget layout. Changes appear the next time it opens."));

        content()->addChild<Footnote>(
                tr("The weather card looks the city up with Open-Meteo. A widget's place is saved for the "
                   "display it is on; right-click a card to remove it or change its size."));
        updateHero();
    }

private:
    void buildHero()
    {
        m_hero = content()->addChild<HeroCard>();
        m_hero->setName("desktopwidgets:hero");

        RowLayout* row = m_hero->addChild<RowLayout>();
        row->setSpacing(metrics::l);
        row->setLayoutHints({.fillWidth = true});

        m_preview = row->addChild<WidgetPreview>();
        m_preview->setName("desktopwidgets:preview");
        m_preview->setLayoutHints({.verticalAlignment = Alignment::Center});

        ColumnLayout* text = row->addChild<ColumnLayout>();
        text->setSpacing(metrics::xs);
        text->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});

        Label* eyebrow = text->addChild<Label>(tr("Desktop"));
        eyebrow->setFontSize(metrics::points(9));
        eyebrow->setColor(ColorId::DisabledText);
        eyebrow->setLayoutHints({.fillWidth = true});

        Label* title = text->addChild<Label>(tr("Desktop Widgets"));
        title->setName("desktopwidgets:hero-title");
        title->setFontSize(metrics::points(15));
        title->setWeight(700);
        title->setLayoutHints({.fillWidth = true});

        Label* subtitle = text->addChild<Label>(
                tr("Choose from twelve widgets, select a size, and place them on your desktop or in Notification Center."));
        subtitle->setName("desktopwidgets:hero-subtitle");
        subtitle->setFontSize(metrics::points(9));
        subtitle->setColor(ColorId::DisabledText);
        subtitle->setWrap(true);
        subtitle->setMaximumLineCount(2);
        subtitle->setLayoutHints({.fillWidth = true});

        RowLayout* chips = text->addChild<RowLayout>();
        chips->setSpacing(metrics::s);
        chips->setLayoutHints({.fillWidth = true, .margins = {0, metrics::xs, 0, 0}});
        m_visibleChip = chips->addChild<HeroChip>();
        m_visibleChip->setName("desktopwidgets:chip-visible");
        m_centerChip = chips->addChild<HeroChip>();
        m_centerChip->setName("desktopwidgets:chip-center");
        m_centerChip->setTone(accent::purple);
        m_styleChip = chips->addChild<HeroChip>();
        m_styleChip->setName("desktopwidgets:chip-style");
        m_styleChip->setTone(accent::green);
        m_cityChip = chips->addChild<HeroChip>();
        m_cityChip->setName("desktopwidgets:chip-city");
        m_cityChip->setTone(accent::orange);
    }

    void updateHero()
    {
        base::Settings config(base::paths::lingmoConfig("filemanager"));
        const bool visible = config.boolValue("DesktopWidgets/visible", true);
        const bool inCenter = config.boolValue("NotificationWidgets/visible", true);
        const int style = std::clamp(int(config.intValue("DesktopWidgets/colorMode", 0)), 0, 2);
        m_preview->setState(visible, style);
        m_visibleChip->setText(visible ? tr("Shown on desktop") : tr("Hidden on desktop"));
        m_visibleChip->setTone(visible ? accent::blue : Theme::current().disabledText.lighter(1.6));
        m_centerChip->setText(inCenter ? tr("In Notification Center") : tr("Not in Notification Center"));
        m_styleChip->setText(style == 0 ? tr("Automatic") : style == 1 ? tr("Monochrome") : tr("Full Color"));
        const std::string city = config.stringValue("Weather/City");
        m_cityChip->setVisible(!city.empty());
        m_cityChip->setText(city);
    }

    HeroCard* m_hero = nullptr;
    WidgetPreview* m_preview = nullptr;
    HeroChip* m_visibleChip = nullptr;
    HeroChip* m_centerChip = nullptr;
    HeroChip* m_styleChip = nullptr;
    HeroChip* m_cityChip = nullptr;
};

} // namespace

static const PageRegistration registration("desktopwidgets", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<DesktopWidgetsPage>(window);
});

} // namespace settings
