// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/about_dialog.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "compositor/surface.h"
#include "core/main_loop.h"
#include "shell/about_card.h"
#include "shell/shell.h"
#include "shell/shell_window.h"
#include "ui/embedded_window.h"
#include "ui/keys.h"
#include "wm/shell_surface.h"

using Lingmo::i18n::tr;

namespace Lingmo::Shell {

AboutDialog::AboutDialog(Shell *shell)
    : m_shell(shell)
{
}

AboutDialog::~AboutDialog() = default;

bool AboutDialog::isOpen() const
{
    return m_window && m_window->isShown();
}

void AboutDialog::show()
{
    if (m_window) {
        m_window->show();
        m_window->activate();
        return;
    }
    m_window = std::make_unique<ShellWindow>(m_shell, wm::WindowRole::Normal);
    m_window->setDialog(true);
    auto content = std::make_unique<AboutCardView>();
    AboutCardView *card = content.get();
    card->onMore = [this] {
        close();
        m_shell->openSettings({"-m", "about"});
    };
    m_content = card;
    m_window->setContentView(std::move(content));
    m_window->surface()->setAlwaysOnTop(true);
    m_window->onCloseRequested = [this] { close(); };
    ui::EmbeddedWindow *window = m_window->window();
    window->addShortcut(ui::NoModifier, ui::key::Escape, [this] { close(); });
    m_window->shellSurface()->setTitle(tr("About This Computer"));
    m_window->setSize(base::Size(int(card->width()), int(card->height())));
    m_window->show();
    m_window->activate();
}

void AboutDialog::close()
{
    if (!m_window)
        return;
    m_window->hide();
    std::shared_ptr<ShellWindow> doomed(std::move(m_window));
    m_content = nullptr;
    core::mainLoop()->post([doomed] {});
}

} // namespace Lingmo::Shell
