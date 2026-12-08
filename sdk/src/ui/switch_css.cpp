// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/switch_css.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ui/geometry.h"
#include "ui/image.h"
#include "ui/painter.h"
#include "ui/theme.h"

#ifdef LINGMO_SDK_HAS_GRAPHICS

#include "lingmo/graphics/canvas.h"
#include "lingmo/graphics/controls.h"
#include "lingmo/graphics/icon.h"
#include "lingmo/graphics/style_context.h"
#include "lingmo/graphics/style_sheet.h"

#include "ui/frame_client.h"
#include "ui/window.h"

namespace rg = Lingmo::render;

using Lingmo::ui::Color;
using Lingmo::ui::Theme;

namespace
{

std::string readFile(const std::string& path)
{
    std::ifstream file(path);
    if (!file)
        return {};
    std::ostringstream contents;
    contents << file.rdbuf();
    return contents.str();
}

// 主题来自 lingmo-graphics 的安装目录；开发时可用环境变量覆盖。
const std::string& loadTheme()
{
    static const std::string css = [] {
        std::vector<std::string> candidates;
        if (const char* path = std::getenv("LINGMO_SDK_THEME"))
            candidates.emplace_back(path);
#ifdef LINGMO_SDK_GRAPHICS_THEME
        candidates.emplace_back(LINGMO_SDK_GRAPHICS_THEME);
#endif
        candidates.emplace_back("/usr/share/lingmo-graphics/themes/material-you.css");
        candidates.emplace_back("/usr/local/share/lingmo-graphics/themes/material-you.css");
        for (const std::string& path : candidates) {
            std::string contents = readFile(path);
            if (!contents.empty())
                return contents;
        }
        return std::string{};
    }();
    return css;
}

bool hasSwitchRule(const rg::StyleSheet& sheet)
{
    for (const rg::Rule& rule : sheet.rules()) {
        for (const rg::Selector& selector : rule.selectors) {
            if (selector.type() == "Switch")
                return true;
        }
    }
    return false;
}

// 解析一次主题，所有开关共用；没有可用主题时返回空。
std::shared_ptr<const rg::StyleSheet> themeSheet()
{
    static const std::shared_ptr<const rg::StyleSheet> sheet = [] {
        const std::string css = loadTheme();
        if (css.empty())
            return std::shared_ptr<const rg::StyleSheet>{};
        const rg::ParseResult parsed = rg::StyleSheet::parse(css);
        if (!parsed.ok() || !hasSwitchRule(parsed.sheet))
            return std::shared_ptr<const rg::StyleSheet>{};
        return std::make_shared<const rg::StyleSheet>(parsed.sheet);
    }();
    return sheet;
}

Color mix(Color a, Color b, double t)
{
    const auto channel = [t](std::uint8_t from, std::uint8_t to) {
        return std::uint8_t(std::lround(double(from) + (double(to) - from) * t));
    };
    return {channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), 255};
}

double linearChannel(std::uint8_t value)
{
    const double channel = double(value) / 255.0;
    return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
}

double luminance(Color color)
{
    return 0.2126 * linearChannel(color.r) + 0.7152 * linearChannel(color.g) + 0.0722 * linearChannel(color.b);
}

// 强调色上的文字保持可读；对比不足时退回黑或白。
Color onColor(Color background, Color preferred)
{
    const double contrast = std::abs(luminance(background) - luminance(preferred));
    if (contrast >= 0.35)
        return preferred;
    return luminance(background) > 0.45 ? Color::rgb(0x1B1B1F) : Color::rgb(0xFFFFFF);
}

std::string hex(Color color)
{
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", color.r, color.g, color.b);
    return buffer;
}

std::map<std::string, std::string> accentVariables(const Theme& theme, bool dark)
{
    const Color accent = theme.highlight;
    const Color primary = dark ? mix(accent, Color::rgb(0xFFFFFF), 0.55) : accent;
    const Color onPrimary =
            dark ? mix(accent, Color::rgb(0x000000), 0.72) : onColor(primary, theme.highlightedText);
    return {
            {"--primary", hex(primary)},
            {"--on-primary", hex(onPrimary)},
    };
}

} // namespace

#endif // LINGMO_SDK_HAS_GRAPHICS

namespace Lingmo::ui
{

#ifdef LINGMO_SDK_HAS_GRAPHICS

class SwitchCssRenderer::Impl
{
public:
    class Ticker : public FrameClient
    {
    public:
        Ticker(Window* window, Impl* impl)
            : FrameClient(window)
            , m_impl(impl)
        {
        }

        void start()
        {
            m_lastFrameNs = 0;
            startTicking();
        }

        void stop()
        {
            stopTicking();
            m_lastFrameNs = 0;
        }

    protected:
        void tick(std::uint64_t frameTimeNs) override
        {
            if (m_lastFrameNs == 0)
                m_lastFrameNs = frameTimeNs;
            const double seconds = double(frameTimeNs - m_lastFrameNs) / 1e9;
            m_lastFrameNs = frameTimeNs;
            m_impl->advance(seconds);
        }

    private:
        Impl* m_impl = nullptr;
        std::uint64_t m_lastFrameNs = 0;
    };

    std::shared_ptr<const rg::StyleSheet> sheet;
    std::unique_ptr<rg::StyleContext> context;
    std::unique_ptr<rg::Switch> widget;
    std::unique_ptr<Ticker> ticker;
    Image image;
    Window* window = nullptr;
    std::function<void()> invalidate;
    std::string icon;
    std::string checkedIcon;
    double width = 0;
    double height = 0;
    std::uint64_t themeGeneration = 0;
    bool dark = false;
    bool dirty = true;
    bool checked = false;
    bool hovered = false;
    bool pressed = false;

    std::map<std::string, std::string> variables(const RectF& rect) const
    {
        std::map<std::string, std::string> vars = accentVariables(Theme::current(), dark);
        const int w = std::max(1, int(std::lround(rect.width)));
        const int h = std::max(1, int(std::lround(rect.height)));
        vars["--switch-track-width"] = std::to_string(w) + "px";
        vars["--switch-track-height"] = std::to_string(h) + "px";
        vars["--switch-thumb-size"] = std::to_string(std::max(8, h - 4)) + "px";
        return vars;
    }

    void rebuild(const RectF& rect)
    {
        if (ticker)
            ticker->stop();
        width = rect.width;
        height = rect.height;
        context = std::make_unique<rg::StyleContext>(*sheet, dark, variables(rect));

        auto control = std::make_unique<rg::Switch>();
        if (!icon.empty()) {
            control->setIcon(rg::iconFromName(icon));
            if (!checkedIcon.empty())
                control->setCheckedIcon(rg::iconFromName(checkedIcon));
        }
        control->setBounds({0, 0, width, height});
        control->setContext(context.get());
        control->setState("checked", checked);
        control->setState("hover", hovered);
        control->setState("active", pressed);
        widget = std::move(control);
        dirty = true;
    }

    void syncTheme(const RectF& rect)
    {
        const Theme& current = Theme::current();
        const std::uint64_t generation = Theme::generation();
        if (context && generation == themeGeneration)
            return;
        themeGeneration = generation;
        dark = current.darkMode;
        if (context)
            rebuild(rect);
    }

    void render()
    {
        if (!widget || !context)
            return;
        const int w = std::max(1, int(std::lround(width)));
        const int h = std::max(1, int(std::lround(height)));
        const double renderScale = window ? window->scale() : 1.0;
        rg::Canvas canvas(w, h, renderScale > 1.0 ? 2 : 3, renderScale);
        canvas.clear({0x00, 0x00, 0x00, 0x00});
        widget->paint(canvas);

        const rg::Image rendered = canvas.image();
        image = Image(rendered.width(), rendered.height());
        std::copy(rendered.pixels().begin(), rendered.pixels().end(), image.bits());
        dirty = false;
    }

    void ensureTicking()
    {
        if (!widget || !widget->isAnimating()) {
            if (ticker)
                ticker->stop();
            return;
        }
        if (!ticker) {
            if (!window)
                return;
            ticker = std::make_unique<Ticker>(window, this);
        }
        if (!ticker->isTicking())
            ticker->start();
    }

    void advance(double seconds)
    {
        if (!widget)
            return;
        widget->advance(seconds);
        dirty = true;
        if (invalidate)
            invalidate();
        if (!widget->isAnimating() && ticker)
            ticker->stop();
    }

    bool paint(Painter& painter, const RectF& rect, bool isChecked, bool isHovered, bool isPressed,
               bool enabled, Window* owner, const std::function<void()>& request)
    {
        if (!sheet)
            return false;
        window = owner;
        invalidate = request;
        if (!widget || std::abs(rect.width - width) > 0.5 || std::abs(rect.height - height) > 0.5)
            rebuild(rect);
        syncTheme(rect);

        checked = isChecked;
        hovered = isHovered;
        pressed = isPressed;
        widget->setState("checked", checked);
        widget->setState("hover", hovered);
        widget->setState("active", pressed);

        if (dirty)
            render();
        if (!image.isNull()) {
            painter.save();
            if (!enabled)
                painter.multiplyOpacity(0.5);
            painter.drawImage(image, rect);
            painter.restore();
        }
        ensureTicking();
        return true;
    }
};

std::unique_ptr<SwitchCssRenderer> SwitchCssRenderer::create()
{
    if (!themeSheet()) {
        static bool reported = false;
        if (!reported) {
            reported = true;
            std::fprintf(stderr, "lingmo-sdk: CSS switch theme unavailable; using the native switch\n");
        }
        return nullptr;
    }
    return std::unique_ptr<SwitchCssRenderer>(new SwitchCssRenderer());
}

void SwitchCssRenderer::setIcon(const char* icon, const char* checked)
{
    if (m_impl->icon == (icon ? icon : "") && m_impl->checkedIcon == (checked ? checked : ""))
        return;
    m_impl->icon = icon ? icon : "";
    m_impl->checkedIcon = checked ? checked : "";
    if (m_impl->widget)
        m_impl->rebuild({0, 0, m_impl->width, m_impl->height});
}

bool SwitchCssRenderer::paint(Painter& painter, const RectF& rect, bool checked, bool hovered, bool pressed,
                              bool enabled, Window* window, const std::function<void()>& invalidate)
{
    return m_impl->paint(painter, rect, checked, hovered, pressed, enabled, window, invalidate);
}

#else // LINGMO_SDK_HAS_GRAPHICS

class SwitchCssRenderer::Impl
{
};

std::unique_ptr<SwitchCssRenderer> SwitchCssRenderer::create()
{
    return nullptr;
}

void SwitchCssRenderer::setIcon(const char*, const char*)
{
}

bool SwitchCssRenderer::paint(Painter&, const RectF&, bool, bool, bool, bool, Window*,
                              const std::function<void()>&)
{
    return false;
}

#endif // LINGMO_SDK_HAS_GRAPHICS

SwitchCssRenderer::SwitchCssRenderer()
    : m_impl(std::make_unique<Impl>())
{
#ifdef LINGMO_SDK_HAS_GRAPHICS
    m_impl->sheet = themeSheet();
#endif
}

SwitchCssRenderer::~SwitchCssRenderer() = default;

} // namespace Lingmo::ui
