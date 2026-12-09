// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/dock/dock_settings.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "base/settings.h"
#include "shell/common/file_thread.h"

namespace Lingmo::Shell {

static constexpr std::chrono::milliseconds kIconSizeSaveDelay(300);

DockSettings::DockSettings(std::string path)
    : m_path(std::move(path))
{
    m_iconSizeSave.setSingleShot(true);
    m_iconSizeSave.onTimeout = [this] { write("Dock/IconSize", m_iconSize); };

    m_load = runOnFileThread([path = m_path] { return load(path); },
                             [this](Values values) {
                                 const bool iconSize = values.iconSize != m_iconSize;
                                 const bool direction = values.direction != m_direction;
                                 const bool visibility = values.visibility != m_visibility;
                                 const bool tint = values.glassTint != m_glassTint;
                                 const bool area = values.minimizedArea != m_minimizedArea;
                                 const bool magnification = values.magnification != m_magnification;
                                 const bool factor =
                                         values.magnificationFactor != m_magnificationFactor;
                                 const bool bounce = values.bounceOnLaunch != m_bounceOnLaunch;
                                 const bool alignment = values.taskbarAlignment != m_taskbarAlignment;
                                 const bool search = values.taskbarSearch != m_taskbarSearch;
                                 const bool height = values.taskbarHeight != m_taskbarHeight;
                                 const bool opacity = values.taskbarOpacity != m_taskbarOpacity;
                                 const bool blur = values.taskbarBlur != m_taskbarBlur;
                                 const bool magnify = values.taskbarMagnification != m_taskbarMagnification;
                                 const bool taskbarIcons = values.taskbarIconSize != m_taskbarIconSize;
                                 const bool mode = !m_modeSet && values.efficientMode != m_efficientMode;
                                 if (!m_modeSet) m_efficientMode = values.efficientMode;
                                 m_iconSize = values.iconSize;
                                 m_direction = values.direction;
                                 m_visibility = values.visibility;
                                 m_edgeMargins = values.edgeMargins;
                                 m_glassTint = values.glassTint;
                                 m_minimizedArea = values.minimizedArea;
                                 m_magnification = values.magnification;
                                 m_magnificationFactor = values.magnificationFactor;
                                 m_bounceOnLaunch = values.bounceOnLaunch;
                                 m_taskbarAlignment = values.taskbarAlignment;
                                 m_taskbarSearch = values.taskbarSearch;
                                 m_taskbarIconSize = values.taskbarIconSize;
                                 m_taskbarHeight = values.taskbarHeight;
                                 m_taskbarOpacity = values.taskbarOpacity;
                                 m_taskbarBlur = values.taskbarBlur;
                                 m_taskbarMagnification = values.taskbarMagnification;
                                 m_ready = true;
                                 ready();
                                 if (mode) efficientModeChanged();
                                 if (iconSize)
                                     iconSizeChanged();
                                 if (direction)
                                     directionChanged();
                                 if (visibility)
                                     visibilityChanged();
                                 if (tint)
                                     glassTintChanged();
                                 if (area || mode)
                                     minimizedAreaChanged();
                                 if (magnification || mode)
                                     magnificationChanged();
                                 if (factor)
                                     magnificationFactorChanged();
                                 if (bounce || mode)
                                     bounceOnLaunchChanged();
                                 if (alignment) taskbarAlignmentChanged();
                                 if (search) taskbarSearchChanged();
                                 if (height) taskbarHeightChanged();
                                 if (opacity) taskbarOpacityChanged();
                                 if (blur) taskbarBlurChanged();
                                 if (magnify) taskbarMagnificationChanged();
                                 if (taskbarIcons) {
                                     taskbarIconSizeChanged();
                                     iconSizeChanged();
                                 }
                             });
}

DockSettings::Values DockSettings::load(const std::string &path)
{
    base::Settings settings(path);
    // Missing keys are written with their defaults.
    if (!settings.contains("Dock/IconSize"))
        settings.setValue("Dock/IconSize", kBaseIconSize);
    if (!settings.contains("Dock/Direction"))
        settings.setValue("Dock/Direction", int(Bottom));
    if (!settings.contains("Dock/Visibility"))
        settings.setValue("Dock/Visibility", int(AlwaysShow));
    if (!settings.contains("Dock/EdgeMargins"))
        settings.setValue("Dock/EdgeMargins", 10);
    if (!settings.contains("Dock/GlassTint"))
        settings.setValue("Dock/GlassTint", 0.5);
    if (!settings.contains("Dock/MinimizedArea"))
        settings.setValue("Dock/MinimizedArea", true);
    if (!settings.contains("Dock/Magnification"))
        settings.setValue("Dock/Magnification", true);
    if (!settings.contains("Dock/MagnificationFactor"))
        settings.setValue("Dock/MagnificationFactor", 1.5);
    if (!settings.contains("Dock/BounceOnLaunch"))
        settings.setValue("Dock/BounceOnLaunch", true);
    if (!settings.contains("Dock/TaskbarAlignment"))
        settings.setValue("Dock/TaskbarAlignment", int(AlignCenter));
    if (!settings.contains("Dock/TaskbarSearch"))
        settings.setValue("Dock/TaskbarSearch", int(SearchHidden));
    // The taskbar's icons are no longer adjustable; an older install may still
    // hold the former 32 px default, which is brought back to the minimum.
    if (settings.intValue("Dock/TaskbarIconSize", kTaskbarIconSize) != kTaskbarIconSize)
        settings.setValue("Dock/TaskbarIconSize", kTaskbarIconSize);
    if (!settings.contains("Dock/TaskbarHeight"))
        settings.setValue("Dock/TaskbarHeight", kDefaultTaskbarHeight);
    if (!settings.contains("Dock/TaskbarOpacity"))
        settings.setValue("Dock/TaskbarOpacity", 0.85);
    if (!settings.contains("Dock/TaskbarBlur"))
        settings.setValue("Dock/TaskbarBlur", 0.7);
    if (!settings.contains("Dock/TaskbarMagnification"))
        settings.setValue("Dock/TaskbarMagnification", true);
    settings.sync();

    Values values;
    // The mode the desktop was left in; a first run starts in Normal.
    values.efficientMode = settings.intValue("Desktop/Mode", 0) == 1;
    values.iconSize = int(settings.intValue("Dock/IconSize", kBaseIconSize));
    values.direction = Direction(settings.intValue("Dock/Direction", Bottom));
    values.visibility = Visibility(settings.intValue("Dock/Visibility", AlwaysShow));
    values.edgeMargins = int(settings.intValue("Dock/EdgeMargins", 10));
    values.glassTint = std::clamp(settings.doubleValue("Dock/GlassTint", 0.5), 0.0, 1.0);
    values.minimizedArea = settings.boolValue("Dock/MinimizedArea", true);
    values.magnification = settings.boolValue("Dock/Magnification", true);
    const double factor = settings.doubleValue("Dock/MagnificationFactor", 1.5);
    values.magnificationFactor = std::clamp(std::isfinite(factor) ? factor : 1.5, 1.0, 2.0);
    values.bounceOnLaunch = settings.boolValue("Dock/BounceOnLaunch", true);
    values.taskbarAlignment = TaskbarAlignment(settings.intValue("Dock/TaskbarAlignment", AlignCenter));
    values.taskbarSearch = TaskbarSearch(settings.intValue("Dock/TaskbarSearch", SearchHidden));
    values.taskbarIconSize = kTaskbarIconSize;
    values.taskbarHeight = std::clamp(int(settings.intValue("Dock/TaskbarHeight", kDefaultTaskbarHeight)),
                                      kMinTaskbarHeight, kMaxTaskbarHeight);
    values.taskbarOpacity = std::clamp(settings.doubleValue("Dock/TaskbarOpacity", 0.85), 0.25, 1.0);
    values.taskbarBlur = std::clamp(settings.doubleValue("Dock/TaskbarBlur", 0.7), 0.0, 1.0);
    values.taskbarMagnification = settings.boolValue("Dock/TaskbarMagnification", true);
    return values;
}

void DockSettings::write(const char *key, double value)
{
    const std::string name = key;
    writeSettings(m_path, [name, value](base::Settings &settings) {
        if (name == "Dock/GlassTint" || name == "Dock/MagnificationFactor"
            || name == "Dock/TaskbarOpacity" || name == "Dock/TaskbarBlur")
            settings.setValue(name, value);
        else if (name == "Dock/Magnification" || name == "Dock/BounceOnLaunch"
                 || name == "Dock/TaskbarMagnification")
            settings.setValue(name, value != 0);
        else
            settings.setValue(name, int64_t(value));
    });
}

void DockSettings::setEfficientMode(bool enabled)
{
    m_modeSet = true;
    if (enabled == m_efficientMode) return;
    m_efficientMode = enabled;
    write("Desktop/Mode", enabled ? 1 : 0);
    efficientModeChanged();
    directionChanged(); iconSizeChanged(); visibilityChanged();
    magnificationChanged(); bounceOnLaunchChanged(); minimizedAreaChanged();
}

void DockSettings::setIconSize(int iconSize)
{
    if (m_iconSize == iconSize)
        return;
    m_iconSize = iconSize;
    m_iconSizeSave.start(kIconSizeSaveDelay);
    iconSizeChanged();
}

void DockSettings::setDirection(Direction direction)
{
    if (m_direction == direction)
        return;
    m_direction = direction;
    write("Dock/Direction", direction);
    directionChanged();
}

void DockSettings::setVisibility(Visibility visibility)
{
    if (m_visibility == visibility)
        return;
    m_visibility = visibility;
    write("Dock/Visibility", visibility);
    visibilityChanged();
}

void DockSettings::setGlassTint(double tint)
{
    tint = std::isfinite(tint) ? std::clamp(tint, 0.0, 1.0) : 0.5;
    if (std::abs(m_glassTint - tint) < 1e-12)
        return;
    m_glassTint = tint;
    write("Dock/GlassTint", tint);
    glassTintChanged();
}

void DockSettings::setMinimizedArea(bool enabled)
{
    if (m_minimizedArea == enabled)
        return;
    m_minimizedArea = enabled;
    writeSettings(m_path, [enabled](base::Settings &settings) { settings.setValue("Dock/MinimizedArea", enabled); });
    minimizedAreaChanged();
}

void DockSettings::setMagnification(bool enabled)
{
    if (m_magnification == enabled)
        return;
    m_magnification = enabled;
    write("Dock/Magnification", enabled ? 1 : 0);
    magnificationChanged();
}

void DockSettings::setMagnificationFactor(double factor)
{
    factor = std::isfinite(factor) ? std::clamp(factor, 1.0, 2.0) : 1.5;
    if (std::abs(m_magnificationFactor - factor) < 1e-12)
        return;
    m_magnificationFactor = factor;
    write("Dock/MagnificationFactor", factor);
    magnificationFactorChanged();
}

void DockSettings::setBounceOnLaunch(bool enabled)
{
    if (m_bounceOnLaunch == enabled)
        return;
    m_bounceOnLaunch = enabled;
    write("Dock/BounceOnLaunch", enabled ? 1 : 0);
    bounceOnLaunchChanged();
}

void DockSettings::setTaskbarAlignment(TaskbarAlignment alignment)
{
    if (alignment == m_taskbarAlignment) return;
    m_taskbarAlignment = alignment;
    write("Dock/TaskbarAlignment", alignment);
    taskbarAlignmentChanged();
}

void DockSettings::setTaskbarSearch(TaskbarSearch search)
{
    if (search == m_taskbarSearch) return;
    m_taskbarSearch = search;
    write("Dock/TaskbarSearch", search);
    taskbarSearchChanged();
}

void DockSettings::setTaskbarIconSize(int size)
{
    size = std::clamp(size, kMinTaskbarIconSize, kMaxTaskbarIconSize);
    if (size == m_taskbarIconSize) return;
    m_taskbarIconSize = size;
    write("Dock/TaskbarIconSize", size);
    taskbarIconSizeChanged();
    // The dock's metrics and its strut follow the size it is drawn at.
    iconSizeChanged();
}

void DockSettings::setTaskbarHeight(int height)
{
    height = std::clamp(height, kMinTaskbarHeight, kMaxTaskbarHeight);
    if (height == m_taskbarHeight) return;
    m_taskbarHeight = height;
    write("Dock/TaskbarHeight", height);
    taskbarHeightChanged();
}

void DockSettings::setTaskbarOpacity(double opacity)
{
    opacity = std::isfinite(opacity) ? std::clamp(opacity, 0.25, 1.0) : 0.85;
    if (std::abs(opacity - m_taskbarOpacity) < 1e-12) return;
    m_taskbarOpacity = opacity;
    write("Dock/TaskbarOpacity", opacity);
    taskbarOpacityChanged();
}

void DockSettings::setTaskbarBlur(double blur)
{
    blur = std::isfinite(blur) ? std::clamp(blur, 0.0, 1.0) : 0.7;
    if (std::abs(blur - m_taskbarBlur) < 1e-12) return;
    m_taskbarBlur = blur;
    write("Dock/TaskbarBlur", blur);
    taskbarBlurChanged();
}

void DockSettings::setTaskbarMagnification(bool enabled)
{
    if (enabled == m_taskbarMagnification) return;
    m_taskbarMagnification = enabled;
    write("Dock/TaskbarMagnification", enabled ? 1 : 0);
    taskbarMagnificationChanged();
}

} // namespace Lingmo::Shell
