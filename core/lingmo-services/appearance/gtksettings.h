
#pragma once

#include <string>
#include <string_view>
struct GtkSettings
{
    std::string fontFamily;
    double fontPointSize = 9;
    // fontconfig's values, as written by writeFontConfig().
    bool fontAntialias = true;
    std::string fontHintStyle = "hintfull";
    std::string fontRgba = "rgb";
    bool darkMode = false;
    std::string iconTheme;
    std::string cursorTheme;
    int cursorSize = 24;
};

// Mirrors the system appearance into GTK's config: settings.ini for Xwayland clients and the
// GSettings keyfile for Wayland clients.
void writeGtkSettings(const GtkSettings &settings);

// Returns classicui.conf with Theme set to the mode-appropriate Lingmo Ocean
// variant; fcitx5-qt's client-side candidate panel only reads Theme. Leaves the
// contents untouched when the user picked another theme or disabled dark mode.
std::string fcitxThemeWithColorScheme(std::string_view contents, bool darkMode);

// Puts the Lingmo stylesheet import at the top of the user's gtk.css for GTK 3 and 4, keeping
// the rest of the file. It is re-added at every login, even after the user removed it. The
// stylesheet carries the palette, so it follows the appearance's light or dark mode.
void ensureGtkCssImports(bool darkMode);

