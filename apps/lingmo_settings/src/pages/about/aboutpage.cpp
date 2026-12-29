// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/process.h"
#include "base/timer.h"
#include "lingmo/appearance/appearance.h"
#include "pages/about/aboutinfo.h"
#include "ui/animation.h"
#include "ui/cell_layout.h"
#include "ui/clipboard.h"
#include "ui/dialog_window.h"
#include "ui/image_view.h"
#include "ui/color_mixer.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/motion.h"
#include "ui/painter.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/view.h"
#include "widgets/card.h"
#include "widgets/formdialog.h"
#include "widgets/iconbutton.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/picture.h"
#include "widgets/sections.h"
#include "widgets/standardbutton.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace Lingmo::ui;
using Lingmo::i18n::tr;

namespace settings {

namespace {

// The current wallpaper, rounded and framed: the desktop's own picture is the
// most recognisable thing on this page. A wallpaper is usually a photo, so the
// picture is an ImageView (SVG files included), not the SVG-only Picture.
class WallpaperThumbnail : public View
{
public:
    explicit WallpaperThumbnail(std::string path)
    {
        m_picture = addChild<ImageView>(std::move(path));
        m_picture->setFillMode(ImageView::FillMode::PreserveAspectCrop);
        m_picture->setCornerRadius(Theme::current().bigRadius);
        m_frame = addChild<Frame>();
    }

protected:
    void layout() override
    {
        m_picture->setGeometry(localRect());
        m_frame->setGeometry(localRect());
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        // The shadow lifts the picture off the card; the frame is drawn by a
        // child after the picture, so its hairline stays visible.
        painter.drawShadow(localRect(), theme.bigRadius, 18,
                           Color {0, 0, 0, uint8_t(theme.darkMode ? 90 : 38)}, {0, 4});
    }

private:
    class Frame : public View
    {
    protected:
        void paint(Painter& painter) override
        {
            const Theme& theme = Theme::current();
            painter.drawSmoothRectangle(localRect(), theme.bigRadius, Color {0, 0, 0, 0}, 1,
                                        theme.text.withAlpha(0.18));
        }
    };

    ImageView* m_picture = nullptr;
    Frame* m_frame = nullptr;
};

// The rule between the wordmark and the wallpaper, at the height of the text
// rather than of the picture beside it, as the original About header had it.
class VerticalRule : public View
{
protected:
    void paint(Painter& painter) override
    {
        painter.drawVerticalLine(geometry().width / 2, 0, geometry().height,
                                 Theme::current().disabledText.withAlpha(0.28), 1);
    }
};

// The hero picture cycles by itself: it starts as just the current wallpaper,
// slides it to the right while the original About header fades in (the card
// surface, the system wordmark and the quiet divider), holds there, then fades
// that whole block out before fading the centred wallpaper back in and
// repeating. The previous click/keypress switching is kept commented out below.
class HeroArtwork : public View
{
public:
    explicit HeroArtwork(std::string wallpaper)
    {
        setName("about:hero-picture");
        // Replaced by the automatic cycle: the hero is no longer clickable.
        // setCursorShape(CursorShape::Pointer);
        setAccessibleName(tr("About"));

        m_brand = addChild<Card>();
        m_brand->setName("about:hero-brand");

        m_logoPath = logoForTheme();
        m_logo = addChild<Picture>(m_logoPath);
        m_logo->setName("about:hero-brand-logo");

        m_rule = addChild<VerticalRule>();
        m_rule->setName("about:hero-brand-rule");

        m_wallpaper = addChild<WallpaperThumbnail>(std::move(wallpaper));
        m_wallpaper->setName("about:hero-wallpaper");

        setLayoutHints({.fillWidth = true, .preferredHeight = kHeight,
                        .margins = {0, 0, 0, metrics::xs}});
        applyProgress();
    }

    SizeF sizeHint() const override { return {0, kHeight}; }
    // Replaced by the automatic cycle; old click/focus input handlers are kept
    // commented out as requested.
    // bool acceptsPointer() const override { return true; }
    // bool acceptsFocus() const override { return true; }

protected:
    void layout() override
    {
        updateLogo();
        applyProgress();
        startAutoCycle();
    }

    /*
    void pointerPress(const PointerEvent& event) override
    {
        if (event.button == MouseButton::Left)
            m_pressed = true;
    }

    void pointerRelease(const PointerEvent& event) override
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        if (localRect().contains(event.position)) {
            setFocus(FocusReason::Mouse);
            toggle();
        }
    }

    bool keyPress(const KeyEvent& event) override
    {
        if (event.key == key::Space || event.key == key::Return || event.key == key::KeypadEnter) {
            toggle();
            return true;
        }
        return false;
    }
    */

private:
    static constexpr double kWallpaperWidth = 188;
    static constexpr double kWallpaperHeight = 116;
    static constexpr double kLogoWidth = 220;
    static constexpr double kLogoHeight = 84;
    static constexpr double kRuleHeight = 56;
    static constexpr double kBrandWallpaperWidth = 160;
    static constexpr double kBrandWallpaperHeight = 96;
    static constexpr double kBrandRowWidth = kLogoWidth + metrics::xl + 1 + metrics::xl + kBrandWallpaperWidth;
    static constexpr double kHeight = 2 * metrics::cardVerticalPadding + kBrandWallpaperHeight;

    static std::string logoForTheme()
    {
        return dataPath(Theme::current().darkMode ? "images/logo-dark.svg" : "images/logo-light.svg");
    }

    void updateLogo()
    {
        const std::string logo = logoForTheme();
        if (logo == m_logoPath)
            return;
        m_logoPath = logo;
        m_logo->setPath(logo);
    }

    // The old click/keypress switching and spring-back logic, commented out
    // and kept as reference as requested.
    /*
    void toggle() { setBrandMode(!m_brandMode); }

    void setBrandMode(bool brand)
    {
        m_brandMode = brand;
        if (!window()) {
            setSpatialProgress(brand ? 1 : 0);
            setEffectsProgress(brand ? 1 : 0);
            return;
        }
        if (!m_spatialAnimation) {
            // Movement uses the toolkit's spatial spring; the fade uses the
            // effects spring, which never overshoots opacity.
            m_spatialAnimation = std::make_unique<Animation>(window());
            m_spatialAnimation->setSpring(Motion::sheet());
            m_spatialAnimation->onUpdate = [this](double value) {
                const double from = m_spatialFrom;
                const double to = m_brandMode ? 1.0 : 0.0;
                setSpatialProgress(from + (to - from) * value);
            };
            m_spatialAnimation->onFinished = [this] { setSpatialProgress(m_brandMode ? 1.0 : 0.0); };

            m_effectsAnimation = std::make_unique<Animation>(window());
            m_effectsAnimation->setSpring(Motion::fade());
            m_effectsAnimation->onUpdate = [this](double value) {
                const double from = m_effectsFrom;
                const double to = m_brandMode ? 1.0 : 0.0;
                setEffectsProgress(from + (to - from) * value);
            };
            m_effectsAnimation->onFinished = [this] { setEffectsProgress(m_brandMode ? 1.0 : 0.0); };
        }
        m_spatialFrom = m_spatialProgress;
        m_effectsFrom = m_effectsProgress;
        m_spatialAnimation->start();
        m_effectsAnimation->start();
    }
    */

    enum class Phase
    {
        Solo,
        Forward,
        Brand,
        FadeOut,
        FadeIn,
    };

    static constexpr std::chrono::milliseconds kSoloHold{1200};
    static constexpr std::chrono::milliseconds kBrandHold{2800};
    static constexpr std::chrono::milliseconds kForwardSpatialDuration{1150};
    static constexpr std::chrono::milliseconds kForwardEffectsDuration{850};
    static constexpr std::chrono::milliseconds kFadeOutDuration{360};
    static constexpr std::chrono::milliseconds kFadeInDuration{420};

    void startAutoCycle()
    {
        if (m_started || !window())
            return;
        m_started = true;
        m_phase = Phase::Solo;
        setSpatialProgress(0);
        setEffectsProgress(0);
        setWallpaperOpacity(1);
        scheduleHold(kSoloHold, [this] { startForward(); });
    }

    void scheduleHold(std::chrono::milliseconds delay, std::function<void()> next)
    {
        m_holdAnimation = std::make_unique<Animation>(window());
        m_holdAnimation->setDuration(delay);
        m_holdAnimation->setEasing(Animation::Easing::Linear);
        m_holdAnimation->onFinished = std::move(next);
        m_holdAnimation->start();
    }

    void startForward()
    {
        if (!window())
            return;
        m_phase = Phase::Forward;
        m_brandMode = true;
        m_spatialSettled = false;
        m_effectsSettled = false;
        if (!m_spatialAnimation) {
            // The forward move is deliberately slower and finer: both axes use
            // a smooth non-linear ease-in-out, with the fade settling a little
            // before the larger spatial move.
            m_spatialAnimation = std::make_unique<Animation>(window());
            m_spatialAnimation->setDuration(kForwardSpatialDuration);
            m_spatialAnimation->setEasing(Animation::Easing::InOutCubic);
            m_spatialAnimation->onUpdate = [this](double value) {
                setSpatialProgress(m_spatialFrom + (1.0 - m_spatialFrom) * value);
            };
            m_spatialAnimation->onFinished = [this] {
                setSpatialProgress(1.0);
                if (!m_spatialSettled) {
                    m_spatialSettled = true;
                    forwardMaybeFinished();
                }
            };

            m_effectsAnimation = std::make_unique<Animation>(window());
            m_effectsAnimation->setDuration(kForwardEffectsDuration);
            m_effectsAnimation->setEasing(Animation::Easing::InOutCubic);
            m_effectsAnimation->onUpdate = [this](double value) {
                setEffectsProgress(m_effectsFrom + (1.0 - m_effectsFrom) * value);
            };
            m_effectsAnimation->onFinished = [this] {
                setEffectsProgress(1.0);
                if (!m_effectsSettled) {
                    m_effectsSettled = true;
                    forwardMaybeFinished();
                }
            };
        }
        m_spatialFrom = m_spatialProgress;
        m_effectsFrom = m_effectsProgress;
        m_spatialAnimation->start();
        m_effectsAnimation->start();
    }

    void forwardMaybeFinished()
    {
        if (!m_spatialSettled || !m_effectsSettled)
            return;
        m_phase = Phase::Brand;
        scheduleHold(kBrandHold, [this] { startFadeOut(); });
    }

    void startFadeOut()
    {
        if (!window())
            return;
        m_phase = Phase::FadeOut;
        m_fadeOutAnimation = std::make_unique<Animation>(window());
        m_fadeOutAnimation->setDuration(kFadeOutDuration);
        m_fadeOutAnimation->setEasing(Animation::Easing::InOutCubic);
        m_fadeOutAnimation->onUpdate = [this](double value) {
            const double remaining = 1.0 - value;
            setEffectsProgress(remaining);
            setWallpaperOpacity(remaining);
        };
        m_fadeOutAnimation->onFinished = [this] {
            setEffectsProgress(0);
            setWallpaperOpacity(0);
            setSpatialProgress(0);
            m_brandMode = false;
            startFadeIn();
        };
        m_fadeOutAnimation->start();
    }

    void startFadeIn()
    {
        if (!window())
            return;
        m_phase = Phase::FadeIn;
        m_fadeInAnimation = std::make_unique<Animation>(window());
        m_fadeInAnimation->setDuration(kFadeInDuration);
        m_fadeInAnimation->setEasing(Animation::Easing::InOutCubic);
        m_fadeInAnimation->onUpdate = [this](double value) { setWallpaperOpacity(value); };
        m_fadeInAnimation->onFinished = [this] {
            setWallpaperOpacity(1);
            m_phase = Phase::Solo;
            scheduleHold(kSoloHold, [this] { startForward(); });
        };
        m_fadeInAnimation->start();
    }

    void setWallpaperOpacity(double opacity)
    {
        m_wallpaperOpacity = std::clamp(opacity, 0.0, 1.0);
        applyProgress();
    }

    void setSpatialProgress(double progress)
    {
        // A spatial spring may pass its target slightly and settle back.
        m_spatialProgress = std::clamp(progress, -0.05, 1.05);
        applyProgress();
    }

    void setEffectsProgress(double progress)
    {
        // Opacity and visibility never overshoot.
        m_effectsProgress = std::clamp(progress, 0.0, 1.0);
        applyProgress();
    }

    void applyProgress()
    {
        const double effects = m_effectsProgress;
        const bool brandVisible = effects > 0;
        for (View* part : {static_cast<View*>(m_brand), static_cast<View*>(m_logo),
                           static_cast<View*>(m_rule)}) {
            part->setVisible(brandVisible);
            part->setOpacity(effects);
        }
        m_wallpaper->setVisible(m_wallpaperOpacity > 0);
        m_wallpaper->setOpacity(m_wallpaperOpacity);

        const double width = geometry().width;
        const double height = geometry().height;
        if (width <= 0 || height <= 0)
            return;

        const double rowX = rounding::centeredStart(width, kBrandRowWidth);
        const double rowTop = rounding::centeredStart(height, kBrandWallpaperHeight);
        const RectF logoRect{rowX, rowTop + (kBrandWallpaperHeight - kLogoHeight) / 2,
                             kLogoWidth, kLogoHeight};
        const RectF ruleRect{rowX + kLogoWidth + metrics::xl,
                             rowTop + (kBrandWallpaperHeight - kRuleHeight) / 2, 1, kRuleHeight};
        const RectF brandWallpaper{rowX + kLogoWidth + metrics::xl + 1 + metrics::xl,
                                   rowTop, kBrandWallpaperWidth, kBrandWallpaperHeight};
        const RectF soloWallpaper{rounding::centeredStart(width, kWallpaperWidth),
                                  rounding::centeredStart(height, kWallpaperHeight),
                                  kWallpaperWidth, kWallpaperHeight};

        const double spatial = m_spatialProgress;
        const auto mix = [spatial](double from, double to) {
            return from + (to - from) * spatial;
        };
        const RectF wallpaper{mix(soloWallpaper.x, brandWallpaper.x),
                              mix(soloWallpaper.y, brandWallpaper.y),
                              mix(soloWallpaper.width, brandWallpaper.width),
                              mix(soloWallpaper.height, brandWallpaper.height)};

        m_brand->setGeometry(localRect());
        m_logo->setGeometry(logoRect);
        m_rule->setGeometry(ruleRect);
        m_wallpaper->setGeometry(wallpaper);
    }

    Card* m_brand = nullptr;
    Picture* m_logo = nullptr;
    VerticalRule* m_rule = nullptr;
    WallpaperThumbnail* m_wallpaper = nullptr;
    std::string m_logoPath;
    bool m_brandMode = false;
    bool m_pressed = false;
    double m_spatialProgress = 0;
    double m_effectsProgress = 0;
    double m_spatialFrom = 0;
    double m_effectsFrom = 0;
    double m_wallpaperOpacity = 1;
    bool m_started = false;
    bool m_spatialSettled = false;
    bool m_effectsSettled = false;
    Phase m_phase = Phase::Solo;
    std::unique_ptr<Animation> m_spatialAnimation;
    std::unique_ptr<Animation> m_effectsAnimation;
    std::unique_ptr<Animation> m_holdAnimation;
    std::unique_ptr<Animation> m_fadeOutAnimation;
    std::unique_ptr<Animation> m_fadeInAnimation;
};

// One fact in an information grid: a monochrome glyph without a background,
// the key beneath it, then its value in secondary text.
class InfoCell : public View
{
public:
    InfoCell(std::string key, std::string value, std::string icon = {})
    {
        setName("about:info-cell");
        // The grid has equal columns; a cell fills what the grid gives it.
        setLayoutHints({.fillWidth = true, .preferredWidth = 1});
        if (!icon.empty()) {
            m_icon = addChild<Picture>(std::move(icon));
            m_icon->setTint(withAlpha(ColorId::Text, 0.72));
        }
        m_key = addChild<Label>(std::move(key));
        m_key->setColor(ColorId::Text);
        m_key->setFontSize(metrics::points(10));
        m_key->setWeight(500);
        m_key->setWrap(true);
        m_value = addChild<Label>(std::move(value));
        m_value->setColor(ColorId::DisabledText);
        m_value->setWrap(true);
        m_value->setFontSize(metrics::points(9));
    }

protected:
    void layout() override
    {
        const double width = geometry().width;
        double y = 0;
        if (m_icon) {
            m_icon->setGeometry({0, 0, kIconSize, kIconSize});
            y += kIconSize + metrics::s;
        }
        const double keyHeight = m_key->heightForWidth(width);
        m_key->setGeometry({0, y, width, keyHeight});
        y += keyHeight + metrics::xxs;
        m_value->setGeometry({0, y, width, m_value->heightForWidth(width)});
    }

    // The grid measures a row at the width it has to fill, so this is what
    // decides the cell's height, not sizeHint(): before layout there is no
    // width to wrap the value at.
    double heightForWidth(double width) const override
    {
        const double icon = m_icon ? kIconSize + metrics::s : 0;
        return icon + m_key->heightForWidth(width) + metrics::xxs + m_value->heightForWidth(width);
    }

private:
    static constexpr double kIconSize = 20;

    Picture* m_icon = nullptr;
    Label* m_key;
    Label* m_value;
};

// A quiet rule between the software and hardware groups of the system card.
class Divider : public View
{
protected:
    void paint(Painter& painter) override
    {
        painter.fillRect({0, 0, geometry().width, 1}, Theme::current().disabledText.withAlpha(0.16));
    }
};

// A small line of text that behaves as a link.
class TextLink : public View
{
public:
    explicit TextLink(std::string text)
    {
        m_label = addChild<Label>(std::move(text));
        m_label->setFontSize(metrics::points(9));
        m_label->setColor(ColorId::Highlight);
        setCursorShape(CursorShape::Pointer);
    }

    std::function<void()> onClicked;

    SizeF sizeHint() const override { return m_label->sizeHint(); }
    bool acceptsPointer() const override { return true; }

protected:
    void layout() override
    {
        m_label->setGeometry({0, 0, geometry().width, m_label->heightForWidth(geometry().width)});
    }

    void pointerPress(const PointerEvent& event) override
    {
        if (event.button == MouseButton::Left)
            m_pressed = true;
    }

    void pointerRelease(const PointerEvent& event) override
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        if (localRect().contains(event.position) && onClicked)
            onClicked();
    }

private:
    Label* m_label = nullptr;
    bool m_pressed = false;
};

// The host name systemd accepts: letters, digits, hyphen-separated labels,
// dots between labels, at most 63 characters for the kernel's own name.
bool validHostName(const std::string &name)
{
    if (name.empty() || name.size() > 63)
        return false;
    int labelLength = 0;
    bool hyphen = false;
    for (const char c : name) {
        const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (alpha || (c >= '0' && c <= '9')) {
            ++labelLength;
            hyphen = false;
        } else if (c == '-') {
            if (labelLength == 0)
                return false;
            ++labelLength;
            hyphen = true;
        } else if (c == '.') {
            if (labelLength == 0 || hyphen)
                return false;
            labelLength = 0;
            hyphen = false;
        } else {
            return false;
        }
    }
    return labelLength > 0 && !hyphen;
}

std::string trimmedHostName(std::string value)
{
    const auto first = value.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    const auto last = value.find_last_not_of(" \t");
    return value.substr(first, last - first + 1);
}

// Renames the machine through systemd's hostnamed; polkit asks for
// authorization, and the dialog stays open until the bus answers.
class EditHostnameDialog : public FormDialog
{
public:
    EditHostnameDialog(SettingsWindow& parent, const std::string& current,
                       std::function<void(std::string)> changed)
        : FormDialog(parent, tr("Change computer name"), 420)
        , m_changed(std::move(changed))
        , m_alive(std::make_shared<char>())
    {
        content()->addChild<Label>(tr("A computer name identifies this machine on the network."));
        m_field = content()->addChild<TextField>(current);
        m_field->setPlaceholder(tr("Computer name"));
        m_field->setMaximumLength(63);
        m_field->setLayoutHints({.fillWidth = true});
        m_field->onAccepted = [this] { save(); };

        Label* hint = content()->addChild<Label>(
                tr("Letters, numbers, hyphens and dots only; 1–63 characters."));
        hint->setWrap(true);
        hint->setColor(ColorId::DisabledText);
        hint->setLayoutHints({.fillWidth = true});

        m_error = content()->addChild<Label>();
        m_error->setWrap(true);
        m_error->setLayoutHints({.fillWidth = true});
        m_error->setVisible(false);
        m_field->onTextChanged = [this] {
            if (!m_waiting) {
                m_error->setText({});
                m_error->setVisible(false);
            }
            update();
        };

        RowLayout* buttons = addButtonRow();
        m_cancel = buttons->addChild<DialogButton>(tr("Cancel"));
        m_cancel->onClicked = [this] { requestClose(); };
        m_save = buttons->addChild<DialogButton>(tr("Save"), true);
        m_save->onClicked = [this] { save(); };

        canClose = [this] { return !m_waiting; };
        onShown = [this] { m_field->setFocus(); };
        update();
    }

private:
    void update()
    {
        const bool valid = validHostName(trimmedHostName(m_field->text()));
        m_save->setEnabled(!m_waiting && valid);
        m_cancel->setEnabled(!m_waiting);
        m_field->setEnabled(!m_waiting);
    }

    void save()
    {
        if (m_waiting)
            return;
        const std::string name = trimmedHostName(m_field->text());
        if (!validHostName(name)) {
            showError(tr("That is not a valid computer name."));
            return;
        }
        m_field->setText(name);
        m_waiting = true;
        update();
        m_error->setVisible(false);

        base::dbus::Connection* bus = base::dbus::Connection::system(base::EventLoop::current());
        if (!bus) {
            fail(tr("The computer name could not be changed."));
            return;
        }
        auto proxy = std::make_shared<base::dbus::Proxy>(bus, "org.freedesktop.hostname1",
                                                         "/org/freedesktop/hostname1",
                                                         "org.freedesktop.hostname1");
        proxy->setInteractiveAuthorizationAllowed(true);
        proxy->setTimeout(std::chrono::seconds(120));
        m_pending = proxy->callAsync(
                "SetStaticHostname",
                [this, alive = std::weak_ptr<char>(m_alive), proxy, name](const base::dbus::Reply& reply) {
                    if (alive.expired())
                        return;
                    if (reply.isError()) {
                        fail(tr("The computer name could not be changed."));
                        return;
                    }
                    if (m_changed)
                        m_changed(name);
                    close();
                },
                name, true);
    }

    void showError(const std::string& message)
    {
        m_error->setText(message);
        m_error->setVisible(!message.empty());
        if (!m_waiting)
            update();
    }

    void fail(const std::string& message)
    {
        m_waiting = false;
        showError(message);
    }

    std::function<void(std::string)> m_changed;
    std::shared_ptr<char> m_alive;
    TextField* m_field = nullptr;
    Label* m_error = nullptr;
    DialogButton* m_cancel = nullptr;
    DialogButton* m_save = nullptr;
    base::dbus::PendingCall m_pending;
    bool m_waiting = false;
};

// The fuller report behind System's "More system information": the same
// facts as the page plus the kernel build, uptime, session and firmware.
class SystemDetailsDialog : public FormDialog
{
public:
    explicit SystemDetailsDialog(SettingsWindow& parent)
        : FormDialog(parent, tr("System details"), 520)
    {
        addGroup(tr("Device"), {
                {tr("PC Name"), about::hostName()},
                {tr("OS Version"), about::prettyProductName()},
                {tr("Computer Model"), about::computerModel()},
        });
        addGroup(tr("Software"), {
                {tr("Debian Version"), about::debianVersion()},
                {tr("Linux Kernel Version"), "Linux " + about::kernelVersion()},
                {tr("Kernel Build"), about::kernelBuild()},
                {tr("Aurora Version"), about::auroraVersion()},
                {tr("System Type"), about::architecture()},
                {tr("Session"), about::sessionType()},
                {tr("Uptime"), about::uptime()},
        });
        addGroup(tr("Hardware"), {
                {tr("CPU"), about::processor()},
                {tr("RAM"), about::memorySize()},
                {tr("Disk"), about::internalStorage()},
                {tr("Firmware"), about::firmwareVersion()},
        });

        RowLayout* buttons = addButtonRow();
        DialogButton* close = buttons->addChild<DialogButton>(tr("Close"));
        close->onClicked = [this] { requestClose(); };
    }

private:
    void addGroup(const std::string& title, std::vector<std::pair<std::string, std::string>> entries)
    {
        entries.erase(std::remove_if(entries.begin(), entries.end(),
                                     [](const auto& entry) { return entry.second.empty(); }),
                      entries.end());
        if (entries.empty())
            return;

        content()->addChild<SectionLabel>(title)->setLayoutHints({.fillWidth = true});
        GridLayout* grid = content()->addChild<GridLayout>(2);
        grid->setLayoutHints({.fillWidth = true});
        grid->setColumnSpacing(metrics::xl);
        grid->setRowSpacing(metrics::m);
        for (const auto& [key, value] : entries)
            grid->addChild<InfoCell>(key, value);
    }
};

class AboutPage : public Page
{
public:
    explicit AboutPage(SettingsWindow& window)
        : Page(window, tr("About"))
    {
        addHero();
        addIdentity();
        addSummary();
        addHardware();
        addActions();
    }

private:
    // The centred hero: the current wallpaper, the machine's model name and
    // the real OS/kernel line. Every other fact appears once elsewhere on the
    // page, so the summary cards and grid carry the remaining system details.
    void addHero()
    {
        ColumnLayout* hero = content()->addChild<ColumnLayout>();
        hero->setName("about:hero");
        hero->setSpacing(metrics::s);
        LayoutHints heroHints;
        heroHints.fillWidth = true;
        heroHints.margins.top = metrics::s;
        hero->setLayoutHints(heroHints);

        hero->addChild<HeroArtwork>(m_appearance.wallpaper());

        const std::string model = about::computerModel();
        Label* titleLabel = hero->addChild<Label>(model.empty() ? tr("Computer") : model);
        titleLabel->setName("about:hero-title");
        titleLabel->setFontSize(metrics::points(19));
        titleLabel->setWeight(700);
        titleLabel->setTextAlignment(Label::TextAlignment::Center);
        titleLabel->setWrap(true);
        titleLabel->setMaximumLineCount(2);
        LayoutHints titleHints;
        titleHints.fillWidth = true;
        titleLabel->setLayoutHints(titleHints);

        std::string subtitle = about::prettyProductName();
        const std::string kernel = about::kernelVersion();
        if (!kernel.empty())
            subtitle += (subtitle.empty() ? "Linux " : " · Linux ") + kernel;
        if (subtitle.empty())
            subtitle = about::hostName();
        if (!subtitle.empty()) {
            Label* subtitleLabel = hero->addChild<Label>(std::move(subtitle));
            subtitleLabel->setName("about:hero-subtitle");
            subtitleLabel->setFontSize(metrics::points(10));
            subtitleLabel->setColor(ColorId::DisabledText);
            subtitleLabel->setTextAlignment(Label::TextAlignment::Center);
            subtitleLabel->setElide(Label::Elide::Right);
            LayoutHints subtitleHints;
            subtitleHints.fillWidth = true;
            subtitleLabel->setLayoutHints(subtitleHints);
        }
    }

    void addIdentity()
    {
        Section* section = content()->addChild<Section>(tr("Device"));
        Card* card = section->addChild<Card>(Card::Style::List);
        m_pcName = card->addChild<InfoRow>(tr("PC Name"), about::hostName());
        m_pcName->setName("about:pc-name");
        IconButton* edit = m_pcName->addContent<IconButton>(dataPath("images/edit.svg"), 18);
        edit->setName("about:edit-pc-name");
        edit->setLayoutHints({.preferredWidth = 18, .preferredHeight = 18});
        edit->setColor(ColorId::Text);
        edit->setOpacity(0.65);
        edit->setToolTip(tr("Edit computer name"));
        edit->onClicked = [this] { editHostName(); };
    }

    void editHostName()
    {
        if (m_hostnameDialog)
            return;
        m_hostnameDialog = std::make_unique<EditHostnameDialog>(
                settingsWindow(), about::hostName(), [this](std::string name) {
                    if (m_pcName)
                        m_pcName->setValue(std::move(name));
                });
        m_hostnameDialog->onClosed = [this] {
            // Lets the dialog finish the event that closed it before it goes.
            std::shared_ptr<EditHostnameDialog> closing(m_hostnameDialog.release());
            base::EventLoop::current()->post([closing] {});
        };
        m_hostnameDialog->show();
    }

    // Three at-a-glance cards: the system name and version, Aurora and
    // Debian, each with its own product mark. They are the highlights; the
    // grid below keeps the remaining hardware and software facts.
    void addSummary()
    {
        Section* section = content()->addChild<Section>(tr("System Information"));
        GridLayout* grid = section->addChild<GridLayout>(3);
        grid->setName("about:summary-grid");
        grid->setLayoutHints({.fillWidth = true});
        grid->setColumnSpacing(metrics::m);
        grid->setRowSpacing(metrics::m);

        const auto addCard = [grid](std::string title, std::string subtitle, std::string iconPath,
                                    std::string iconName, std::string titleName, std::string subtitleName) {
            Card* card = grid->addChild<Card>(Card::Style::Padded);
            card->setName("about:summary-card");
            card->setPadding({metrics::l, metrics::m, metrics::l, metrics::m});
            card->setSpacing(metrics::s);
            card->setLayoutHints({.fillWidth = true, .fillHeight = true, .preferredWidth = 1});

            View* icon = nullptr;
            if (iconPath.ends_with(".png")) {
                ImageView* image = card->addChild<ImageView>(std::move(iconPath));
                image->setFillMode(ImageView::FillMode::PreserveAspectFit);
                image->setCornerRadius(7);
                image->setSourceSize({32, 32});
                icon = image;
            } else {
                icon = card->addChild<Picture>(std::move(iconPath));
            }
            icon->setName(std::move(iconName));
            LayoutHints iconHints;
            iconHints.preferredWidth = 32;
            iconHints.preferredHeight = 32;
            iconHints.alignment = Alignment::Start;
            icon->setLayoutHints(iconHints);

            Label* titleLabel = card->addChild<Label>(std::move(title));
            titleLabel->setName(std::move(titleName));
            titleLabel->setFontSize(metrics::points(11));
            titleLabel->setWeight(600);
            titleLabel->setWrap(true);
            titleLabel->setMaximumLineCount(2);
            titleLabel->setLayoutHints({.fillWidth = true});
            Label* subtitleLabel = card->addChild<Label>(std::move(subtitle));
            subtitleLabel->setName(std::move(subtitleName));
            subtitleLabel->setFontSize(metrics::points(9));
            subtitleLabel->setColor(ColorId::DisabledText);
            subtitleLabel->setElide(Label::Elide::Right);
            subtitleLabel->setLayoutHints({.fillWidth = true});
        };

        const auto orUnknown = [](std::string value) {
            return value.empty() ? tr("Unknown") : value;
        };
        addCard(orUnknown(about::systemName()), orUnknown(about::systemVersion()),
                dataPath("images/logo-notext.svg"), "about:system-icon",
                "about:system-name", "about:system-version");
        addCard(orUnknown(about::auroraVersion()), tr("Aurora Version"),
                dataPath("images/aurora.png"), "about:aurora-icon",
                "about:aurora-version-label", "about:aurora-version");
        addCard(orUnknown(about::debianVersion()), tr("Debian Version"),
                dataPath("images/debian.svg"), "about:debian-icon",
                "about:debian-version", "about:debian-version-label");
    }

    // Hardware and software facts share one rounded card, each in an equal
    // column with a monochrome icon, split by a quiet rule. The computer
    // model stays in the hero, the kernel version in its subtitle, and the
    // OS, Aurora and Debian versions in the summary cards, so the grid
    // carries the remaining hardware and software facts.
    void addHardware()
    {
        Section* section = content()->addChild<Section>(tr("Hardware Information"));
        Card* card = section->addChild<Card>(Card::Style::Padded);
        card->setName("about:hardware-card");
        ColumnLayout* groups = card->addChild<ColumnLayout>();
        groups->setSpacing(metrics::l);
        groups->setLayoutHints({.fillWidth = true});

        struct Cell
        {
            std::string key;
            std::string value;
            std::string icon;
        };
        std::vector<Cell> hardware;
        if (!about::processor().empty())
            hardware.push_back({tr("CPU"), about::processor(), dataPath("images/info/cpu.svg")});
        if (!about::memorySize().empty())
            hardware.push_back({tr("RAM"), about::memorySize(), dataPath("images/info/memory.svg")});
        if (!about::internalStorage().empty())
            hardware.push_back({tr("Disk"), about::internalStorage(), dataPath("images/info/disk.svg")});
        if (!hardware.empty()) {
            GridLayout* grid = groups->addChild<GridLayout>(int(hardware.size()));
            grid->setName("about:hardware-grid");
            grid->setLayoutHints({.fillWidth = true});
            grid->setColumnSpacing(metrics::l);
            grid->setRowSpacing(metrics::l);
            for (const Cell& cell : hardware)
                grid->addChild<InfoCell>(cell.key, cell.value, cell.icon);
        }

        const std::string architecture = about::architecture();
        const std::string kernelBuild = about::kernelBuild();
        const int softwareColumns = (architecture.empty() ? 0 : 1) + (kernelBuild.empty() ? 0 : 1);
        if (!hardware.empty())
            groups->addChild<Divider>()->setLayoutHints({.fillWidth = true, .preferredHeight = 1});

        GridLayout* software = groups->addChild<GridLayout>(std::max(1, softwareColumns));
        software->setName("about:software-grid");
        software->setLayoutHints({.fillWidth = true});
        software->setColumnSpacing(metrics::l);
        software->setRowSpacing(metrics::l);
        if (!architecture.empty())
            software->addChild<InfoCell>(tr("System Type"), architecture, dataPath("images/info/system.svg"));
        if (!kernelBuild.empty())
            software->addChild<InfoCell>(tr("Kernel Build"), kernelBuild, dataPath("images/info/kernel.svg"));

        TextLink* more = section->addChild<TextLink>(tr("More system information"));
        more->setName("about:more-info");
        LayoutHints moreHints;
        moreHints.margins.left = metrics::cardHorizontalPadding;
        more->setLayoutHints(moreHints);
        more->onClicked = [this] { openDetails(); };
    }

    void openDetails()
    {
        if (m_detailsDialog)
            return;
        m_detailsDialog = std::make_unique<SystemDetailsDialog>(settingsWindow());
        m_detailsDialog->onClosed = [this] {
            std::shared_ptr<SystemDetailsDialog> closing(m_detailsDialog.release());
            base::EventLoop::current()->post([closing] {});
        };
        m_detailsDialog->show();
    }

    void addActions()
    {
        Card* licensesCard = content()->addChild<Card>(Card::Style::List);
        licensesCard->setName("about:licenses-card");
        NavigationItem* licenses = licensesCard->addChild<NavigationItem>(tr("Open-Source Licenses"));
        licenses->setName("about:licenses");
        licenses->onClicked = [this] { settingsWindow().pushPage("licenses"); };

        m_copy = content()->addChild<StandardButton>(tr("Copy System Information"));
        m_copy->setName("about:copy-info");
        m_copy->onClicked = [this] {
            Clipboard::setText(systemInformation());
            m_copy->setText(tr("Copied"));
            m_copyReset.start();
        };
        m_copyReset.setSingleShot(true);
        m_copyReset.setInterval(std::chrono::milliseconds(1600));
        m_copyReset.onTimeout = [this] {
            if (m_copy)
                m_copy->setText(tr("Copy System Information"));
        };
    }

    std::string systemInformation() const
    {
        std::string text = about::prettyProductName() + "\n";
        const auto line = [&text](const std::string& key, const std::string& value) {
            if (!value.empty())
                text += key + ": " + value + "\n";
        };
        line(tr("PC Name"), about::hostName());
        line(tr("Computer Model"), about::computerModel());
        line(tr("Debian Version"), about::debianVersion());
        line(tr("Linux Kernel Version"), about::kernelVersion());
        line(tr("Aurora Version"), about::auroraVersion());
        line(tr("System Type"), about::architecture());
        line(tr("CPU"), about::processor());
        line(tr("RAM"), about::memorySize());
        line(tr("Disk"), about::internalStorage());
        return text;
    }

    InfoRow* m_pcName = nullptr;
    std::unique_ptr<EditHostnameDialog> m_hostnameDialog;
    std::unique_ptr<SystemDetailsDialog> m_detailsDialog;
    StandardButton* m_copy = nullptr;
    base::Timer m_copyReset;
    Lingmo::appearance::Appearance m_appearance;
};

} // namespace

static const PageRegistration registration("about", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<AboutPage>(window);
});

} // namespace settings
