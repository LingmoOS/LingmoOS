// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <string>
#include <vector>

#include "base/timer.h"
#include "desktop/widgets/widget.h"

namespace Lingmo::ui {
class Label;
class Painter;
}

namespace fm {

// A battery UPower reports besides the machine's own: headphones, a mouse, a
// keyboard, a phone. Type is UPower's device kind, used to pick the glyph.
struct BatteryDevice
{
    std::string name;
    int capacity = -1;
    int type = 0;
    bool charging = false;
};

// The battery's charge and what it is doing, sampled from
// /sys/class/power_supply; a machine without one says so instead.
class BatteryWidget : public DesktopWidget
{
public:
    BatteryWidget(WidgetLayer& layer, WidgetSize size);
    ~BatteryWidget() override;

protected:
    void layoutContent() override;
    void paintContent(ui::Painter& painter) override;
    void retranslateContent() override;

private:
    void refresh();

    ui::Label* m_title = nullptr;
    ui::Label* m_percent = nullptr;
    ui::Label* m_status = nullptr;
    std::array<ui::Label*, 4> m_deviceNames {};
    std::array<ui::Label*, 4> m_devicePercents {};
    std::vector<BatteryDevice> m_devices;
    base::Timer m_timer;
    bool m_present = false;
    int m_capacity = -1;
    std::string m_state;
    ui::RectF m_gauge;
    std::array<ui::RectF, 4> m_deviceIcons {};
};

} // namespace fm
