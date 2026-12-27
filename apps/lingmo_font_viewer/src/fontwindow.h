// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The font manager window: a category sidebar, the installed families grouped
// by family in the middle column, and a live preview of the selected face on
// the right.

#pragma once

#include "font_file.h"
#include "font_library.h"

#include "base/signal.h"
#include "base/thread_pool.h"
#include "ui/geometry.h"

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace Lingmo::base {
class Settings;
class Timer;
}

namespace Lingmo::ui {
class Window;
class View;
class Label;
class SearchField;
class ScrollView;
class WindowHeader;
class AboutDialog;
class FileChooser;
class Menu;
class Toast;
class Animation;
class ConfirmDialog;
}

namespace font {

class CategorySidebar;
class FontListContent;
class FontListPane;
class FontPreviewPane;
class HeaderTools;

class FontWindow
{
public:
    explicit FontWindow(std::string path = {});
    ~FontWindow();

    FontWindow(const FontWindow&) = delete;
    FontWindow& operator=(const FontWindow&) = delete;

    void show();
    void showAbout();
    // Shows a font file opened by another launch of the application.
    void openFont(const std::string& path);

    Lingmo::ui::Window& window() const { return *m_window; }

    // Lays the three columns out inside `area` (below the header).
    void layoutContent(const Lingmo::ui::RectF& area);

private:
    void loadLibrary();
    void applyFilters();
    void rebuildList();
    void rebuildCounts();
    void rebuildCategory();
    void chooseCategory(Category category);
    void revealSelection();
    void selectFace(size_t index);
    void updatePreview();
    void updateToolbar();
    void toggleFavorite(const std::string& family);
    void addFonts();
    void installSelected();
    void removeSelected();
    void refresh();
    void showToolbarMenu(Lingmo::ui::View* anchor);
    void showMenu();
    void saveFavorites();
    void saveViewState();
    const LibraryFace* selectedFace() const;
    std::string emptyMessage() const;

    std::string m_initialPath;         // an explicitly opened font file, if any
    std::string m_pendingFamily;       // the family to reveal after an install
    std::vector<LibraryFace> m_faces;  // the installed faces and the opened one
    std::vector<FamilyGroup> m_groups; // the families after the category and search
    Category m_category = Category::All;
    std::string m_selectedFamily;
    size_t m_selected = 0;
    bool m_hasSelection = false;
    bool m_loading = false;
    int m_revealAttempts = 0;
    std::set<std::string> m_collapsed;
    std::set<std::string> m_favorites;
    std::optional<FontFile> m_file;

    std::unique_ptr<Lingmo::ui::Window> m_window;
    Lingmo::ui::View* m_root = nullptr;
    Lingmo::ui::WindowHeader* m_header = nullptr;
    HeaderTools* m_headerTools = nullptr;
    CategorySidebar* m_sidebar = nullptr;
    FontListPane* m_listPane = nullptr;
    Lingmo::ui::ScrollView* m_list = nullptr;
    FontListContent* m_listContent = nullptr;
    FontPreviewPane* m_preview = nullptr;
    Lingmo::ui::Label* m_titleLabel = nullptr;
    Lingmo::ui::Label* m_countLabel = nullptr;
    Lingmo::ui::SearchField* m_search = nullptr;

    std::unique_ptr<Lingmo::base::Settings> m_settings;
    std::unique_ptr<Lingmo::base::Timer> m_revealTimer;
    std::unique_ptr<Lingmo::base::Timer> m_searchTimer;
    std::unique_ptr<Lingmo::ui::FileChooser> m_chooser;
    std::unique_ptr<Lingmo::ui::Toast> m_toast;
    std::unique_ptr<Lingmo::ui::Menu> m_localMenu;
    std::unique_ptr<Lingmo::ui::AboutDialog> m_about;
    std::unique_ptr<Lingmo::ui::ConfirmDialog> m_confirm;
    std::unique_ptr<Lingmo::ui::Animation> m_listAnimation;
    std::unique_ptr<class GlobalMenu> m_menu;
    Lingmo::base::Subscription m_menuSubscription;
    Lingmo::base::Job m_loadJob;
};

} // namespace font
