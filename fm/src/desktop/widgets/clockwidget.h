// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

#include "base/timer.h"
#include "desktop/widgets/widget.h"

namespace Lingmo::ui {
class Label;
class Painter;
}

namespace fm {

// The system Clock widget: an analog face with a digital time beside it on
// the wider cards, ticking once a second.
class ClockWidget : public DesktopWidget
{
public:
    ClockWidget(WidgetLayer& layer, WidgetSize size);
    ~ClockWidget() override;

protected:
    void layoutContent() override;
    void paintContent(ui::Painter& painter) override;
    void retranslateContent() override;

private:
    void refresh();

    ui::Label* m_time = nullptr;
    ui::Label* m_date = nullptr;
    ui::Label* m_numerals[12] = {};
    base::Timer m_timer;
    std::string m_lastTime;
    std::string m_lastDate;
    ui::RectF m_face;
    double m_hourAngle = 0;
    double m_minuteAngle = 0;
    double m_secondAngle = 0;
    int m_lastSecond = -1;
    bool m_showDigital = false;
};

} // namespace fm
