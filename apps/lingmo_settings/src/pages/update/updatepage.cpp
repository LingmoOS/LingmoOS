// SPDX-FileCopyrightText: 2026 Lingmo OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/process.h"
#include "base/signal.h"
#include "lingmo/update/update_status.h"
#include "ui/button.h"
#include "ui/color_provider.h"
#include "ui/keys.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/cell_layout.h"
#include "ui/painter.h"
#include "ui/progress_bar.h"
#include "ui/text_markup.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/picture.h"
#include "widgets/rowicon.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace Lingmo;
using namespace Lingmo::ui;
using Lingmo::i18n::tr;
using Lingmo::i18n::format;

namespace settings {

namespace {

constexpr Color kUpdateBlue = Color::rgb(0x0067FF);
constexpr Color kUpdateGreen = Color::rgb(0x34C759);
constexpr Color kUpdateRed = Color::rgb(0xFF3B30);
constexpr Color kUpdateOrange = Color::rgb(0xFF9500);
constexpr Color kUpdateGray = Color::rgb(0x8E8E93);

std::string updateGlyph() { return dataPath("images/sidebar/dark/update.svg"); }
std::string checkGlyph() { return updateGlyph(); }
std::string closeGlyph() { return updateGlyph(); }
std::string packagesGlyph() { return updateGlyph(); }

std::string channelName(update::Channel channel)
{
    switch (channel) {
    case update::Channel::Beta:
        return tr("Beta");
    case update::Channel::Nightly:
        return tr("Nightly");
    case update::Channel::Stable:
    default:
        return tr("Stable");
    }
}

std::string channelDescription(update::Channel channel)
{
    switch (channel) {
    case update::Channel::Beta:
        return tr("Early access builds");
    case update::Channel::Nightly:
        return tr("Development builds");
    case update::Channel::Stable:
    default:
        return tr("Tested releases");
    }
}

std::string scheduleName(const update::UpdateStatus& status)
{
    if (!status.autoCheck())
        return tr("Off");
    if (status.checkMode() == 1) {
        char time[6];
        std::snprintf(time, sizeof(time), "%02d:%02d", status.checkHour(), status.checkMinute());
        return format(tr("Daily at {time}"), {{"time", time}});
    }
    switch (status.checkInterval()) {
    case 60:
        return tr("Every hour");
    case 180:
        return tr("Every 3 hours");
    case 360:
        return tr("Every 6 hours");
    case 720:
        return tr("Every 12 hours");
    case 1440:
        return tr("Daily");
    default:
        return format(tr("Every {minutes} minutes"),
                      {{"minutes", std::to_string(status.checkInterval())}});
    }
}

// Accent-coloured text action used for secondary update operations.
class LinkLabel : public View
{
public:
    explicit LinkLabel(std::string text)
    {
        m_label = addChild<Label>(std::move(text));
        m_label->setFontSize(metrics::points(8));
        m_label->setWeight(500);
    }

    SizeF sizeHint() const override { return m_label->sizeHint(); }
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }
    CursorShape cursorShape() const override { return CursorShape::Pointer; }

    std::function<void()> onClicked;

protected:
    void layout() override
    {
        m_label->setColor(isEnabled() ? Theme::current().highlight
                                      : Theme::current().disabledText);
        m_label->setGeometry(localRect());
    }

    void pointerPress(const PointerEvent& event) override
    {
        if (isEnabled() && event.button == MouseButton::Left)
            m_pressed = true;
    }

    void pointerRelease(const PointerEvent& event) override
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        if (isEnabled() && event.button == MouseButton::Left
            && localRect().contains(event.position) && onClicked)
            onClicked();
    }

    bool keyPress(const KeyEvent& event) override
    {
        if (!isEnabled())
            return false;
        if (event.key == key::Space || event.key == key::Return || event.key == key::KeypadEnter) {
            if (onClicked)
                onClicked();
            return true;
        }
        return false;
    }

private:
    Label* m_label;
    bool m_pressed = false;
};

class SecondaryLabel : public Label
{
public:
    using Label::Label;

protected:
    void layout() override
    {
        setColor(Theme::current().disabledText);
        Label::layout();
    }
};

// A small rounded label for real update metadata such as the version,
// package count or a mandatory flag.
class Pill : public View
{
public:
    explicit Pill(std::string text = {})
    {
        m_label = addChild<Label>(std::move(text));
        m_label->setFontSize(metrics::points(8));
        m_label->setWeight(600);
        m_label->setElide(Label::Elide::Right);
    }

    void setText(std::string text)
    {
        if (m_label->text() == text)
            return;
        m_label->setText(std::move(text));
        requestLayout();
    }

    const std::string& text() const { return m_label->text(); }

    void setTone(Color tone)
    {
        if (m_tone == tone)
            return;
        m_tone = tone;
        requestLayout();
        requestPaint();
    }

    SizeF sizeHint() const override
    {
        const SizeF text = m_label->sizeHint();
        return {text.width + 2 * metrics::s, text.height + 2 * metrics::xxs};
    }

protected:
    void layout() override
    {
        const Theme& theme = Theme::current();
        m_label->setColor(theme.darkMode ? m_tone.lighter(1.35) : m_tone.darker(0.92));
        m_label->setGeometry(localRect().shrunk({metrics::s, metrics::xxs, metrics::s, metrics::xxs}));
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        painter.fillRoundedRect(localRect(), localRect().height / 2,
                                m_tone.withAlpha(theme.darkMode ? 0.24 : 0.10));
    }

private:
    Label* m_label;
    Color m_tone = kUpdateBlue;
};

// The large state tile at the left of the update hero: a soft tinted halo
// around a rounded gradient tile with a white glyph.
class StateEmblem : public View
{
public:
    static constexpr double kSize = 60;

    StateEmblem()
    {
        setLayoutHints({.preferredWidth = kSize, .preferredHeight = kSize});
        m_icon = addChild<Icon>(std::string(), 0);
        m_icon->setColor(Color::rgb(0xFFFFFF));
        setTone(kUpdateBlue, updateGlyph());
    }

    void setTone(Color tone, std::string glyph)
    {
        if (m_tone == tone && m_glyph == glyph)
            return;
        m_tone = tone;
        m_glyph = std::move(glyph);
        const bool svg = m_glyph.ends_with(".svg");
        m_icon->setVisible(!svg);
        if (!svg)
            m_icon->setIconName(m_glyph);
        requestLayout();
        requestPaint();
    }

    SizeF sizeHint() const override { return {kSize, kSize}; }

protected:
    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        painter.fillRoundedRect(bounds, bounds.width * 0.34,
                                m_tone.withAlpha(theme.darkMode ? 0.18 : 0.10));
        const RectF tile = bounds.shrunk({6, 6, 6, 6});
        const double radius = tile.width * 0.30;
        painter.fillRoundedRect(tile, radius, m_tone);
        const double glyph = tile.width * 0.52;
        const RectF glyphRect{tile.x + rounding::centeredStart(tile.width, glyph),
                              tile.y + rounding::centeredStart(tile.height, glyph),
                              glyph, glyph};
        if (m_glyph.ends_with(".svg"))
            painter.drawSvg(m_glyph, glyphRect, Color::rgb(0xFFFFFF));
    }

    void layout() override
    {
        const RectF bounds = localRect();
        const RectF tile = bounds.shrunk({6, 6, 6, 6});
        const double glyph = tile.width * 0.52;
        m_icon->setGeometry({tile.x + rounding::centeredStart(tile.width, glyph),
                             tile.y + rounding::centeredStart(tile.height, glyph), glyph, glyph});
    }

private:
    Color m_tone = kUpdateBlue;
    std::string m_glyph;
    Icon* m_icon = nullptr;
};

// A small tinted glyph tile for the overview cards.
class GlyphTile : public View
{
public:
    GlyphTile(std::string glyph, Color tone)
        : m_glyph(std::move(glyph))
        , m_tone(tone)
    {
        const bool svg = m_glyph.ends_with(".svg");
        m_icon = addChild<Icon>(std::string(), 0);
        m_icon->setColor(Color::rgb(0xFFFFFF));
        m_icon->setVisible(!svg);
        if (!svg)
            m_icon->setIconName(m_glyph);
    }

    SizeF sizeHint() const override { return {32, 32}; }

protected:
    void layout() override
    {
        const double glyph = geometry().width * 0.60;
        m_icon->setGeometry({rounding::centeredStart(geometry().width, glyph),
                             rounding::centeredStart(geometry().height, glyph), glyph, glyph});
    }

    void paint(Painter& painter) override
    {
        const RectF bounds = localRect();
        const double radius = bounds.width * 0.28;
        painter.fillRoundedRect(bounds, radius, m_tone);
        if (m_glyph.ends_with(".svg")) {
            const double glyph = bounds.width * 0.60;
            const RectF glyphRect{rounding::centeredStart(bounds.width, glyph),
                                  rounding::centeredStart(bounds.height, glyph), glyph, glyph};
            painter.drawSvg(m_glyph, glyphRect, Color::rgb(0xFFFFFF));
        }
    }

private:
    std::string m_glyph;
    Color m_tone;
    Icon* m_icon = nullptr;
};

// The primary action of the update hero, drawn in the accent colour.
class UpdateActionButton : public Button
{
public:
    explicit UpdateActionButton(std::string text = {})
        : Button(std::move(text))
    {
        for (const auto& child : children()) {
            if (auto* label = dynamic_cast<Label*>(child.get())) {
                m_label = label;
                break;
            }
        }
        if (m_label)
            m_label->setWeight(600);
        setCursorShape(CursorShape::Pointer);
    }

    SizeF sizeHint() const override
    {
        const SizeF text = m_label ? m_label->sizeHint() : SizeF {};
        return {std::max(128.0, text.width + 2 * metrics::xl),
                std::max(metrics::buttonHeight, text.height + 2 * metrics::s)};
    }

protected:
    void layout() override
    {
        Button::layout();
        const Theme& theme = Theme::current();
        if (m_label)
            m_label->setColor(isEnabled() ? theme.highlightedText
                                          : theme.highlightedText.withAlpha(0.65));
    }

    void pointerEnter() override
    {
        Button::pointerEnter();
        m_hover = true;
        requestPaint();
    }

    void pointerLeave() override
    {
        Button::pointerLeave();
        m_hover = false;
        m_pressed = false;
        requestPaint();
    }

    void pointerPress(const PointerEvent& event) override
    {
        if (isEnabled() && event.button == MouseButton::Left)
            m_pressed = true;
        Button::pointerPress(event);
        requestPaint();
    }

    void pointerRelease(const PointerEvent& event) override
    {
        m_pressed = false;
        Button::pointerRelease(event);
        requestPaint();
    }

    void enabledChanged() override
    {
        Button::enabledChanged();
        requestPaint();
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const double radius = theme.mediumRadius;
        Color base = isEnabled() ? theme.highlight : theme.disabledText;
        if (isEnabled() && m_pressed)
            base = theme.darkMode ? base.lighter(1.10) : base.darker(1.10);
        else if (isEnabled() && m_hover)
            base = theme.darkMode ? base.lighter(1.08) : base.lighter(1.04);
        painter.fillRoundedRect(bounds, radius,
                                LinearGradient::vertical(bounds, base.lighter(1.08), base),
                                themeCorners());
        if (isEnabled()) {
            painter.strokeRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5,
                                      Color::rgb(0xFFFFFF).withAlpha(0.18),
                                      painter.borderWidth(1), themeCorners());
        }
        if (hasVisibleFocus()) {
            painter.strokeRoundedRect(bounds.adjusted(-3, -3, 3, 3), radius + 3,
                                      color(ColorId::ButtonFocusRing), painter.borderWidth(2),
                                      themeCorners());
        }
    }

private:
    Label* m_label = nullptr;
    bool m_hover = false;
    bool m_pressed = false;
};

// The update hero card: a card surface with a subtle wash in the current
// state's colour so the update state is recognisable at a glance.
class UpdateHeroCard : public Card
{
public:
    UpdateHeroCard()
        : Card(Card::Style::Padded)
    {
        setPadding({metrics::xl, metrics::l, metrics::xl, metrics::l});
        setSpacing(metrics::l);
    }

    void setTone(Color tone)
    {
        if (m_tone == tone)
            return;
        m_tone = tone;
        requestPaint();
    }

protected:
    void paint(Painter& painter) override
    {
        Card::paint(painter);
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const LinearGradient wash{{0, 0}, {bounds.width, bounds.height},
                                  {{0.0, m_tone.withAlpha(theme.darkMode ? 0.20 : 0.085)},
                                   {0.62, m_tone.withAlpha(theme.darkMode ? 0.05 : 0.02)},
                                   {1.0, m_tone.withAlpha(0.0)}}};
        painter.fillRoundedRect(bounds, 18, wash, themeCorners());
        painter.strokeRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), 17.5,
                                  theme.text.withAlpha(theme.darkMode ? 0.08 : 0.05),
                                  painter.borderWidth(1), themeCorners());
    }

private:
    Color m_tone = kUpdateBlue;
};

class Hairline : public View
{
protected:
    void paint(Painter& painter) override
    {
        painter.fillRect({0, 0, geometry().width, 1}, color(ColorId::Separator));
    }
};

// Format a Unix timestamp as "今天，HH:MM", "昨天，HH:MM", or "YYYY-MM-DD".
static std::string formatCheckTime(int64_t unixTime)
{
    if (unixTime == 0)
        return tr("Never");

    const std::time_t t = static_cast<std::time_t>(unixTime);
    std::tm checkTm{};
    localtime_r(&t, &checkTm);

    const std::time_t now = std::time(nullptr);
    std::tm nowTm{};
    localtime_r(&now, &nowTm);

    char timeBuf[6];
    std::strftime(timeBuf, sizeof(timeBuf), "%H:%M", &checkTm);

    if (checkTm.tm_year == nowTm.tm_year && checkTm.tm_yday == nowTm.tm_yday)
        return format(tr("Today, {time}"), {{"time", timeBuf}});

    // Yesterday
    std::tm yesterday = nowTm;
    yesterday.tm_mday -= 1;
    std::mktime(&yesterday);
    if (checkTm.tm_year == yesterday.tm_year && checkTm.tm_yday == yesterday.tm_yday)
        return format(tr("Yesterday, {time}"), {{"time", timeBuf}});

    char dateBuf[11];
    std::strftime(dateBuf, sizeof(dateBuf), "%Y-%m-%d", &checkTm);
    return dateBuf;
}

// The update information card shown in SystemUpgrade/SoftwareUpdate/
// Upgrading/RestartRequired/Error states. It lays out real update metadata
// (version, build, release date, packages, release notes link) above the
// changelog or failure log.
class UpdateInfoCard : public Card
{
public:
    UpdateInfoCard()
        : Card(Card::Style::Padded)
    {
        setPadding({metrics::xl, metrics::l, metrics::xl, metrics::l});
        setSpacing(metrics::l);

        // Header row: icon + title + size/version pill.
        RowLayout* header = addChild<RowLayout>();
        header->setSpacing(metrics::m);
        header->setLayoutHints({.fillWidth = true});

        m_icon = header->addChild<RowIcon>("update.svg", kUpdateBlue);
        m_icon->setLayoutHints({.verticalAlignment = Alignment::Center});

        ColumnLayout* titleCol = header->addChild<ColumnLayout>();
        titleCol->setSpacing(0);
        titleCol->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});
        m_titleLabel = titleCol->addChild<Label>();
        m_titleLabel->setName("update:info-title");
        m_titleLabel->setFontSize(metrics::points(11));
        m_titleLabel->setWeight(600);
        m_titleLabel->setWrap(true);
        m_titleLabel->setMaximumLineCount(2);
        m_titleLabel->setLayoutHints({.fillWidth = true});

        m_sizeLabel = header->addChild<Pill>();
        m_sizeLabel->setName("update:info-size");
        m_sizeLabel->setLayoutHints({.verticalAlignment = Alignment::Center});
        m_sizeLabel->setVisible(false);

        // Facts: version, build and release date, each in an equal column.
        m_factRow = addChild<RowLayout>();
        m_factRow->setName("update:info-facts");
        m_factRow->setSpacing(metrics::xl);
        m_factRow->setLayoutHints({.fillWidth = true});
        m_factRow->setVisible(false);
        m_versionFact = addFact(*m_factRow, tr("Version"), "update:info-version");
        m_buildFact = addFact(*m_factRow, tr("Build"), "update:info-build");
        m_dateFact = addFact(*m_factRow, tr("Release date"), "update:info-release-date");

        // Included package names.
        m_packagesBlock = addChild<ColumnLayout>();
        m_packagesBlock->setName("update:info-packages-block");
        m_packagesBlock->setSpacing(metrics::xxs);
        m_packagesBlock->setLayoutHints({.fillWidth = true});
        Label* packagesTitle = m_packagesBlock->addChild<Label>(tr("Included packages"));
        packagesTitle->setName("update:info-packages-title");
        packagesTitle->setFontSize(metrics::points(8));
        packagesTitle->setWeight(600);
        packagesTitle->setColor(ColorId::Text);
        packagesTitle->setLayoutHints({.fillWidth = true});
        m_packagesLabel = m_packagesBlock->addChild<Label>();
        m_packagesLabel->setName("update:info-packages");
        m_packagesLabel->setFontSize(metrics::points(8));
        m_packagesLabel->setColor(ColorId::DisabledText);
        m_packagesLabel->setWrap(true);
        m_packagesLabel->setWrapAnywhere(true);
        m_packagesLabel->setLayoutHints({.fillWidth = true});
        m_packagesBlock->setVisible(false);

        // Explicit release notes link from the update service.
        m_releaseLink = addChild<LinkLabel>(tr("View release notes"));
        m_releaseLink->setName("update:release-notes");
        m_releaseLink->setLayoutHints({.horizontalAlignment = Alignment::Start});
        m_releaseLink->setVisible(false);
        m_releaseLink->onClicked = [this] {
            if (!m_releaseNotes.empty())
                base::Process::startDetached("xdg-open", {m_releaseNotes});
        };

        m_separator = addChild<Hairline>();
        m_separator->setName("update:info-separator");
        m_separator->setLayoutHints({.fillWidth = true, .preferredHeight = 1});
        m_separator->setVisible(false);

        // Changelog / error log text.
        m_bodyLabel = addChild<Label>();
        m_bodyLabel->setName("update:info-body");
        m_bodyLabel->setFontSize(metrics::points(9));
        m_bodyLabel->setWrap(true);
        m_bodyLabel->setLayoutHints({.fillWidth = true});
        m_bodyLabel->setVisible(false);
    }

    void setTitle(const std::string& title) { m_titleLabel->setText(title); }
    void setSizeText(const std::string& text)
    {
        m_sizeLabel->setText(text);
        m_sizeLabel->setVisible(!text.empty());
    }
    void setBody(const std::string& text, bool markup = false)
    {
        if (text.empty()) {
            m_bodyLabel->setText({});
            m_bodyLabel->setVisible(false);
            m_separator->setVisible(false);
            return;
        }
        if (!markup) {
            m_bodyLabel->setText(text);
            m_bodyLabel->setVisible(true);
            m_separator->setVisible(true);
            return;
        }
        std::vector<Label::Span> spans = styledTextSpans(text, Theme::current().highlight);
        if (spans.empty()) {
            m_bodyLabel->setText({});
            m_bodyLabel->setVisible(false);
            m_separator->setVisible(false);
            return;
        }
        if (spans.size() == 1 && !spans.front().weight && !spans.front().color
            && !spans.front().italic && !spans.front().underline) {
            m_bodyLabel->setText(spans.front().text);
        } else {
            m_bodyLabel->setSpans(std::move(spans));
        }
        m_bodyLabel->setVisible(true);
        m_separator->setVisible(true);
    }
    void setIconColor(Color tint) { setAccent(tint); }
    void setAccent(Color tint)
    {
        m_accent = tint;
        m_icon->set("update.svg", tint);
        m_sizeLabel->setTone(tint);
    }
    void setFacts(const std::string& version, int64_t build, const std::string& date)
    {
        setFact(m_versionFact, version);
        setFact(m_buildFact, build > 0 ? std::to_string(build) : std::string {});
        setFact(m_dateFact, date);
        const bool any = !version.empty() || build > 0 || !date.empty();
        m_factRow->setVisible(any);
    }
    void setPackages(const std::string& packages, int total)
    {
        if (packages.empty()) {
            m_packagesLabel->setText({});
            m_packagesBlock->setVisible(false);
            return;
        }
        std::istringstream stream(packages);
        std::vector<std::string> names;
        for (std::string name; stream >> name;)
            names.push_back(std::move(name));
        if (names.empty()) {
            m_packagesLabel->setText({});
            m_packagesBlock->setVisible(false);
            return;
        }
        constexpr size_t kShown = 12;
        const size_t shown = std::min(names.size(), kShown);
        std::string text;
        for (size_t i = 0; i < shown; ++i) {
            if (i)
                text += " · ";
            text += names[i];
        }
        const int count = std::max(total, int(names.size()));
        const int extra = std::max(0, count - int(shown));
        if (extra > 0)
            text += "  " + format(tr("+ {count} more"), {{"count", std::to_string(extra)}});
        m_packagesLabel->setText(text);
        m_packagesBlock->setVisible(true);
    }
    void setReleaseNotes(const std::string& url)
    {
        m_releaseNotes = url;
        m_releaseLink->setVisible(!url.empty());
    }

protected:
    void pointerRelease(const PointerEvent& event) override
    {
        if (event.button != MouseButton::Left || !m_bodyLabel->isVisible())
            return;
        // A link in the release notes opens, as in a notification body.
        const RectF body = m_bodyLabel->geometry();
        const std::string link = m_bodyLabel->linkAt(
                {event.position.x - body.x, event.position.y - body.y});
        if (!link.empty())
            base::Process::startDetached("xdg-open", {link});
    }

    void paint(Painter& painter) override
    {
        Card::paint(painter);
        // Give the header a faint wash in the update state's colour.
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const LinearGradient wash{{0, 0}, {bounds.width * 0.72, 0},
                                  {{0.0, m_accent.withAlpha(theme.darkMode ? 0.14 : 0.06)},
                                   {1.0, m_accent.withAlpha(0.0)}}};
        painter.fillRoundedRect(bounds, 18, wash, themeCorners());
    }

private:
    struct Fact
    {
        ColumnLayout* cell = nullptr;
        Label* value = nullptr;
    };

    static Fact addFact(RowLayout& row, const std::string& key, const std::string& name)
    {
        Fact fact;
        fact.cell = row.addChild<ColumnLayout>();
        fact.cell->setSpacing(metrics::xxs);
        fact.cell->setLayoutHints({.fillWidth = true, .preferredWidth = 1});
        fact.cell->setVisible(false);

        Label* keyLabel = fact.cell->addChild<Label>(key);
        keyLabel->setFontSize(metrics::points(8));
        keyLabel->setColor(ColorId::DisabledText);
        keyLabel->setElide(Label::Elide::Right);
        keyLabel->setLayoutHints({.fillWidth = true});

        fact.value = fact.cell->addChild<Label>();
        fact.value->setName(name);
        fact.value->setFontSize(metrics::points(10));
        fact.value->setWeight(600);
        fact.value->setElide(Label::Elide::Right);
        fact.value->setLayoutHints({.fillWidth = true});
        return fact;
    }

    static void setFact(Fact& fact, std::string value)
    {
        fact.value->setText(value);
        fact.cell->setVisible(!value.empty());
    }

    RowIcon* m_icon;
    Label*   m_titleLabel;
    Pill*    m_sizeLabel;
    RowLayout* m_factRow;
    Fact     m_versionFact;
    Fact     m_buildFact;
    Fact     m_dateFact;
    ColumnLayout* m_packagesBlock;
    Label*   m_packagesLabel;
    LinkLabel* m_releaseLink;
    std::string m_releaseNotes;
    Hairline* m_separator;
    Label*   m_bodyLabel;
    Color m_accent = kUpdateBlue;
};

class UpdatePage : public Page
{
public:
    explicit UpdatePage(SettingsWindow& window)
        : Page(window, tr("Software Update"))
    {
        buildHeader();
        buildUpdateCard();
        buildOverview();
        buildAdvancedSection();

        m_status = update::UpdateStatus::shared();
        m_subscriptions.push_back(m_status->changed.connect([this] { refresh(); }));
        m_subscriptions.push_back(m_status->upgradeProgressChanged.connect([this] { refreshProgress(); }));

        refresh();
    }

private:
    // ── header card ──────────────────────────────────────────────────────────
    void buildHeader()
    {
        m_headerCard = content()->addChild<UpdateHeroCard>();
        m_headerCard->setName("update:header");

        RowLayout* row = m_headerCard->addChild<RowLayout>();
        row->setSpacing(metrics::l);
        row->setLayoutHints({.fillWidth = true});

        // Left: state emblem + text column.
        m_headerIcon = row->addChild<StateEmblem>();
        m_headerIcon->setName("update:emblem");
        m_headerIcon->setLayoutHints({.verticalAlignment = Alignment::Center});

        ColumnLayout* textCol = row->addChild<ColumnLayout>();
        textCol->setSpacing(metrics::xs);
        textCol->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});

        m_statusLabel = textCol->addChild<Label>();
        m_statusLabel->setName("update:status");
        m_statusLabel->setFontSize(metrics::points(17));
        m_statusLabel->setWeight(700);
        m_statusLabel->setElide(Label::Elide::Right);
        m_statusLabel->setLayoutHints({.fillWidth = true});

        m_subtitleLabel = textCol->addChild<SecondaryLabel>();
        m_subtitleLabel->setName("update:subtitle");
        m_subtitleLabel->setFontSize(metrics::points(10));
        m_subtitleLabel->setElide(Label::Elide::Right);
        m_subtitleLabel->setLayoutHints({.fillWidth = true});

        m_chipsRow = textCol->addChild<RowLayout>();
        m_chipsRow->setName("update:chips");
        m_chipsRow->setSpacing(metrics::s);
        m_chipsRow->setLayoutHints({.fillWidth = true, .margins = {0, metrics::xs, 0, 0}});
        m_chipsRow->setVisible(false);

        m_versionPill = m_chipsRow->addChild<Pill>();
        m_versionPill->setName("update:pill-version");
        m_versionPill->setTone(kUpdateBlue);
        m_versionPill->setVisible(false);

        m_requiredPill = m_chipsRow->addChild<Pill>();
        m_requiredPill->setName("update:pill-required");
        m_requiredPill->setTone(kUpdateRed);
        m_requiredPill->setVisible(false);

        m_packagesPill = m_chipsRow->addChild<Pill>();
        m_packagesPill->setName("update:pill-packages");
        m_packagesPill->setTone(kUpdateBlue);
        m_packagesPill->setVisible(false);

        m_progressRow = textCol->addChild<RowLayout>();
        m_progressRow->setName("update:progress");
        m_progressRow->setSpacing(metrics::s);
        m_progressRow->setLayoutHints({.fillWidth = true, .margins = {0, metrics::xs, 0, 0}});
        m_progressRow->setVisible(false);

        m_progressBar = m_progressRow->addChild<ProgressBar>();
        m_progressBar->setName("update:progress-bar");
        m_progressBar->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});

        m_progressLabel = m_progressRow->addChild<Label>();
        m_progressLabel->setName("update:progress-percent");
        m_progressLabel->setFontSize(metrics::points(9));
        m_progressLabel->setWeight(600);
        m_progressLabel->setColor(kUpdateBlue);
        m_progressLabel->setTextAlignment(Label::TextAlignment::Right);
        m_progressLabel->setLayoutHints({.preferredWidth = 40,
                                         .verticalAlignment = Alignment::Center});
        m_progressLabel->setVisible(false);

        // Right: primary action with a small secondary recheck link below it.
        ColumnLayout* actions = row->addChild<ColumnLayout>();
        actions->setSpacing(metrics::s);
        actions->setLayoutHints({.verticalAlignment = Alignment::Center});

        m_actionButton = actions->addChild<UpdateActionButton>();
        m_actionButton->setName("update:action");
        m_actionButton->setLayoutHints({.horizontalAlignment = Alignment::Center});
        m_actionButton->onClicked = [this] { onActionClicked(); };

        m_recheckLink = actions->addChild<LinkLabel>(tr("Check again"));
        m_recheckLink->setName("update:recheck");
        m_recheckLink->setAccessibleName(tr("Check again"));
        m_recheckLink->setLayoutHints({.horizontalAlignment = Alignment::Center});
        m_recheckLink->setVisible(false);
        m_recheckLink->onClicked = [this] {
            if (m_status && m_status->isAvailable() && !m_status->isRequestPending())
                m_status->checkForUpdate();
        };
    }

    // ── update info card ─────────────────────────────────────────────────────
    void buildUpdateCard()
    {
        m_updateCard = content()->addChild<UpdateInfoCard>();
        m_updateCard->setName("update:infocard");
        m_updateCard->setVisible(false);
    }

    // ── at-a-glance overview ─────────────────────────────────────────────────
    void buildOverview()
    {
        Section* section = content()->addChild<Section>(tr("Update overview"));
        section->setName("update:summary");
        GridLayout* grid = section->addChild<GridLayout>(3);
        grid->setLayoutHints({.fillWidth = true});
        grid->setColumnSpacing(metrics::m);
        grid->setRowSpacing(metrics::m);

        const OverviewCard channel = addOverviewCard(
            grid, tr("Release channel"), updateGlyph(), kUpdateBlue, "update:summary-channel");
        const OverviewCard autoCheck = addOverviewCard(
            grid, tr("Automatic checks"), dataPath("images/sidebar/dark/datetime.svg"),
            kUpdateGreen, "update:summary-auto-check");
        const OverviewCard packages = addOverviewCard(
            grid, tr("Pending packages"), packagesGlyph(), kUpdateOrange, "update:summary-packages");
        m_channelValue = channel.value;
        m_channelNote = channel.note;
        m_autoCheckValue = autoCheck.value;
        m_autoCheckNote = autoCheck.note;
        m_packagesValue = packages.value;
        m_packagesNote = packages.note;
    }

    struct OverviewCard
    {
        Label* value = nullptr;
        Label* note = nullptr;
    };

    OverviewCard addOverviewCard(GridLayout* grid, std::string title, std::string glyph, Color tint,
                                 const char* name)
    {
        OverviewCard overview;
        Card* card = grid->addChild<Card>(Card::Style::Padded);
        card->setName(name);
        card->setPadding({metrics::l, metrics::m, metrics::l, metrics::m});
        card->setSpacing(metrics::xs);
        card->setLayoutHints({.fillWidth = true, .fillHeight = true, .preferredWidth = 1});

        GlyphTile* icon = card->addChild<GlyphTile>(std::move(glyph), tint);
        LayoutHints iconHints;
        iconHints.preferredWidth = 32;
        iconHints.preferredHeight = 32;
        iconHints.alignment = Alignment::Start;
        icon->setLayoutHints(iconHints);

        overview.value = card->addChild<Label>();
        overview.value->setName(std::string(name) + "-value");
        overview.value->setFontSize(metrics::points(12));
        overview.value->setWeight(600);
        overview.value->setElide(Label::Elide::Right);
        overview.value->setLayoutHints({.fillWidth = true});

        Label* key = card->addChild<Label>(std::move(title));
        key->setName(std::string(name) + "-title");
        key->setFontSize(metrics::points(9));
        key->setColor(ColorId::DisabledText);
        key->setElide(Label::Elide::Right);
        key->setLayoutHints({.fillWidth = true});

        overview.note = card->addChild<Label>();
        overview.note->setName(std::string(name) + "-note");
        overview.note->setFontSize(metrics::points(8));
        overview.note->setColor(ColorId::DisabledText);
        overview.note->setElide(Label::Elide::Right);
        overview.note->setLayoutHints({.fillWidth = true});
        return overview;
    }

    // ── advanced settings entry ──────────────────────────────────────────────
    void buildAdvancedSection()
    {
        Section* section = content()->addChild<Section>(tr("More options"));
        section->setName("update:options");
        Card* card = section->addChild<Card>(Card::Style::List);

        m_advanced = card->addChild<NavigationItem>(tr("Advanced Settings"));
        m_advanced->setName("update:advanced");
        m_advanced->setLeading<RowIcon>("update.svg", kUpdateBlue);
        m_advanced->onClicked = [this] { settingsWindow().pushPage("update-advanced"); };
    }

    // ── helpers ───────────────────────────────────────────────────────────────
    void setEmblem(Color tone, std::string glyph)
    {
        m_headerCard->setTone(tone);
        m_headerIcon->setTone(tone, std::move(glyph));
    }

    void clearChips()
    {
        m_versionPill->setVisible(false);
        m_requiredPill->setVisible(false);
        m_packagesPill->setVisible(false);
        m_chipsRow->setVisible(false);
    }

    void setChip(Pill* pill, std::string text, Color tone)
    {
        if (text.empty()) {
            pill->setVisible(false);
            return;
        }
        pill->setText(std::move(text));
        pill->setTone(tone);
        pill->setVisible(true);
    }

    void finishChips()
    {
        m_chipsRow->setVisible(m_versionPill->isVisible() || m_requiredPill->isVisible()
                               || m_packagesPill->isVisible());
    }

    void hideProgress()
    {
        m_progressRow->setVisible(false);
        m_progressLabel->setVisible(false);
        m_progressBar->setVisible(false);
    }

    void showIndeterminateProgress()
    {
        m_progressRow->setVisible(true);
        m_progressBar->setVisible(true);
        m_progressBar->setIndeterminate(true);
        m_progressLabel->setVisible(false);
    }

    void fillChips(const std::string& version, bool mandatory, int count)
    {
        clearChips();
        if (!version.empty())
            setChip(m_versionPill, format(tr("Version: {v}"), {{"v", version}}), kUpdateBlue);
        if (mandatory)
            setChip(m_requiredPill, tr("Required update"), kUpdateRed);
        if (count > 0)
            setChip(m_packagesPill, std::to_string(count) + " " + tr("packages"), kUpdateBlue);
        finishChips();
    }

    void resetInfoCard()
    {
        m_updateCard->setVisible(false);
        m_updateCard->setTitle({});
        m_updateCard->setSizeText({});
        m_updateCard->setBody({});
        m_updateCard->setFacts({}, 0, {});
        m_updateCard->setPackages({}, 0);
        m_updateCard->setReleaseNotes({});
        m_updateCard->setAccent(kUpdateBlue);
    }

    void fillInfoCard(const update::State state)
    {
        const bool isSystem = (state == update::State::SystemUpgrade);
        const std::string version = m_status->newVersion();
        const std::string title = isSystem
            ? format(tr("System update | Version: {version}"), {{"version", version}})
            : tr("Software update");
        const int count = m_status->upgradableCount();
        const std::string sizeStr = count > 0
            ? std::to_string(count) + " " + tr("packages")
            : std::string {};
        m_updateCard->setAccent(kUpdateBlue);
        m_updateCard->setTitle(title);
        m_updateCard->setSizeText(sizeStr);
        m_updateCard->setFacts(version, m_status->newBuild(), m_status->releaseDate());
        m_updateCard->setPackages(m_status->upgradablePackages(), count);
        m_updateCard->setReleaseNotes(m_status->releaseNotes());
        m_updateCard->setBody(m_status->changelogText(), true);
        m_updateCard->setVisible(true);
    }

    void refreshOverview()
    {
        if (!m_status->isAvailable()) {
            m_channelValue->setText("—");
            m_channelNote->setText("—");
            m_autoCheckValue->setText("—");
            m_autoCheckNote->setText("—");
            m_packagesValue->setText("—");
            m_packagesNote->setText("—");
            m_advanced->setValue({});
            return;
        }
        const std::string channel = channelName(m_status->channel());
        m_channelValue->setText(channel);
        m_channelNote->setText(channelDescription(m_status->channel()));
        m_advanced->setValue(channel);
        m_autoCheckValue->setText(scheduleName(*m_status));
        m_autoCheckNote->setText(m_status->autoCheck() ? tr("Runs in the background")
                                                       : tr("Checks disabled"));
        const int count = m_status->upgradableCount();
        m_packagesValue->setText(count > 0 ? std::to_string(count) : tr("None"));
        m_packagesNote->setText(count > 0 ? tr("Ready to install") : tr("Nothing to install"));
    }

    // ── state refresh ─────────────────────────────────────────────────────────
    void refresh()
    {
        // Service not yet on the bus — grey out and disable until it appears.
        if (!m_status->isAvailable()) {
            m_closeAfterUpgradeStart = false;
            setEmblem(kUpdateGray, updateGlyph());
            m_statusLabel->setText(tr("Update service unavailable"));
            m_subtitleLabel->setText(tr("The system service is not running."));
            m_subtitleLabel->setVisible(true);
            hideProgress();
            clearChips();
            resetInfoCard();
            m_recheckLink->setVisible(false);
            m_actionButton->setText(tr("Check for updates"));
            m_actionButton->setEnabled(false);
            refreshOverview();
            return;
        }

        const update::State state = m_status->state();
        if (m_closeAfterUpgradeStart) {
            if (state == update::State::Upgrading) {
                m_closeAfterUpgradeStart = false;
                // The progress and the restart prompt are notifications now;
                // the update keeps running in lingmo-services.
                if (Lingmo::ui::Window* w = window())
                    w->hide();
            } else if (state == update::State::Error
                       || state == update::State::RestartRequired
                       || !m_status->requestError().empty()) {
                m_closeAfterUpgradeStart = false;
            }
        }
        const int64_t lastCheck = m_status->lastCheckTime();
        const std::string lastCheckStr = format(
            tr("Last checked: {time}"), {{"time", formatCheckTime(lastCheck)}});

        // Reset defaults.
        hideProgress();
        clearChips();
        m_subtitleLabel->setVisible(true);
        resetInfoCard();
        m_recheckLink->setVisible(false);
        m_actionButton->setEnabled(!m_status->isRequestPending());

        switch (state) {
        case update::State::Idle:
            setEmblem(Theme::current().highlight, updateGlyph());
            m_statusLabel->setText(tr("Check for updates"));
            m_subtitleLabel->setText(lastCheckStr);
            m_actionButton->setText(tr("Check for updates"));
            break;

        case update::State::UpToDate:
            setEmblem(kUpdateGreen, checkGlyph());
            m_statusLabel->setText(tr("You're up to date"));
            m_subtitleLabel->setText(lastCheckStr);
            m_actionButton->setText(tr("Check for updates"));
            break;

        case update::State::Checking:
            setEmblem(kUpdateBlue, updateGlyph());
            m_statusLabel->setText(tr("Checking for updates"));
            m_subtitleLabel->setVisible(false);
            showIndeterminateProgress();
            m_actionButton->setText(tr("Check for updates"));
            m_actionButton->setEnabled(false);
            break;

        case update::State::SystemUpgrade:
        case update::State::SoftwareUpdate: {
            setEmblem(kUpdateBlue, updateGlyph());
            m_statusLabel->setText(tr("Updates available"));
            m_subtitleLabel->setText(lastCheckStr);
            m_actionButton->setText(tr("Update now"));
            m_recheckLink->setVisible(true);
            m_recheckLink->setEnabled(!m_status->isRequestPending());
            fillChips(m_status->newVersion(), m_status->mandatory(),
                      m_status->upgradableCount());
            fillInfoCard(state);
            break;
        }

        case update::State::Upgrading:
            setEmblem(kUpdateBlue, updateGlyph());
            m_actionButton->setEnabled(false);
            fillChips(m_status->newVersion(), m_status->mandatory(),
                      m_status->upgradableCount());
            fillInfoCard(state);
            refreshProgress();
            break;

        case update::State::RestartRequired:
            setEmblem(kUpdateGreen, checkGlyph());
            m_statusLabel->setText(tr("Restart required"));
            m_subtitleLabel->setText(tr("Updates are installed. Restart now to finish."));
            m_actionButton->setText(tr("Restart now"));
            fillChips(m_status->newVersion(), false, 0);
            m_updateCard->setAccent(kUpdateGreen);
            m_updateCard->setTitle(tr("Restart required"));
            m_updateCard->setSizeText(m_status->newVersion());
            m_updateCard->setFacts(m_status->newVersion(), m_status->newBuild(),
                                   m_status->releaseDate());
            m_updateCard->setBody(tr("The update has been installed. Restart the computer to finish."));
            m_updateCard->setVisible(true);
            break;

        case update::State::Error:
            setEmblem(kUpdateRed, closeGlyph());
            m_statusLabel->setText(tr("Update failed!"));
            m_subtitleLabel->setText(lastCheckStr);
            m_actionButton->setText(tr("Check again"));
            // Only show the error card when there is a log to display.
            if (!m_status->errorLog().empty()) {
                m_updateCard->setAccent(kUpdateRed);
                m_updateCard->setTitle(tr("Failure log"));
                m_updateCard->setSizeText(
                    m_status->newVersion().empty()
                        ? std::string {}
                        : format(tr("Version: {v}"), {{"v", m_status->newVersion()}}));
                m_updateCard->setBody(m_status->errorLog());
                m_updateCard->setVisible(true);
            }
            break;
        }
        if (!m_status->requestError().empty()) {
            setEmblem(kUpdateRed, closeGlyph());
            m_statusLabel->setText(tr("Update failed!"));
            m_updateCard->setAccent(kUpdateRed);
            m_updateCard->setTitle(tr("Failure log"));
            m_updateCard->setSizeText({});
            m_updateCard->setFacts({}, 0, {});
            m_updateCard->setPackages({}, 0);
            m_updateCard->setReleaseNotes({});
            m_updateCard->setBody(m_status->requestError());
            m_updateCard->setVisible(true);
        }
        if (m_status->isRequestPending()) {
            setEmblem(kUpdateBlue, updateGlyph());
            m_statusLabel->setText(tr("Requesting…"));
            clearChips();
            resetInfoCard();
            m_recheckLink->setVisible(false);
            showIndeterminateProgress();
            m_actionButton->setEnabled(false);
            m_actionButton->setText(tr("Requesting…"));
        }
        refreshOverview();
    }

    void refreshProgress()
    {
        if (!m_status->isAvailable() || m_status->state() != update::State::Upgrading)
            return;
        const int phase = m_status->upgradePhase();
        const int percent = std::clamp(m_status->upgradeProgress(), -1, 100);

        if (phase == 1) {
            m_statusLabel->setText(tr("Downloading"));
            m_actionButton->setText(tr("Updating"));
        } else if (phase == 2) {
            m_statusLabel->setText(tr("Installing"));
            m_actionButton->setText(tr("Installing"));
        } else {
            m_statusLabel->setText(tr("Updating"));
            m_actionButton->setText(tr("Updating"));
        }
        m_subtitleLabel->setText(tr("Keep your computer on while the update is applied."));
        m_subtitleLabel->setVisible(true);
        m_recheckLink->setVisible(false);
        m_actionButton->setEnabled(false);

        m_progressRow->setVisible(true);
        m_progressBar->setVisible(true);
        if (phase == 1 || phase == 2) {
            if (percent >= 0) {
                m_progressBar->setIndeterminate(false);
                m_progressBar->setValue(percent / 100.0);
                m_progressLabel->setText(std::to_string(percent) + "%");
                m_progressLabel->setVisible(true);
            } else {
                m_progressBar->setIndeterminate(true);
                m_progressLabel->setVisible(false);
            }
        } else {
            m_progressBar->setIndeterminate(true);
            m_progressLabel->setVisible(false);
        }
    }

    // Restart through the session, which quits every application first and
    // carries on if one refuses. The update service only reports the state.
    void restartNow()
    {
        base::dbus::Connection* bus = base::dbus::Connection::session();
        if (!bus)
            return;

        base::dbus::Proxy session(bus, "org.lingmo.Session", "/org/lingmo/Session",
                                  "org.lingmo.Session");
        session.setTimeout(std::chrono::seconds(5));
        m_restartCall = session.callAsync("reboot", [this](const base::dbus::Reply& reply) {
            if (!reply.isError())
                return;
            m_subtitleLabel->setText(tr("Could not restart the session."));
            m_subtitleLabel->setVisible(true);
        });
    }

    void onActionClicked()
    {
        if (!m_status->isAvailable() || m_status->isRequestPending()) return;
        const update::State state = m_status->state();
        if (state == update::State::RestartRequired) {
            restartNow();
        } else if (state == update::State::SystemUpgrade || state == update::State::SoftwareUpdate) {
            // Close once the service reports that the upgrade has started, so
            // a refused request stays visible with its error.
            m_closeAfterUpgradeStart = true;
            m_status->startUpgrade();
        } else {
            m_status->checkForUpdate();
        }
    }

    std::shared_ptr<update::UpdateStatus> m_status;
    base::dbus::PendingCall m_restartCall;
    bool m_closeAfterUpgradeStart = false;
    std::vector<base::Subscription> m_subscriptions;

    UpdateHeroCard* m_headerCard;
    StateEmblem*    m_headerIcon;
    Label*          m_statusLabel;
    RowLayout*      m_progressRow;
    ProgressBar*    m_progressBar;
    Label*          m_progressLabel;
    SecondaryLabel* m_subtitleLabel;
    RowLayout*      m_chipsRow;
    Pill*           m_versionPill;
    Pill*           m_requiredPill;
    Pill*           m_packagesPill;
    UpdateActionButton* m_actionButton;
    LinkLabel*      m_recheckLink;
    UpdateInfoCard* m_updateCard;
    Label*          m_channelValue;
    Label*          m_channelNote;
    Label*          m_autoCheckValue;
    Label*          m_autoCheckNote;
    Label*          m_packagesValue;
    Label*          m_packagesNote;
    NavigationItem* m_advanced;
};

} // namespace

static const PageRegistration registration("update", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<UpdatePage>(window);
});

} // namespace settings
