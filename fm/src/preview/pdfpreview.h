// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "core/common.h"
#include "preview/previewcontroller.h"

#include "base/thread_pool.h"
#include "ui/geometry.h"
#include "ui/image.h"
#include "ui/scroll_view.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lingmo::ui {
class Animation;
}

namespace fm {

class PdfCanvas;

// One page of a PDF, fitted to the view and rendered on a worker at the zoom
// it comes to rest at. Zoom 1 is one page point per logical pixel; the page
// turns with PageUp and PageDown.
class PdfPreview : public ui::ScrollView
{
public:
    // The space kept around the page, as the window is sized for it.
    static constexpr double kMargin = 16;

    PdfPreview();
    ~PdfPreview() override;

    // The file and the ratio its page is shown at.
    void setFile(const PreviewFile& file, double ratio);
    bool isLoading() const { return m_loading; }
    bool hasFailed() const { return m_failed; }

    int page() const { return m_page; }
    int pageCount() const { return int(m_sizes.size()); }
    void setPage(int page);
    void nextPage() { setPage(m_page + 1); }
    void previousPage() { setPage(m_page - 1); }

    void zoomBy(double factor, ui::PointF at, bool animate);
    void zoomTo(double target, ui::PointF at, bool animate);
    void zoomToFit() { zoomTo(fitZoom(), center(), true); }
    void zoomToActualSize() { zoomTo(1, center(), true); }
    ui::PointF center() const { return {geometry().width / 2, geometry().height / 2}; }

    std::function<void()> onStatusChanged;
    std::function<void()> onPageChanged;

protected:
    void layout() override;
    bool scroll(const ui::ScrollEvent& event) override;
    bool gesture(const ui::GestureEvent& event) override;
    void hoverMove(const ui::PointerEvent& event) override;

private:
    friend class PdfCanvas;

    struct DocumentHolder;

    ui::SizeF pageSize() const;
    double fitZoom() const;
    double maxZoom() const { return std::max(fitZoom(), 8.0); }
    bool zoomed() const { return m_zoom > fitZoom() + 0.0001; }
    double frameX(double zoom) const;
    double frameY(double zoom) const;
    double snap(double value) const;
    void setZoom(double zoom);
    void setPan(double x, double y);
    void resetZoom();
    void toggleActualSize(ui::PointF at);
    void requestRender();

    PdfCanvas* m_canvas;
    std::string m_path;
    std::vector<ui::SizeF> m_sizes;
    std::shared_ptr<DocumentHolder> m_document;
    base::Job m_renderJob;
    ui::Image m_image;
    double m_ratio = 1;
    double m_zoom = 1;
    bool m_fitted = true;
    bool m_anchored = false;
    ui::PointF m_anchorView;
    ui::PointF m_anchorPage;
    ui::PointF m_pointer;
    double m_animationFrom = 1;
    double m_animationTo = 1;
    std::unique_ptr<ui::Animation> m_animation;
    ui::SizeF m_lastSize;
    double m_pinchScale = 1;
    int m_page = 0;
    bool m_loading = false;
    bool m_failed = false;
    uint64_t m_renderGeneration = 0;
    int m_renderedPage = -1;
    double m_renderedZoom = 0;
    double m_renderedRatio = 0;
    int m_requestedPage = -1;
    double m_requestedZoom = 0;
    double m_requestedRatio = 0;
};

} // namespace fm
