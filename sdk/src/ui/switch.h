// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <optional>
#include <string>

#include "ui/toggle_control.h"

namespace Lingmo::ui {

class Animation;
class SwitchCssRenderer;

// The glyph inside a switch's handle. None draws no glyph, the reference
// control's default.
enum class SwitchIcon {
    None,
    Check,
    Close,
    Wifi,
    Bluetooth,
    Moon,
};

// A switch: a pill in the accent colour when on, its white handle
// sliding across. When lingmo-graphics and its theme are available the
// switch is drawn by the CSS reference control; otherwise it uses the
// toolkit's own painting.
class Switch : public ToggleControl
{
public:
    explicit Switch(std::string text = {}, SizeF indicator = {38, 20});
    ~Switch() override;

    // The handle's glyph. With checked set the switch uses another glyph
    // while it is on; without it the glyph stays the same.
    void setIcon(SwitchIcon icon, std::optional<SwitchIcon> checked = std::nullopt);

protected:
    void checkedChanged(bool animated) override;
    void paintIndicator(Painter& painter, const RectF& rect) override;

private:
    // 0 off, 1 on; animated between.
    double m_handle = 0;
    double m_color = 0;
    double m_handleFrom = 0;
    double m_colorFrom = 0;
    std::unique_ptr<Animation> m_handleAnimation;
    std::unique_ptr<Animation> m_colorAnimation;
    // Null when lingmo-graphics or its theme is unavailable.
    std::unique_ptr<SwitchCssRenderer> m_css;
    SwitchIcon m_icon = SwitchIcon::None;
    std::optional<SwitchIcon> m_checkedIcon;
};

} // namespace Lingmo::ui
