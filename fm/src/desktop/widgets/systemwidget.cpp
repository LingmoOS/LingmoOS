// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktop/widgets/systemwidget.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <sstream>

#include "base/i18n.h"
#include "base/locale.h"
#include "desktop/widgets/widgetstyle.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

static const char* tr(const char* text) { return Lingmo::i18n::dtr("lingmo-filemanager", text); }

namespace fm {

namespace {

constexpr double kBarHeight = 6;

struct CpuSample
{
    uint64_t total = 0;
    uint64_t idle = 0;
};

CpuSample readCpu()
{
    CpuSample sample;
    std::ifstream file("/proc/stat");
    std::string line;
    if (!std::getline(file, line))
        return sample;
    std::istringstream stream(line);
    std::string label;
    uint64_t value = 0;
    stream >> label;
    while (stream >> value)
        sample.total += value;
    // The fourth field is idle, the fifth iowait: neither is busy time.
    std::istringstream again(line);
    again >> label;
    uint64_t user = 0, nice = 0, system = 0, idle = 0, iowait = 0;
    again >> user >> nice >> system >> idle >> iowait;
    sample.idle = idle + iowait;
    return sample;
}

double readMemory()
{
    std::ifstream file("/proc/meminfo");
    std::string line;
    uint64_t total = 0;
    uint64_t available = 0;
    while (std::getline(file, line)) {
        const std::string key = line.substr(0, line.find(':'));
        std::istringstream stream(line.substr(line.find(':') + 1));
        uint64_t kilobytes = 0;
        stream >> kilobytes;
        if (key == "MemTotal")
            total = kilobytes;
        else if (key == "MemAvailable")
            available = kilobytes;
    }
    if (total == 0)
        return 0;
    return std::clamp(1.0 - double(available) / double(total), 0.0, 1.0);
}

std::string percentText(const base::Locale& locale, double value)
{
    return locale.toString(std::round(value * 100.0), 0) + "%";
}

} // namespace

SystemWidget::SystemWidget(WidgetLayer& layer, WidgetSize size)
    : DesktopWidget(layer, WidgetKind::System, size)
{
    setName("system-widget");
    m_cpu = addChild<ui::Label>();
    m_cpuValue = addChild<ui::Label>();
    m_memory = addChild<ui::Label>();
    m_memoryValue = addChild<ui::Label>();
    m_cpuValue->setTextAlignment(ui::Label::TextAlignment::Right);
    m_memoryValue->setTextAlignment(ui::Label::TextAlignment::Right);

    m_timer.setInterval(std::chrono::seconds(1));
    m_timer.setSingleShot(false);
    m_timer.onTimeout = [this] { sample(); };
    m_timer.start();
    sample();
}

SystemWidget::~SystemWidget() = default;

void SystemWidget::sample()
{
    const CpuSample cpu = readCpu();
    if (m_previousTotal > 0 && cpu.total > m_previousTotal) {
        const double total = double(cpu.total - m_previousTotal);
        const double idle = double(cpu.idle - m_previousIdle);
        m_cpuUsage = std::clamp(1.0 - idle / total, 0.0, 1.0);
    }
    m_previousTotal = cpu.total;
    m_previousIdle = cpu.idle;
    m_memoryUsage = readMemory();

    const base::Locale& locale = base::Locale::system();
    m_cpu->setText(tr("CPU"));
    m_cpuValue->setText(percentText(locale, m_cpuUsage));
    m_memory->setText(tr("Memory"));
    m_memoryValue->setText(percentText(locale, m_memoryUsage));
    requestLayout();
    requestPaint();
}

void SystemWidget::layoutContent()
{
    const ui::RectF content = contentRect();
    if (content.width <= 0 || content.height <= 0)
        return;
    const ui::Theme& theme = widgetTheme(this);
    const bool small = size() == WidgetSize::Small;
    const double labelHeight = small ? 20 : 22;
    const double rowHeight = labelHeight + 5 + kBarHeight;
    const double gap = std::max(12.0, (content.height - rowHeight * 2) / 3.0);
    const double firstY = content.y + gap;
    const double secondY = firstY + rowHeight + gap;

    const double labelWidth = content.width * 0.58;
    const double valueX = content.x + content.width * 0.38;
    const double valueWidth = content.width - content.width * 0.38;

    for (ui::Label* label : {m_cpu, m_memory})
        widgetstyle::applyCaption(label, theme, small ? widgetstyle::kCaption : widgetstyle::kCaptionLarge);
    for (ui::Label* value : {m_cpuValue, m_memoryValue}) {
        value->setFontSize(small ? 15 : 18);
        value->setWeight(600);
        value->setVerticallyCentered(true);
    }

    m_cpu->setGeometry({content.x, firstY, labelWidth, labelHeight});
    m_cpuValue->setGeometry({valueX, firstY, valueWidth, labelHeight});
    m_cpuBar = {content.x, firstY + labelHeight + 5, content.width, kBarHeight};

    m_memory->setGeometry({content.x, secondY, labelWidth, labelHeight});
    m_memoryValue->setGeometry({valueX, secondY, valueWidth, labelHeight});
    m_memoryBar = {content.x, secondY + labelHeight + 5, content.width, kBarHeight};
}

void SystemWidget::paintContent(ui::Painter& painter)
{
    const ui::Theme& theme = widgetTheme(this);
    const ui::Color track = theme.text.withAlpha(0.14);
    const auto bar = [&painter, &track](const ui::RectF& rect, double value, ui::Color fill) {
        if (rect.width <= 0)
            return;
        painter.fillRoundedRect(rect, rect.height / 2, track);
        ui::RectF filled = rect;
        filled.width = std::max(0.0, rect.width * std::clamp(value, 0.0, 1.0));
        if (filled.width > 0)
            painter.fillRoundedRect(filled, rect.height / 2, fill);
    };
    const bool mono = widgetMonochrome(this);
    bar(m_cpuBar, m_cpuUsage, mono ? theme.text : widgetstyle::systemBlue());
    bar(m_memoryBar, m_memoryUsage, mono ? theme.text : widgetstyle::systemGreen());
}

} // namespace fm
