// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <string>
#include <vector>

#include "base/i18n.h"
#include "lingmo/appearance/appearance.h"
#include "pages/wallpaper/wallpapergrid.h"
#include "pages/wallpaper/wallpapers.h"
#include "ui/file_chooser.h"
#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/menu.h"
#include "ui/cell_layout.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/hero.h"
#include "widgets/metrics.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace Lingmo;
using namespace Lingmo::ui;
using Lingmo::i18n::format;
using Lingmo::i18n::tr;
using Lingmo::i18n::trn;

namespace settings {

namespace {

// The current background in the hero card: the wallpaper itself clipped to
// rounded corners, or the chosen plain colour.
class BackgroundPreview : public View
{
public:
    BackgroundPreview()
    {
        m_image = addChild<ImageView>();
        m_image->setThumbnail(true);
        m_image->setFillMode(ImageView::FillMode::PreserveAspectCrop);
        m_image->setSourceSize({208, 120});
        m_image->setVisible(false);
    }

    void setCurrent(const std::string& path, bool imageSelected, const std::string& color)
    {
        m_imageSelected = imageSelected;
        m_color = parseColor(color);
        if (imageSelected) {
            if (m_path != path) {
                m_path = path;
                m_image->setSource(path);
            }
            m_image->setVisible(!path.empty());
        } else {
            m_image->setVisible(false);
        }
        requestPaint();
    }

    SizeF sizeHint() const override { return {208, 120}; }

protected:
    void layout() override
    {
        m_image->setCornerRadius(Theme::current().bigRadius + 2, themeCorners());
        m_image->setGeometry(localRect());
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const double radius = theme.bigRadius + 2;
        if (!m_imageSelected) {
            painter.fillRoundedRect(bounds, radius, m_color, themeCorners());
        } else if (m_path.empty()) {
            painter.fillRoundedRect(bounds, radius, theme.alternateBackground, themeCorners());
        }
        painter.strokeRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5,
                                  theme.text.withAlpha(theme.darkMode ? 0.16 : 0.10),
                                  painter.borderWidth(1), themeCorners());
    }

private:
    static Color parseColor(const std::string& text)
    {
        if (text.size() != 7 || text[0] != '#')
            return Color::rgb(0x2B8ADA);
        try {
            return Color::rgb(uint32_t(std::stoul(text.substr(1), nullptr, 16)));
        } catch (...) {
            return Color::rgb(0x2B8ADA);
        }
    }

    ImageView* m_image = nullptr;
    std::string m_path;
    bool m_imageSelected = true;
    Color m_color = Color::rgb(0x2B8ADA);
};

class WallpaperPage : public Page
{
public:
    explicit WallpaperPage(SettingsWindow& window)
        : Page(window, tr("Wallpaper"))
    {
        buildHero();

        Section* library = content()->addChild<Section>(tr("Wallpapers"));
        library->setName("wallpaper:library");
        Card* card = library->addChild<Card>();
        card->setSpacing(metrics::sectionSpacing);

        m_user = card->addChild<WallpaperGrid>(tr("Your wallpapers"));
        m_user->setName("wallpaper:user");
        m_user->setLayoutHints({.fillWidth = true});
        m_user->setShowAddWallpaper(true);
        m_user->setRemovable(true);
        m_user->onSelected = [this](const std::string& path) { select(path); };
        m_user->onAddRequested = [this](PointF position) { m_addMenu.popup(&settingsWindow().window(), position); };
        m_user->onRemoveRequested = [this](const std::string& path) { m_appearance.removeUserWallpaper(path); };

        m_system = card->addChild<WallpaperGrid>(tr("System"));
        m_system->setName("wallpaper:system");
        m_system->setLayoutHints({.fillWidth = true});
        m_system->setWallpapers(wallpapers::system());
        m_system->onSelected = [this](const std::string& path) { select(path); };

        m_folderColumn = card->addChild<ColumnLayout>();
        m_folderColumn->setSpacing(metrics::sectionSpacing);
        m_folderColumn->setLayoutHints({.fillWidth = true});

        Card* colors = content()->addChild<Card>();
        colors->setName("wallpaper:colors-card");
        RowLayout* colorsHeader = colors->addChild<RowLayout>();
        colorsHeader->setSpacing(metrics::m);
        colorsHeader->setLayoutHints({.fillWidth = true});
        GlyphTile* colorsIcon = colorsHeader->addChild<GlyphTile>("wallpaper.svg", accent::blue, 28);
        colorsIcon->setLayoutHints({.verticalAlignment = Alignment::Center});
        ColumnLayout* colorsText = colorsHeader->addChild<ColumnLayout>();
        colorsText->setSpacing(0);
        colorsText->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});
        Label* colorsTitle = colorsText->addChild<Label>(tr("Colors"));
        colorsTitle->setFontSize(metrics::points(10));
        colorsTitle->setWeight(600);
        colorsTitle->setLayoutHints({.fillWidth = true});
        Label* colorsSubtitle = colorsText->addChild<Label>(tr("Use a plain colour as the desktop background"));
        colorsSubtitle->setFontSize(metrics::points(8));
        colorsSubtitle->setColor(ColorId::DisabledText);
        colorsSubtitle->setElide(Label::Elide::Right);
        colorsSubtitle->setLayoutHints({.fillWidth = true});
        m_swatches = colors->addChild<ColorSwatches>();
        m_swatches->setName("wallpaper:colors");
        m_swatches->setLayoutHints({.fillWidth = true});
        m_swatches->onSelected = [this](const std::string& color) {
            m_appearance.setBackgroundType(1);
            m_appearance.setBackgroundColor(color);
        };

        m_addMenu.addItem(tr("Choose file…"), [this] { chooseFile(); });
        m_addMenu.addItem(tr("Choose folder…"), [this] { chooseFolder(); });

        m_changed = m_appearance.changed.connect([this] { update(); });
        m_folderImagesChanged = m_appearance.wallpaperFolderImagesChanged.connect([this](const std::string& folder) {
            for (size_t i = 0; i < m_folders.size(); ++i) {
                if (m_folders[i] == folder)
                    m_folderGrids[i]->setWallpapers(folderWallpapers(folder));
            }
        });
        update();
    }

private:
    void buildHero()
    {
        m_hero = content()->addChild<HeroCard>();
        m_hero->setName("wallpaper:hero");

        RowLayout* row = m_hero->addChild<RowLayout>();
        row->setSpacing(metrics::l);
        row->setLayoutHints({.fillWidth = true});

        m_preview = row->addChild<BackgroundPreview>();
        m_preview->setName("wallpaper:preview");
        m_preview->setLayoutHints({.verticalAlignment = Alignment::Center});

        ColumnLayout* text = row->addChild<ColumnLayout>();
        text->setSpacing(metrics::xs);
        text->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});

        Label* eyebrow = text->addChild<Label>(tr("Current background"));
        eyebrow->setFontSize(metrics::points(9));
        eyebrow->setColor(ColorId::DisabledText);
        eyebrow->setLayoutHints({.fillWidth = true});

        m_currentLabel = text->addChild<Label>();
        m_currentLabel->setName("wallpaper:current");
        m_currentLabel->setFontSize(metrics::points(15));
        m_currentLabel->setWeight(700);
        m_currentLabel->setElide(Label::Elide::Right);
        m_currentLabel->setLayoutHints({.fillWidth = true});

        m_currentSubtitle = text->addChild<Label>();
        m_currentSubtitle->setName("wallpaper:current-subtitle");
        m_currentSubtitle->setFontSize(metrics::points(9));
        m_currentSubtitle->setColor(ColorId::DisabledText);
        m_currentSubtitle->setElide(Label::Elide::Right);
        m_currentSubtitle->setLayoutHints({.fillWidth = true});

        RowLayout* chips = text->addChild<RowLayout>();
        chips->setSpacing(metrics::s);
        chips->setLayoutHints({.fillWidth = true, .margins = {0, metrics::xs, 0, 0}});
        m_countChip = chips->addChild<HeroChip>();
        m_countChip->setName("wallpaper:chip-count");
        m_countChip->setTone(Theme::current().disabledText.lighter(1.6));
    }

    std::vector<std::string> folderWallpapers(const std::string& folder) const
    {
        std::vector<std::string> images = m_appearance.wallpaperFolderImages(folder);
        wallpapers::sortByFileName(images);
        return images;
    }

    void chooseFile()
    {
        m_chooser = std::make_unique<FileChooser>(&settingsWindow().window());
        m_chooser->setTitle(tr("Add wallpaper"));
        m_chooser->setFilters({FileChooser::Filter::fromNameFilter(
                format(tr("Image files ({patterns})"),
                       {{"patterns", "*.jpg *.jpeg *.png *.webp *.bmp *.tif *.tiff *.avif"}}))});
        m_chooser->onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
            if (!paths.empty())
                select(paths.front());
        };
        m_chooser->open();
    }

    void chooseFolder()
    {
        m_chooser = std::make_unique<FileChooser>(&settingsWindow().window());
        m_chooser->setMode(FileChooser::Mode::OpenFolder);
        m_chooser->setTitle(tr("Add Wallpaper Folder"));
        m_chooser->onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
            if (!paths.empty())
                m_appearance.addWallpaperFolder(paths.front());
        };
        m_chooser->open();
    }

    void select(const std::string& path)
    {
        m_appearance.setBackgroundType(0);
        m_appearance.setWallpaper(path);
    }

    void update()
    {
        const std::vector<std::string> userWallpapers = m_appearance.userWallpapers();
        m_user->setWallpapers(userWallpapers);

        const std::vector<std::string> folders = m_appearance.wallpaperFolders();
        if (folders != m_folders) {
            while (!m_folderColumn->children().empty())
                m_folderColumn->takeChild(m_folderColumn->children().back().get());
            m_folderGrids.clear();
            for (const std::string& folder : folders) {
                WallpaperGrid* grid = m_folderColumn->addChild<WallpaperGrid>(wallpapers::folderTitle(folder), "folder");
                grid->setLayoutHints({.fillWidth = true});
                grid->setClosable(true);
                grid->setWallpapers(folderWallpapers(folder));
                grid->onSelected = [this](const std::string& path) { select(path); };
                grid->onCloseRequested = [this, folder] { m_appearance.removeWallpaperFolder(folder); };
                m_folderGrids.push_back(grid);
            }
            m_folders = folders;
            m_folderColumn->setVisible(!folders.empty());
        }

        const bool imageSelected = m_appearance.backgroundType() == 0;
        const std::string current = m_appearance.wallpaper();
        const std::string color = m_appearance.backgroundColor();
        m_user->setCurrent(current, imageSelected);
        m_system->setCurrent(current, imageSelected);
        for (WallpaperGrid* grid : m_folderGrids)
            grid->setCurrent(current, imageSelected);
        m_swatches->setCurrent(color, !imageSelected);

        m_preview->setCurrent(current, imageSelected, color);
        if (imageSelected) {
            m_currentLabel->setText(tr("Picture"));
            m_currentSubtitle->setText(tr("Shown on the desktop, the lock screen and the login window"));
        } else {
            m_currentLabel->setText(tr("Solid color"));
            m_currentSubtitle->setText(color.empty() ? tr("No color selected") : color);
        }
        const size_t total = userWallpapers.size() + wallpapers::system().size();
        m_countChip->setText(trn("{n} wallpaper", "{n} wallpapers", total));
    }

    appearance::Appearance m_appearance;
    base::Subscription m_changed;
    base::Subscription m_folderImagesChanged;
    HeroCard* m_hero = nullptr;
    BackgroundPreview* m_preview = nullptr;
    Label* m_currentLabel = nullptr;
    Label* m_currentSubtitle = nullptr;
    HeroChip* m_countChip = nullptr;
    WallpaperGrid* m_user;
    WallpaperGrid* m_system;
    ColumnLayout* m_folderColumn;
    std::vector<std::string> m_folders;
    std::vector<WallpaperGrid*> m_folderGrids;
    ColorSwatches* m_swatches;
    Menu m_addMenu;
    std::unique_ptr<FileChooser> m_chooser;
};

} // namespace

static const PageRegistration registration("background", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<WallpaperPage>(window);
});

} // namespace settings
