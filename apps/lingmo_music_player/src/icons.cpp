// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "icons.h"

#include "ui/icon.h"

namespace music {
namespace icons {

namespace {

// One viewBox of 24, strokes in currentColor, matching the toolkit's glyphs.
// Each entry is a full SVG document, as the built-in glyph files are.
const char* kGlyphBodies[][2] = {
    {"media-play",
     "<path d=\"M8 5.5v13l10-6.5z\" fill=\"currentColor\"/>"},
    {"media-pause",
     "<rect x=\"7\" y=\"5.5\" width=\"3.4\" height=\"13\" rx=\"1.2\" fill=\"currentColor\"/>"
     "<rect x=\"13.6\" y=\"5.5\" width=\"3.4\" height=\"13\" rx=\"1.2\" fill=\"currentColor\"/>"},
    {"media-skip-backward",
     "<path d=\"M7 6v12\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\"/>"
     "<path d=\"M17.5 6.8v10.4a1 1 0 0 1-1.57.83l-7.2-5.2a1 1 0 0 1 0-1.66l7.2-5.2a1 1 0 0 1 1.57.83z\" fill=\"currentColor\"/>"},
    {"media-skip-forward",
     "<path d=\"M17 6v12\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\"/>"
     "<path d=\"M6.5 6.8v10.4a1 1 0 0 0 1.57.83l7.2-5.2a1 1 0 0 0 0-1.66l-7.2-5.2a1 1 0 0 0-1.57.83z\" fill=\"currentColor\"/>"},
    {"media-shuffle",
     "<path d=\"M4 7h2.5c1.5 0 2.6.7 3.5 1.9l3.5 4.7c.9 1.2 2 1.9 3.5 1.9H20\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"
     "<path d=\"M4 15.5h2.5c1.5 0 2.6-.7 3.5-1.9\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"
     "<path d=\"M13.5 8.9c.9-1.2 2-1.9 3.5-1.9H20\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"
     "<path d=\"M17.6 4.2 20.4 7l-2.8 2.8\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
     "<path d=\"M17.6 12.7 20.4 15.5l-2.8 2.8\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"},
    {"media-repeat",
     "<path d=\"M17 4.5 20 7l-3 2.5\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
     "<path d=\"M4 12V10a3 3 0 0 1 3-3h13\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"
     "<path d=\"M7 19.5 4 17l3-2.5\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
     "<path d=\"M20 12v2a3 3 0 0 1-3 3H4\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"},
    {"media-repeat-one",
     "<path d=\"M17 4.5 20 7l-3 2.5\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
     "<path d=\"M4 12V10a3 3 0 0 1 3-3h13\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"
     "<path d=\"M7 19.5 4 17l3-2.5\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
     "<path d=\"M20 12v2a3 3 0 0 1-3 3H4\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"
     "<path d=\"M11 10.2l1.8-1v5.6\" stroke=\"currentColor\" stroke-width=\"1.8\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"},
    {"heart",
     "<path d=\"M12 20.2S4 15.3 4 9.9C4 7 6.2 4.8 8.9 4.8c1.3 0 2.4.6 3.1 1.6.7-1 1.8-1.6 3.1-1.6C17.8 4.8 20 7 20 9.9c0 5.4-8 10.3-8 10.3z\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linejoin=\"round\"/>"},
    {"heart-filled",
     "<path d=\"M12 20.2S4 15.3 4 9.9C4 7 6.2 4.8 8.9 4.8c1.3 0 2.4.6 3.1 1.6.7-1 1.8-1.6 3.1-1.6C17.8 4.8 20 7 20 9.9c0 5.4-8 10.3-8 10.3z\" fill=\"currentColor\"/>"},
    {"queue-music",
     "<path d=\"M4 7h10M4 12h10M4 17h6\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"
     "<circle cx=\"17\" cy=\"16.5\" r=\"2.5\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\"/>"
     "<path d=\"M19.5 16.5V8l2.5 1\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"},
    {"ellipsis",
     "<circle cx=\"6\" cy=\"12\" r=\"1.6\" fill=\"currentColor\"/>"
     "<circle cx=\"12\" cy=\"12\" r=\"1.6\" fill=\"currentColor\"/>"
     "<circle cx=\"18\" cy=\"12\" r=\"1.6\" fill=\"currentColor\"/>"},
    {"sort",
     "<path d=\"M7 5v14M7 19l-3-3M7 19l3-3\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
     "<path d=\"M12 6h8M12 10h6M12 14h4\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"},
    {"music-note",
     "<circle cx=\"7\" cy=\"17\" r=\"3\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\"/>"
     "<path d=\"M10 17V5.5a1 1 0 0 1 .8-1l7-1.6a1 1 0 0 1 1.2 1V15\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"
     "<circle cx=\"16\" cy=\"15\" r=\"3\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\"/>"},
    {"folder-music",
     "<path d=\"M4 7a2 2 0 0 1 2-2h4l2 2h6a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2z\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linejoin=\"round\"/>"
     "<path d=\"M11 15.5v-3.6l3.4-1v3.4\" stroke=\"currentColor\" stroke-width=\"1.8\" fill=\"none\" stroke-linecap=\"round\"/>"
     "<circle cx=\"10.2\" cy=\"16.2\" r=\"1.1\" fill=\"currentColor\"/><circle cx=\"13.6\" cy=\"15\" r=\"1.1\" fill=\"currentColor\"/>"},
    {"add-file",
     "<path d=\"M13 4H7a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2v-8\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"
     "<path d=\"M13 4v4a2 2 0 0 0 2 2h4\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\"/>"
     "<path d=\"M18.5 3.5v5M16 6h5\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"},
    {"add-folder",
     "<path d=\"M4 7a2 2 0 0 1 2-2h4l2 2h6a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2z\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linejoin=\"round\"/>"
     "<path d=\"M12 10.5v5M9.5 13h5\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"},
    {"expand",
     "<path d=\"M9 4H4v5M15 4h5v5M9 20H4v-5M15 20h5v-5\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"},
    {"collapse",
     "<path d=\"M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"},
    {"now-playing-bar",
     "<rect x=\"5\" y=\"9\" width=\"2.4\" height=\"6\" rx=\"1\" fill=\"currentColor\"/>"
     "<rect x=\"10.8\" y=\"6\" width=\"2.4\" height=\"12\" rx=\"1\" fill=\"currentColor\"/>"
     "<rect x=\"16.6\" y=\"10\" width=\"2.4\" height=\"4\" rx=\"1\" fill=\"currentColor\"/>"},
    {"audio-volume-low",
     "<path d=\"M5 9.5h3L12.5 5v14L8 14.5H5z\" fill=\"currentColor\"/>"
     "<path d=\"M15.5 9.5a4 4 0 0 1 0 5\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"},
    {"audio-volume-mid",
     "<path d=\"M5 9.5h3L12.5 5v14L8 14.5H5z\" fill=\"currentColor\"/>"
     "<path d=\"M15.5 9.5a4 4 0 0 1 0 5M17.5 7a7.5 7.5 0 0 1 0 10\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"},
    {"history",
     "<path d=\"M4 12a8 8 0 1 1 2.3 5.7\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\"/>"
     "<path d=\"M4 13.5V18h4.5\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
     "<path d=\"M12 8.5V12l3 2\" stroke=\"currentColor\" stroke-width=\"2\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"},
};

std::string wrappedSvg(const char* body)
{
    return std::string("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" "
                       "viewBox=\"0 0 24 24\" fill=\"none\">")
         + body + "</svg>";
}

} // namespace

void registerAll()
{
    for (const auto* glyph : kGlyphBodies)
        Lingmo::ui::Icon::registerGlyph(glyph[0], wrappedSvg(glyph[1]).c_str());
}

} // namespace icons
} // namespace music
