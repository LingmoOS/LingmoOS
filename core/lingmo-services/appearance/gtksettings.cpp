#include "gtksettings.h"

#include <algorithm>
#include <filesystem>

#include "base/file.h"
#include "base/paths.h"
#include "base/settings.h"
#include "base/strings.h"
#include "base/url.h"
#include "common/gsettings_keyfile.h"
#include "log.h"

using namespace Lingmo::Base;
using namespace Lingmo::Base::strings;
namespace gsettings = Lingmo::Core::gsettings;
namespace fs = std::filesystem;

static std::string gtk3SettingsIniPath()
{
    return paths::configHome() + "/gtk-3.0/settings.ini";
}

// fcitx5-qt's client-side candidate panel (used by Qt 5 / XWayland applications
// through QT_IM_MODULE=fcitx) reads only "Theme" from classicui.conf; unlike
// fcitx5's own classicui it ignores DarkTheme, UseDarkTheme and UseAccentColor.
// Keep Theme on the Lingmo Ocean variant that matches the system color scheme so
// those applications do not get stuck on the light theme in dark mode.
std::string fcitxThemeWithColorScheme(std::string_view contents, bool darkMode)
{
    const std::string_view themeKey = "Theme=";
    const std::string_view darkThemeKey = "DarkTheme=";
    const std::string_view useDarkKey = "UseDarkTheme=";

    std::vector<std::string> lines = split(contents, '\n');
    std::string_view theme;
    std::string_view darkTheme = "lingmo-ocean-dark";
    bool useDarkTheme = true;
    bool foundTheme = false;
    for (const auto &line : lines) {
        const std::string_view text = trimmed(line);
        if (startsWith(text, themeKey)) {
            foundTheme = true;
            theme = trimmed(text.substr(themeKey.size()));
        } else if (startsWith(text, darkThemeKey)) {
            darkTheme = trimmed(text.substr(darkThemeKey.size()));
        } else if (startsWith(text, useDarkKey)) {
            useDarkTheme = equalsIgnoreAsciiCase(
                    trimmed(text.substr(useDarkKey.size())), "True");
        }
    }
    if (!foundTheme || !useDarkTheme)
        return std::string(contents);
    // Only manage the Lingmo Ocean themes; leave a user-chosen theme alone.
    if (theme != "lingmo-ocean" && theme != "lingmo-ocean-dark")
        return std::string(contents);
    const std::string desired = darkMode
            ? (darkTheme.empty() ? "lingmo-ocean-dark" : std::string(darkTheme))
            : "lingmo-ocean";
    if (theme == desired)
        return std::string(contents);
    for (auto &line : lines) {
        if (startsWith(trimmed(line), themeKey)) {
            line = "Theme=" + desired;
            break;
        }
    }
    return join(lines, "\n");
}

static void syncFcitxTheme(bool darkMode)
{
    const std::string path = paths::configHome() + "/fcitx5/conf/classicui.conf";
    const auto contents = file::read(path);
    if (!contents)
        return;
    const std::string updated = fcitxThemeWithColorScheme(*contents, darkMode);
    if (updated == *contents)
        return;
    if (!file::writeAtomically(path, updated))
        LM_WARNING(services::log()) << "Cannot write" << path;
}

void writeGtkSettings(const GtkSettings &gtk)
{
    const std::string fontName = gtk.fontFamily + ' ' + number(gtk.fontPointSize, 'g', -1);
    // Lingmo has no GTK theme of its own, only the stylesheet the user's gtk.css imports: it
    // carries the palette and leaves the widgets to Adwaita. The theme name still picks the
    // variant Adwaita draws the widgets in, which is the part the sheet does not restate.
    const std::string gtkTheme = gtk.darkMode ? "Adwaita-dark" : "Adwaita";
    const bool subpixel = gtk.fontAntialias && gtk.fontRgba != "none";

    // Only GTK clients on Xwayland still read this, for every key the compositor's XSETTINGS
    // leaves out. On Wayland the keyfile below overrides every key the schema covers.
    {
        Settings settings(gtk3SettingsIniPath());
        for (const std::string &key : settings.childKeys())
            settings.remove(key);
        for (const std::string &group : settings.childGroups())
            settings.remove(group);
        settings.setValue("Settings/gtk-font-name", fontName);
        settings.setValue("Settings/gtk-xft-antialias", gtk.fontAntialias ? 1 : 0);
        settings.setValue("Settings/gtk-xft-hinting", gtk.fontHintStyle != "hintnone" ? 1 : 0);
        settings.setValue("Settings/gtk-xft-hintstyle", gtk.fontHintStyle);
        settings.setValue("Settings/gtk-xft-rgba", subpixel ? gtk.fontRgba : std::string("none"));
        settings.setValue("Settings/gtk-application-prefer-dark-theme", gtk.darkMode);
        settings.setValue("Settings/gtk-icon-theme-name", gtk.iconTheme);
        settings.setValue("Settings/gtk-cursor-theme-name", gtk.cursorTheme);
        settings.setValue("Settings/gtk-cursor-theme-size", gtk.cursorSize);
        settings.setValue("Settings/gtk-enable-animations", true);
        settings.setValue("Settings/gtk-theme-name", gtkTheme);
        settings.sync();
    }

    // GTK on Wayland ignores settings.ini for keys the schema covers and picks up keyfile
    // changes through GLib's file monitor.
    gsettings::writeGroup("org/gnome/desktop/interface", {
            {"font-name", fontName},
            {"font-antialiasing",
             std::string(!gtk.fontAntialias ? "none" : subpixel ? "rgba" : "grayscale")},
            // The schema's nicks are fontconfig's hintstyle constants without "hint".
            {"font-hinting", gtk.fontHintStyle.size() > 4 ? gtk.fontHintStyle.substr(4) : std::string()},
            {"font-rgba-order", subpixel ? gtk.fontRgba : std::string("rgb")},
            // "automatic" makes GTK 4 ignore the three keys above.
            {"font-rendering", std::string("manual")},
            {"gtk-theme", gtkTheme},
            {"color-scheme", std::string(gtk.darkMode ? "prefer-dark" : "default")},
            {"icon-theme", gtk.iconTheme},
            {"cursor-theme", gtk.cursorTheme},
            {"cursor-size", gtk.cursorSize},
            {"enable-animations", false},
    });
    gsettings::writeGroup("org/gnome/desktop/wm/preferences", {
            {"button-layout", std::string("menu:minimize,maximize,close")},
    });
    syncFcitxTheme(gtk.darkMode);
}

static void ensureGtkCssImport(const std::string &gtkDir, const std::string &sheet)
{
    const std::string importLine =
            "@import url(\"" + url::fromLocalFile(LINGMO_GTK_CSS_DIR "/" + sheet + ".css") + "\");";

    std::string path = paths::configHome() + '/' + gtkDir + "/gtk.css";
    // Write through a symlinked gtk.css (dotfile managers) instead of replacing the link.
    std::error_code error;
    if (fs::is_symlink(path, error) && fs::exists(path, error)) {
        const fs::path target = fs::canonical(path, error);
        if (!error)
            path = target.string();
    }

    std::vector<std::string> lines;
    if (const auto contents = file::read(path))
        lines = split(*contents, '\n');
    while (!lines.empty() && lines.back().empty())
        lines.pop_back();

    // GTK drops an @import that follows any rule, so ours has to lead the file. Rewriting an
    // unchanged file would make every running GTK client reload its styles.
    if (!lines.empty() && lines.front() == importLine)
        return;
    // The other mode's sheet, when the appearance just switched: one import, not two.
    std::erase_if(lines, [](const std::string &line) {
        return line.rfind("@import url(\"", 0) == 0
                && line.find(LINGMO_GTK_CSS_DIR) != std::string::npos;
    });
    lines.insert(lines.begin(), importLine);

    if (!file::writeAtomically(path, join(lines, "\n") + "\n"))
        LM_WARNING(services::log()) << "Cannot write" << path;
}

void ensureGtkCssImports(bool darkMode)
{
    ensureGtkCssImport("gtk-3.0", darkMode ? "gtk-3.0-dark" : "gtk-3.0");
    ensureGtkCssImport("gtk-4.0", darkMode ? "gtk-4.0-dark" : "gtk-4.0");
}
