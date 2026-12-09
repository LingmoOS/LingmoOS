// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "desktop/widgets/noteswidget.h"

#include <chrono>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>

#include "base/i18n.h"
#include "base/paths.h"
#include "desktop/widgets/widgetlayer.h"
#include "desktop/widgets/widgetstyle.h"
#include "ui/text_area.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

static const char* tr(const char* text) { return Lingmo::i18n::dtr("lingmo-filemanager", text); }

namespace fm {

namespace {
// The yellow header bar of the system Notes widget.
constexpr double kNotesHeader = 36;
} // namespace

NotesWidget::NotesWidget(WidgetLayer& layer, WidgetSize size)
    : DesktopWidget(layer, WidgetKind::Notes, size)
{
    setName("notes-widget");
    m_title=addChild<ui::Label>(tr("Notes"));m_title->setFontSize(14);m_title->setWeight(600);
    m_text = addChild<ui::TextArea>();
    m_text->setPlaceholder(tr("Write a note…"));
    m_text->setWrapMode(ui::TextArea::WrapMode::WordWrap);
    m_text->setFrameVisible(false);
    m_text->setPadding({4, 4, 4, 4});
    m_text->setFontSize(size == WidgetSize::Small ? 13 : 15);
    m_text->setTextColor(widgetTheme(this).text);
    m_text->onTextChanged = [this] {
        if (!m_loaded)
            return;
        m_saveTimer.start();
    };

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(std::chrono::milliseconds(450));
    m_saveTimer.onTimeout = [this] { save(); };
}

NotesWidget::~NotesWidget()
{
    m_saveTimer.stop();
    save();
}

void NotesWidget::instanceIdChanged()
{
    load();
}

std::string NotesWidget::notePath() const
{
    // The id can come from a hand-edited layout: hash it into a safe file name.
    const std::string name = std::to_string(std::hash<std::string> {}(instanceId()));
    return base::paths::dataHome() + "/lingmo/filemanager/widget-notes/" + name + ".txt";
}

void NotesWidget::load()
{
    m_saveTimer.stop();
    m_loaded = false;
    std::string text;
    if (!instanceId().empty()) {
        std::ifstream file(notePath(), std::ios::binary);
        if (file) {
            std::ostringstream contents;
            contents << file.rdbuf();
            text = contents.str();
        }
    }
    m_text->setText(std::move(text));
    m_loaded = true;
}

void NotesWidget::save()
{
    if (!m_loaded || instanceId().empty())
        return;
    const std::string path = notePath();
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), error);
    if (error)
        return;
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << m_text->text();
}

void NotesWidget::layoutContent()
{
    const ui::RectF content = contentRect();
    const ui::RectF card = localRect();
    if (content.width <= 0 || content.height <= 0)
        return;
    const ui::Theme& theme = widgetTheme(this);
    m_text->setFontSize(size() == WidgetSize::Small ? 13 : size() == WidgetSize::Large ? 17 : 15);
    m_text->setTextColor(theme.text);

    const double titleH = std::max(18.0, m_title->sizeHint().height);
    m_title->setFontSize(size() == WidgetSize::Small ? 13 : 14);
    m_title->setWeight(600);
    m_title->setColor(widgetMonochrome(this) ? theme.text : ui::Color {22, 22, 22, 245});
    m_title->setGeometry({content.x + 22, (kNotesHeader - titleH) / 2,
                          std::max(0.0, content.width - 22), titleH});
    m_text->setGeometry({content.x, kNotesHeader + 8, content.width,
                         std::max(0.0, card.height - kNotesHeader - 16)});
}

void NotesWidget::paintContent(ui::Painter& painter)
{
    const ui::RectF card = localRect();
    if (card.width <= 0 || card.height <= 0)
        return;
    const ui::Theme& theme = widgetTheme(this);
    const bool mono = widgetMonochrome(this);
    const ui::Color header = mono ? theme.text.withAlpha(0.12)
                                  : (theme.darkMode ? ui::Color {201, 162, 39, 255}
                                                    : ui::Color {255, 204, 0, 255});
    const ui::Color body = theme.darkMode ? ui::Color {44, 44, 46, 255}
                                          : ui::Color {251, 250, 245, 255};

    painter.save();
    painter.clipRoundedRect(card, kWidgetRadius, ui::Corners::Continuous);
    painter.fillRect({card.x, card.y, card.width, kNotesHeader}, header);
    painter.fillRect({card.x, card.y + kNotesHeader, card.width, card.height - kNotesHeader}, body);

    // A little page glyph in the header, as the system draws.
    const ui::RectF page {card.x + 16, (kNotesHeader - 17) / 2, 13, 17};
    painter.fillRoundedRect(page, 2.5, mono ? theme.background : ui::Color {255, 255, 255, 238});
    for (int i = 0; i < 3; ++i)
        painter.drawHorizontalLine(page.x + 3, page.y + 5 + i * 4, page.width - 6,
                                   header.withAlpha(0.62), 1);
    painter.restore();
}

void NotesWidget::retranslateContent()
{
    m_title->setText(tr("Notes"));
    m_text->setPlaceholder(tr("Write a note…"));
    m_text->setTextColor(widgetTheme(this).text);
}

} // namespace fm
