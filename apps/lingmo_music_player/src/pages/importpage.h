// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "本地文件" page: drag-and-drop or file chooser import, folder import,
// and the imported tracks with removal. A dashed drop plate takes over when
// the library is empty.

#pragma once

#include "page.h"
#include "widgets/tracklistview.h"

#include "base/i18n.h"
#include "base/signal.h"

namespace Lingmo::ui {
class Button;
class FileDropArea;
class Label;
class Painter;
}

namespace music {

class MusicWindow;

class ImportPage : public Page
{
public:
    explicit ImportPage(MusicWindow& window);

    std::string title() const override { return Lingmo::I18n::tr("Local Files"); }
    void activate() override;

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;

private:
    void refresh();

    Lingmo::ui::FileDropArea* m_dropArea = nullptr;
    Lingmo::ui::Label* m_dropTitle = nullptr;
    Lingmo::ui::Label* m_dropHint = nullptr;
    Lingmo::ui::Button* m_addFiles = nullptr;
    Lingmo::ui::Button* m_addFolder = nullptr;
    Lingmo::ui::Label* m_progress = nullptr;
    TrackListView* m_list = nullptr;
    std::vector<Lingmo::base::Subscription> m_subscriptions;
};

} // namespace music
