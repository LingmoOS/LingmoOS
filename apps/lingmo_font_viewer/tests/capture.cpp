// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Headless preview: renders the viewer around a font file and writes PNGs, so
// a change to the layout or the glyph sampler can be looked at in one command
// without a Wayland session. Mirrors lingmo-clock's tests/capture.cpp.

#include "fontwindow.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "ui/application.h"
#include "ui/test_input.h"
#include "ui/theme.h"

#include <cstdlib>
#include <filesystem>
#include <string>

int main(int argc, char** argv)
{
    if (argc < 2)
        return 1;
    const std::string outDir = argv[1];
    const std::string fontPath = argc > 2 ? argv[2] : "/usr/share/fonts/truetype/noto/NotoSansTelugu-CondensedThin.ttf";
    std::filesystem::create_directories(outDir);

    Lingmo::ui::Application app(argc, argv, Lingmo::ui::Application::Platform::Headless);
    Lingmo::I18n::setDomain("lingmo-font-viewer");
    Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::light());

    font::FontWindow window(fontPath);
    window.window().setScale(1.0);
    window.show();

    auto& w = window.window();
    // Pump posted work (the font loads on a worker; its callback is posted)
    // until the sample is rasterised, then grab a frame.
    for (int i = 0; i < 200; ++i) {
        Lingmo::base::EventLoop::current()->dispatch();
        w.grab();
    }
    auto image = w.grab();
    if (!image.savePng(outDir + "/font-viewer-light.png"))
        return 2;

    // A fresh window loaded already in the dark theme, so its glyphs take the
    // dark text colour.
    Lingmo::ui::Theme::setCurrent(Lingmo::ui::Theme::dark());
    font::FontWindow dark(fontPath);
    dark.window().setScale(1.0);
    dark.show();
    auto& dw = dark.window();
    for (int i = 0; i < 200; ++i) {
        Lingmo::base::EventLoop::current()->dispatch();
        dw.grab();
    }
    if (!dw.grab().savePng(outDir + "/font-viewer-dark.png"))
        return 3;

    return 0;
}
