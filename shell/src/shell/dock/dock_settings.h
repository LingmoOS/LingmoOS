// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
#pragma once


#include <algorithm>
#include <cmath>
#include <string>

#include "base/signal.h"
#include "base/thread_pool.h"
#include "base/timer.h"

namespace Lingmo::Shell {

// The dock's [Dock] group of shell.conf: icon size, edge, visibility, glass
// tint and the minimized area. Missing keys are written with their
// defaults. Read on the file thread;
// the defaults stand until isReady().
class DockSettings
{
public:
    enum Direction {
        Left = 0,
        Bottom,
        Right,
    };

    enum Visibility {
        AlwaysShow = 0,
        AlwaysHide,
        IntellHide,
    };

    // The icon size the dock's metrics scale from.
    static constexpr int kBaseIconSize = 54;
    // The icon size of the efficient taskbar, where the bar is a full-width
    // strip rather than a floating dock. It is fixed at the smallest size;
    // the bar is read at a glance, not reached into.
    static constexpr int kTaskbarIconSize = 24;
    static constexpr int kMinTaskbarIconSize = 24;
    static constexpr int kMaxTaskbarIconSize = 48;

    // `path` is shell.conf.
    explicit DockSettings(std::string path);

    bool isReady() const { return m_ready; }

    bool efficientMode() const { return m_efficientMode; }
    void setEfficientMode(bool enabled);
    base::Signal<> efficientModeChanged;
    // The taskbar's height and the radius it rounds its top corners with.
    // 52 is the design baseline; the settings page may change it.
    static constexpr int kDefaultTaskbarHeight = 52;
    static constexpr int kMinTaskbarHeight = 40;
    static constexpr int kMaxTaskbarHeight = 96;
    int taskbarHeight() const { return m_taskbarHeight; }
    void setTaskbarHeight(int height);
    base::Signal<> taskbarHeightChanged;
    int taskbarRadius() const { return taskbarHeight() / 2; }
    // The plate's own fill opacity, 0.25 solid-ish to 1 opaque.
    double taskbarOpacity() const { return m_taskbarOpacity; }
    void setTaskbarOpacity(double opacity);
    base::Signal<> taskbarOpacityChanged;
    // The plate's blur, 0 to 1; the taskbar blurs more than the floating dock.
    double taskbarBlur() const { return m_taskbarBlur; }
    void setTaskbarBlur(double blur);
    base::Signal<> taskbarBlurChanged;
    // The dock's own magnification, reused by the taskbar's icons.
    bool taskbarMagnification() const { return m_taskbarMagnification; }
    void setTaskbarMagnification(bool enabled);
    base::Signal<> taskbarMagnificationChanged;
    enum TaskbarAlignment { AlignLeft = 0, AlignCenter = 1 };
    enum TaskbarSearch { SearchHidden = 0, SearchShown = 1 };
    // Where the taskbar's application group sits: at the launcher's right, or
    // centred on the bar. The status area keeps the right end either way.
    TaskbarAlignment taskbarAlignment() const { return m_taskbarAlignment; }
    void setTaskbarAlignment(TaskbarAlignment alignment);
    TaskbarSearch taskbarSearch() const { return m_taskbarSearch; }
    void setTaskbarSearch(TaskbarSearch search);
    // The taskbar's own icon size, independent of the dock's.
    int taskbarIconSize() const { return m_taskbarIconSize; }
    void setTaskbarIconSize(int size);
    base::Signal<> taskbarIconSizeChanged;
    // The taskbar's icons grow with the bar: the icon-size setting is the
    // value at the 52 px baseline height, and the height scales it from there.
    // Never taller than the strip: a 48 px icon in a 40 px bar would overflow.
    int iconSize() const
    {
        if (!m_efficientMode)
            return m_iconSize;
        const double scaled = double(m_taskbarIconSize) * m_taskbarHeight
                / double(kDefaultTaskbarHeight);
        return std::min(std::clamp(int(std::lround(scaled)), kMinTaskbarIconSize, kMaxTaskbarIconSize),
                        m_taskbarHeight - 8);
    }
    // Written once the size has stopped changing for a moment, as a slider
    // drags it.
    void setIconSize(int iconSize);
    Direction direction() const { return m_efficientMode ? Bottom : m_direction; }
    void setDirection(Direction direction);
    Visibility visibility() const { return m_efficientMode ? AlwaysShow : m_visibility; }
    void setVisibility(Visibility visibility);
    int edgeMargins() const { return m_efficientMode ? 0 : m_edgeMargins; }
    double glassTint() const { return m_glassTint; }
    // Clamped to 0..1; not a number is the default.
    void setGlassTint(double tint);
    bool minimizedArea() const { return !m_efficientMode && m_minimizedArea; }
    void setMinimizedArea(bool enabled);

    // The icons grow under the pointer, as macOS magnification.
    bool magnification() const { return !m_efficientMode && m_magnification; }
    void setMagnification(bool enabled);
    // The largest scale the pointer brings an icon to; 1 to 2.
    double magnificationFactor() const { return m_magnificationFactor; }
    void setMagnificationFactor(double factor);
    // An application that is starting hops a few times.
    bool bounceOnLaunch() const { return !m_efficientMode && m_bounceOnLaunch; }
    void setBounceOnLaunch(bool enabled);

    base::Signal<> ready;
    base::Signal<> iconSizeChanged;
    base::Signal<> directionChanged;
    base::Signal<> visibilityChanged;
    base::Signal<> glassTintChanged;
    base::Signal<> minimizedAreaChanged;
    base::Signal<> magnificationChanged;
    base::Signal<> magnificationFactorChanged;
    base::Signal<> bounceOnLaunchChanged;
    base::Signal<> taskbarAlignmentChanged;
    base::Signal<> taskbarSearchChanged;

private:
    struct Values {
        bool efficientMode = false;
        int taskbarHeight = kDefaultTaskbarHeight;
        double taskbarOpacity = 0.85;
        double taskbarBlur = 0.7;
        bool taskbarMagnification = true;
        int iconSize = kBaseIconSize;
        Direction direction = Bottom;
        Visibility visibility = AlwaysShow;
        int edgeMargins = 10;
        double glassTint = 0.5;
        bool minimizedArea = true;
        bool magnification = true;
        double magnificationFactor = 1.5;
        bool bounceOnLaunch = true;
        TaskbarAlignment taskbarAlignment = AlignCenter;
        TaskbarSearch taskbarSearch = SearchHidden;
        int taskbarIconSize = kTaskbarIconSize;
    };

    static Values load(const std::string &path);
    void write(const char *key, double value);

    std::string m_path;
    bool m_ready = false;
    bool m_efficientMode = false;
    bool m_modeSet = false;
    int m_taskbarHeight = kDefaultTaskbarHeight;
    double m_taskbarOpacity = 0.85;
    double m_taskbarBlur = 0.7;
    bool m_taskbarMagnification = true;
    int m_iconSize = kBaseIconSize;
    Direction m_direction = Bottom;
    Visibility m_visibility = AlwaysShow;
    int m_edgeMargins = 10;
    double m_glassTint = 0.5;
    bool m_minimizedArea = true;
    bool m_magnification = true;
    double m_magnificationFactor = 1.5;
    bool m_bounceOnLaunch = true;
    TaskbarAlignment m_taskbarAlignment = AlignCenter;
    TaskbarSearch m_taskbarSearch = SearchHidden;
    int m_taskbarIconSize = kTaskbarIconSize;
    base::Timer m_iconSizeSave;
    base::Job m_load;
};

} // namespace Lingmo::Shell

