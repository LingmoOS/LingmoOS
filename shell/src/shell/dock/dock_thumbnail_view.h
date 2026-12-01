// Copyright 2026 LingmoOS Contributors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
#pragma once


#include "ui/bitmap.h"
#include "ui/image.h"
#include "ui/view.h"

namespace Lingmo::Shell {

// A window's picture, fitted inside the view and rounded at the corners. The
// tooltip and the preview list both draw what the compositor grabbed, so the
// two look like the same window rather than two renderings of it.
class DockThumbnailView : public ui::View
{
public:
    // Takes the bitmap as grabbed: it is scaled down before it is converted,
    // because the conversion is per pixel and a 4K window is not worth it for
    // a picture a few hundred pixels wide.
    void setImage(const ui::Bitmap &bitmap);
    void clear();
    bool hasImage() const { return !m_image.isNull(); }

    void paint(ui::Painter &painter) override;

private:
    ui::Image m_image;
};

} // namespace Lingmo::Shell
