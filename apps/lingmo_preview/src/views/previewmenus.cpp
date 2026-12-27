// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "previewwindow.h"
#include "application.h"
#include "imagepage.h"
#include "pdfpage.h"
#include "pdfview.h"
#include "previewroot.h"
#include "sidebar.h"

#include "base/i18n.h"
#include "ui/application.h"
#include "ui/keys.h"
#include "compat.h"
#include "ui/window.h"

#include <filesystem>


using namespace Lingmo;
using Lingmo::I18n::tr;
using Lingmo::I18n::trc;

void PreviewWindow::buildMainMenu()
{
    // Starts reading the shortcut convention, which the trash key follows.
    ui::commandKeys();
    if (m_globalMenu) {
        m_globalMenu->update();
        return;
    }
    if (auto* bus = ui::Application::instance()->sessionBus())
        m_globalMenu = std::make_unique<GlobalMenu>(bus, [this] { return menuEntries(); }, std::function<void()> {});
}

std::vector<GlobalMenu::Entry> PreviewWindow::menuEntries()
{
    using E = GlobalMenu::Entry;
    const auto item = [](std::string text, std::function<void()> action, bool enabled = true,
                         std::vector<std::string> shortcut = {}) {
        E entry;
        entry.label = std::move(text);
        entry.action = std::move(action);
        entry.enabled = enabled;
        entry.shortcut = std::move(shortcut);
        return entry;
    };
    const auto checkable = [&item](std::string text, std::function<void()> action, bool enabled, bool checked,
                                   std::vector<std::string> shortcut = {}) {
        E entry = item(std::move(text), std::move(action), enabled, std::move(shortcut));
        entry.checkable = true;
        entry.checked = checked;
        return entry;
    };
    const auto submenu = [](std::string text, std::vector<E> children, bool enabled = true) {
        E entry;
        entry.label = std::move(text);
        entry.enabled = enabled;
        entry.children = std::move(children);
        return entry;
    };
    const E separator {.separator = true};
    const auto image = [this] { return !isWelcome() && m_kind == DocumentKind::Image && m_root->image->showsImage(); };
    const auto pdf = [this] { return !isWelcome() && m_kind == DocumentKind::Pdf && m_root->pdf->isReady(); };

    E application = submenu(tr("Preview"), {
        item(tr("About Preview"), [this] { showAbout(); }),
        separator,
        item(tr("Hide Preview"), [this] { m_window->hide(); }),
        separator,
        item(tr("Quit Preview"), [this] { m_application.quit(); }, true, {"Control", "q"}),
    });

    const std::vector<std::string> recentFiles = m_application.settings().recentFiles();
    std::vector<E> recentItems;
    for (const std::string& path : recentFiles) {
        recentItems.push_back(item(std::filesystem::path(path).filename().string(),
                                   [this, path] { m_application.open({path}); }));
    }
    recentItems.push_back(separator);
    recentItems.push_back(item(tr("Clear Recent Files"), [this] { m_application.settings().clearRecentFiles(); },
                               !recentFiles.empty()));
    E file = submenu(tr("File"), {
        item(tr("Open…"), [this] { openDialog(); }, true, {"Control", "o"}),
        submenu(tr("Open Recent"), std::move(recentItems), !recentFiles.empty()),
        separator,
        item(tr("Close Window"), [this] { close(); }, true, {"Control", "w"}),
        separator,
        item(tr("Show in Files"), [this] { showInFiles(); }, !isWelcome()),
        item(tr("Move to Trash"), [this] { moveToTrash(); }, !isWelcome(),
             ui::commandKeys() ? std::vector<std::string> {"Control", "BackSpace"}
                               : std::vector<std::string> {"Delete"}),
    });

    const bool hasText = pdf();
    E edit = submenu(tr("Edit"), {
        item(tr("Copy"), [this] { copy(); },
             image() || (pdf() && m_root->pdf->view()->hasSelection()), {"Control", "c"}),
        item(tr("Select All"), [this] { selectAll(); }, hasText, {"Control", "a"}),
        separator,
        item(tr("Find…"), [this] { showFind(); }, hasText, {"Control", "f"}),
        item(tr("Find Next"), [this] { findNext(false); }, hasText, {"Control", "g"}),
        item(tr("Find Previous"), [this] { findNext(true); }, hasText, {"Control", "Shift", "g"}),
    });

    const bool zoomable = image() || pdf();
    E view = submenu(tr("View"), {
        item(m_sidebarShown ? tr("Hide Sidebar") : tr("Show Sidebar"), [this] { toggleSidebar(); }, !isWelcome()),
        checkable(tr("Thumbnails"), [this] { setShowsContents(false); }, pdf(),
                  pdf() && m_sidebarShown && !m_root->sidebar->showsContents()),
        checkable(tr("Contents"), [this] { setShowsContents(true); }, pdf() && m_root->sidebar->hasContents(),
                  pdf() && m_sidebarShown && m_root->sidebar->showsContents()),
        separator,
        item(tr("Zoom In"), [this] { zoomIn(); }, zoomable, {"Control", "="}),
        item(tr("Zoom Out"), [this] { zoomOut(); }, zoomable, {"Control", "-"}),
        item(tr("Zoom to Fit"), [this] { zoomToFit(); }, zoomable, {"Control", "0"}),
        item(tr("Actual Size"), [this] { zoomToActualSize(); }, zoomable, {"Control", "9"}),
        separator,
        item(isFullScreen() ? tr("Exit Full Screen") : tr("Enter Full Screen"),
             [this] { toggleFullScreen(); }, !isWelcome() || isFullScreen(), {"f"}),
    });

    const int index = currentIndex();
    const bool hasPrevious = index > 0;
    const bool hasNext = index >= 0 && index + 1 < count();
    E go = submenu(tr("Go"), {
        item(tr("Previous"), [this] { step(-1); }, hasPrevious, {"Left"}),
        item(tr("Next"), [this] { step(1); }, hasNext, {"Right"}),
        item(tr("First"), [this] { goTo(0); }, hasPrevious, {"Home"}),
        item(tr("Last"), [this] { goTo(count() - 1); }, hasNext, {"End"}),
        separator,
        item(tr("Go to Page…"), [this] { showGoToPage(); }, pdf(), {"Control", "Alt", "g"}),
    });

    const bool rotatable = canRotate();
    E tools = submenu(tr("Tools"), {
        item(tr("Rotate Left"), [this] { rotate(-1); }, rotatable, {"Control", "l"}),
        item(tr("Rotate Right"), [this] { rotate(1); }, rotatable, {"Control", "r"}),
    });

    E windowMenu = submenu(tr("Window"), {
        item(tr("Minimize"), [this] { m_window->minimize(); }),
        item(trc("window command", "Zoom"), [this] { m_window->setMaximized(!m_window->states().maximized); }),
    });

    E help = submenu(tr("Help"), {
        item(tr("Keyboard Shortcuts"), [this] { showShortcuts(); }, true, {"Control", "?"}),
    });

    return {std::move(application), std::move(file), std::move(edit), std::move(view),
            std::move(go), std::move(tools), std::move(windowMenu), std::move(help)};
}

void PreviewWindow::bindShortcuts()
{
    ui::Window& window = *m_window;
    const uint32_t none = ui::NoModifier;
    const uint32_t ctrl = ui::ControlModifier;
    const uint32_t shift = ui::ShiftModifier;
    window.addShortcut(none, ui::key::Left, [this] { step(-1); });
    window.addShortcut(none, ui::key::Right, [this] { step(1); });
    window.addShortcut(none, ui::key::PageUp, [this] { pageStep(-1); });
    window.addShortcut(none, ui::key::PageDown, [this] { pageStep(1); });
    window.addShortcut(shift, ui::key::Space, [this] { pageStep(-1); });
    window.addShortcut(none, ui::key::Space, [this] { pageStep(1); });
    window.addShortcut(none, ui::key::Home, [this] { goTo(0); });
    window.addShortcut(none, ui::key::End, [this] { goTo(count() - 1); });
    window.addShortcut(ctrl, ui::key::letter('='), [this] { zoomIn(); });
    window.addShortcut(ctrl, ui::key::letter('+'), [this] { zoomIn(); });
    window.addShortcut(ctrl | shift, ui::key::letter('+'), [this] { zoomIn(); });
    window.addShortcut(ctrl, ui::key::letter('-'), [this] { zoomOut(); });
    window.addShortcut(ctrl, ui::key::letter('0'), [this] { zoomToFit(); });
    window.addShortcut(ctrl, ui::key::letter('9'), [this] { zoomToActualSize(); });
    window.addShortcut(ctrl, ui::key::letter('c'), [this] { copy(); });
    window.addShortcut(ctrl, ui::key::letter('a'), [this] { selectAll(); });
    window.addShortcut(ctrl, ui::key::letter('f'), [this] { showFind(); });
    window.addShortcut(ctrl, ui::key::letter('g'), [this] { findNext(false); });
    window.addShortcut(ctrl | shift, ui::key::letter('g'), [this] { findNext(true); });
    window.addShortcut(ctrl | ui::AltModifier, ui::key::letter('g'), [this] { showGoToPage(); });
    window.addShortcut(ctrl, ui::key::letter('l'), [this] { rotate(-1); });
    window.addShortcut(ctrl, ui::key::letter('r'), [this] { rotate(1); });
    window.addShortcut(none, ui::key::Delete, [this] { moveToTrash(); });
    window.addShortcut(ctrl, ui::key::BackSpace, [this] {
        if (ui::commandKeys())
            moveToTrash();
    });
    window.addShortcut(ctrl, ui::key::letter('o'), [this] { openDialog(); });
    window.addShortcut(ctrl, ui::key::letter('w'), [this] { close(); });
    window.addShortcut(ctrl, ui::key::letter('q'), [this] { m_application.quit(); });
    // Ctrl+? whichever way the keyboard makes the question mark.
    window.addShortcut(ctrl | shift, '?', [this] { showShortcuts(); });
    window.addShortcut(ctrl, '?', [this] { showShortcuts(); });
    window.addShortcut(ctrl | shift, '/', [this] { showShortcuts(); });
    // F and F11, as in the Video Player.
    window.addShortcut(none, ui::key::letter('f'), [this] { toggleFullScreen(); });
    window.addShortcut(none, ui::key::F1 + 10, [this] { toggleFullScreen(); });
    window.addShortcut(none, ui::key::Escape, [this] {
        if (isFullScreen())
            toggleFullScreen();
    });
}
