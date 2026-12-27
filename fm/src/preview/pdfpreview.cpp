// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "preview/pdfpreview.h"

#include "base/url.h"
#include "lingmo/pdf/document.h"
#include "ui/animation.h"
#include "ui/image.h"
#include "ui/painter.h"
#include "ui/window.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace fm {

namespace {

// The most pixels a page render may take, so a deep zoom stays within memory.
constexpr double kMaximumPixels = 16.0 * 1024 * 1024;
constexpr double kMaximumSide = 8192;

// One premultiplied 0xAARRGGBB word to its unpremultiplied form.
uint32_t unpremultiply(uint32_t word)
{
    const uint32_t a = word >> 24;
    if (a == 0 || a == 255)
        return word;
    const uint32_t r = ((word >> 16) & 0xff) * 255 / a;
    const uint32_t g = ((word >> 8) & 0xff) * 255 / a;
    const uint32_t b = (word & 0xff) * 255 / a;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

ui::Image imageFromBitmap(const Lingmo::Pdf::Bitmap& bitmap)
{
    if (bitmap.isNull() || bitmap.width <= 0 || bitmap.height <= 0)
        return {};
    const size_t count = size_t(bitmap.width) * size_t(bitmap.height);
    if (bitmap.pixels.size() < count)
        return {};
    ui::Image image(bitmap.width, bitmap.height);
    std::copy_n(bitmap.pixels.begin(), count, image.bits());
    for (size_t i = 0; i < count; ++i)
        image.bits()[i] = unpremultiply(image.bits()[i]);
    return image;
}

struct RenderResult
{
    ui::Image image;
    bool failed = false;
};

} // namespace

// The document one page is rendered from, opened once on a worker and kept
// for the renders that follow.
struct PdfPreview::DocumentHolder
{
    std::mutex mutex;
    std::string path;
    bool opened = false;
    std::shared_ptr<Lingmo::Pdf::Document> document;
};

// The flickable's content: the page, centred while smaller than the view.
class PdfCanvas : public ui::View
{
public:
    explicit PdfCanvas(PdfPreview* preview)
        : m_preview(preview)
    {
    }

    ui::SizeF frameSize() const
    {
        const ui::SizeF page = m_preview->pageSize();
        return {page.width * m_preview->m_zoom, page.height * m_preview->m_zoom};
    }

    ui::SizeF sizeHint() const override
    {
        const ui::SizeF frame = frameSize();
        const ui::RectF view = m_preview->geometry();
        return {std::max(view.width, frame.width + 2 * PdfPreview::kMargin),
                std::max(view.height, frame.height + 2 * PdfPreview::kMargin)};
    }

    bool acceptsPointer() const override { return true; }

protected:
    void paint(ui::Painter& painter) override
    {
        if (m_preview->m_image.isNull())
            return;
        const ui::SizeF frame = frameSize();
        const ui::RectF rect {m_preview->snap(m_preview->frameX(m_preview->m_zoom)),
                              m_preview->snap(m_preview->frameY(m_preview->m_zoom)), frame.width, frame.height};
        painter.drawImage(m_preview->m_image, rect);
    }

    void pointerPress(const ui::PointerEvent& event) override
    {
        if (event.clickCount == 2) {
            m_preview->toggleActualSize(viewPoint(event.position));
            return;
        }
        m_panning = m_preview->zoomed();
        if (!m_panning)
            return;
        if (m_preview->m_animation)
            m_preview->m_animation->stop();
        m_preview->m_anchored = false;
        m_start = mapToWindow(event.position);
        m_startPan = m_preview->scrollPosition();
        setCursorShape(ui::CursorShape::Grabbing);
    }

    void pointerMove(const ui::PointerEvent& event) override
    {
        if (!m_panning)
            return;
        const ui::PointF now = mapToWindow(event.position);
        m_preview->setPan(m_startPan.x - (now.x - m_start.x), m_startPan.y - (now.y - m_start.y));
    }

    void pointerRelease(const ui::PointerEvent&) override
    {
        m_panning = false;
        updateCursor();
    }

public:
    void updateCursor()
    {
        if (!m_panning)
            setCursorShape(m_preview->zoomed() ? ui::CursorShape::Grab : ui::CursorShape::Default);
    }

private:
    ui::PointF viewPoint(ui::PointF content) const
    {
        const ui::PointF pan = m_preview->scrollPosition();
        return {content.x - pan.x, content.y - pan.y};
    }

    PdfPreview* m_preview;
    bool m_panning = false;
    ui::PointF m_start;
    ui::PointF m_startPan;
};

PdfPreview::PdfPreview()
{
    setScrollDirections(true, true);
    setClipsChildren(true);
    setTracksHover(true);
    m_canvas = setContent<PdfCanvas>(this);
}

PdfPreview::~PdfPreview()
{
    m_renderJob = {};
}

void PdfPreview::setFile(const PreviewFile& file, double ratio)
{
    m_renderJob = {};
    ++m_renderGeneration;
    m_loading = false;
    m_failed = false;
    m_renderedPage = -1;
    m_renderedZoom = 0;
    m_renderedRatio = 0;
    m_requestedPage = -1;
    m_requestedZoom = 0;
    m_requestedRatio = 0;
    m_image = ui::Image();
    m_path = base::url::toLocalFile(file.url).value_or(std::string());
    m_sizes = file.pageSizes;
    if (file.kind == PreviewFile::Kind::Pdf && m_sizes.empty() && file.pageCount > 0)
        m_sizes.assign(size_t(file.pageCount), {595, 842});
    m_document = std::make_shared<DocumentHolder>();
    m_document->path = m_path;
    m_page = 0;
    m_ratio = ratio > 0 ? ratio : 1;
    m_lastSize = {};
    resetZoom();
    m_canvas->requestLayout();
    requestLayout();
}

void PdfPreview::setPage(int page)
{
    if (m_sizes.empty())
        return;
    page = std::clamp(page, 0, int(m_sizes.size()) - 1);
    if (page == m_page)
        return;
    m_renderJob = {};
    ++m_renderGeneration;
    m_loading = false;
    m_failed = false;
    m_page = page;
    m_image = ui::Image();
    m_renderedPage = -1;
    m_requestedPage = -1;
    if (m_animation)
        m_animation->stop();
    m_anchored = false;
    m_zoom = m_fitted ? fitZoom() : std::clamp(m_zoom, fitZoom(), maxZoom());
    m_canvas->requestLayout();
    requestLayout();
    setPan(0, 0);
    requestRender();
    if (onPageChanged)
        onPageChanged();
}

ui::SizeF PdfPreview::pageSize() const
{
    if (m_sizes.empty())
        return {1, 1};
    const ui::SizeF& size = m_sizes[size_t(std::clamp(m_page, 0, int(m_sizes.size()) - 1))];
    return {std::max(1.0, size.width), std::max(1.0, size.height)};
}

double PdfPreview::fitZoom() const
{
    const double width = geometry().width - 2 * kMargin;
    const double height = geometry().height - 2 * kMargin;
    const ui::SizeF page = pageSize();
    if (width <= 0 || height <= 0 || m_sizes.empty())
        return 1;
    return std::min({1.0, width / page.width, height / page.height});
}

double PdfPreview::frameX(double zoom) const
{
    const ui::SizeF page = pageSize();
    const double content = std::max(geometry().width, page.width * zoom + 2 * kMargin);
    return (content - page.width * zoom) / 2;
}

double PdfPreview::frameY(double zoom) const
{
    const ui::SizeF page = pageSize();
    const double content = std::max(geometry().height, page.height * zoom + 2 * kMargin);
    return (content - page.height * zoom) / 2;
}

double PdfPreview::snap(double value) const
{
    return std::round(value * m_ratio) / m_ratio;
}

void PdfPreview::setPan(double x, double y)
{
    const ui::SizeF page = pageSize();
    const double maxX = std::max(0.0, page.width * m_zoom + 2 * kMargin - geometry().width);
    const double maxY = std::max(0.0, page.height * m_zoom + 2 * kMargin - geometry().height);
    setScrollPosition({std::clamp(x, 0.0, maxX), std::clamp(y, 0.0, maxY)});
}

void PdfPreview::resetZoom()
{
    if (m_animation)
        m_animation->stop();
    m_anchored = false;
    m_fitted = true;
    m_zoom = fitZoom();
    m_canvas->requestLayout();
    requestLayout();
    setPan(0, 0);
    m_canvas->updateCursor();
}

void PdfPreview::setZoom(double zoom)
{
    m_zoom = zoom;
    // Laid out now, so the pan below is clamped against the new content.
    m_canvas->requestLayout();
    layout();
    if (m_anchored) {
        setPan(frameX(m_zoom) + m_anchorPage.x * m_zoom - m_anchorView.x,
               frameY(m_zoom) + m_anchorPage.y * m_zoom - m_anchorView.y);
    } else {
        setPan(scrollPosition().x, scrollPosition().y);
    }
    if (!(m_animation && m_animation->isRunning()))
        requestRender();
    m_canvas->updateCursor();
}

void PdfPreview::zoomTo(double target, ui::PointF at, bool animate)
{
    target = std::clamp(target, fitZoom(), maxZoom());
    const ui::PointF pan = scrollPosition();
    const ui::SizeF page = pageSize();
    m_anchorPage = {std::clamp((at.x + pan.x - frameX(m_zoom)) / m_zoom, 0.0, page.width),
                    std::clamp((at.y + pan.y - frameY(m_zoom)) / m_zoom, 0.0, page.height)};
    m_anchorView = at;
    m_fitted = target <= fitZoom() + 0.0001;
    if (m_animation)
        m_animation->stop();
    m_anchored = true;
    if (animate && std::abs(target - m_zoom) > 0.0001 && window()) {
        if (!m_animation) {
            m_animation = std::make_unique<ui::Animation>(window());
            m_animation->setDuration(std::chrono::milliseconds(200));
            m_animation->setEasing(ui::Animation::Easing::OutCubic);
            m_animation->onUpdate = [this](double value) {
                setZoom(m_animationFrom + (m_animationTo - m_animationFrom) * value);
            };
            m_animation->onFinished = [this] { requestRender(); };
        }
        m_animationFrom = m_zoom;
        m_animationTo = target;
        m_animation->start();
    } else {
        setZoom(target);
    }
}

// Steps compound on an animation's target, so quick wheel clicks add up.
void PdfPreview::zoomBy(double factor, ui::PointF at, bool animate)
{
    const double base = m_animation && m_animation->isRunning() ? m_animationTo : m_zoom;
    zoomTo(base * factor, at, animate);
}

void PdfPreview::toggleActualSize(ui::PointF at)
{
    if (zoomed())
        zoomTo(fitZoom(), at, true);
    else
        zoomTo(fitZoom() < 1 ? 1 : 2, at, true);
}

void PdfPreview::requestRender()
{
    if (m_sizes.empty() || m_path.empty() || geometry().width <= 0 || geometry().height <= 0)
        return;
    if (m_animation && m_animation->isRunning())
        return;
    constexpr double epsilon = 0.001;
    const bool sameRatio = std::abs(m_renderedRatio - m_ratio) < epsilon;
    if (!m_image.isNull() && !m_failed && m_renderedPage == m_page && sameRatio
        && std::abs(m_renderedZoom - m_zoom) < epsilon)
        return;
    if (m_loading && m_requestedPage == m_page && sameRatio && std::abs(m_requestedZoom - m_zoom) < epsilon)
        return;

    const int page = m_page;
    const double zoom = m_zoom;
    const double ratio = m_ratio;
    m_requestedPage = page;
    m_requestedZoom = zoom;
    m_requestedRatio = ratio;
    m_loading = true;
    m_failed = false;
    const uint64_t generation = ++m_renderGeneration;

    const ui::SizeF size = pageSize();
    double scale = zoom * ratio;
    const double widest = std::max(size.width, size.height);
    if (widest * scale > kMaximumSide)
        scale = kMaximumSide / widest;
    const double pixels = size.width * scale * size.height * scale;
    if (pixels > kMaximumPixels)
        scale *= std::sqrt(kMaximumPixels / pixels);
    const base::Rect region(0, 0, std::max(1, int(std::round(size.width * scale))),
                            std::max(1, int(std::round(size.height * scale))));

    const std::shared_ptr<DocumentHolder> holder = m_document;
    if (onStatusChanged)
        onStatusChanged();
    m_renderJob = base::ThreadPool::global().run(
            [holder, page, scale, region] {
                std::shared_ptr<Lingmo::Pdf::Document> document;
                {
                    std::lock_guard<std::mutex> lock(holder->mutex);
                    if (!holder->opened) {
                        auto opening = Lingmo::Pdf::Document::open(holder->path);
                        if (opening.status == Lingmo::Pdf::Document::Status::Opened && opening.document)
                            document = std::shared_ptr<Lingmo::Pdf::Document>(opening.document.release());
                        holder->document = document;
                        holder->opened = true;
                    } else {
                        document = holder->document;
                    }
                }
                if (!document || page < 0 || page >= document->pageCount())
                    return RenderResult {{}, true};
                const Lingmo::Pdf::Bitmap bitmap = document->render(page, scale, region);
                if (bitmap.isNull())
                    return RenderResult {{}, true};
                return RenderResult {imageFromBitmap(bitmap), false};
            },
            [this, generation, page, zoom, ratio](RenderResult result) {
                if (generation != m_renderGeneration)
                    return;
                m_loading = false;
                m_failed = result.failed || result.image.isNull();
                if (!m_failed) {
                    m_image = std::move(result.image);
                    m_renderedPage = page;
                    m_renderedZoom = zoom;
                    m_renderedRatio = ratio;
                }
                m_canvas->requestPaint();
                if (onStatusChanged)
                    onStatusChanged();
            });
}

void PdfPreview::layout()
{
    const ui::SizeF size = geometry().size();
    if (size != m_lastSize) {
        m_lastSize = size;
        if (m_fitted) {
            const double fit = fitZoom();
            if (std::abs(fit - m_zoom) > 0.0001) {
                m_zoom = fit;
                m_canvas->requestLayout();
            }
        }
        m_canvas->requestLayout();
    }
    ScrollView::layout();
    requestRender();
}

bool PdfPreview::scroll(const ui::ScrollEvent& event)
{
    if (!(event.modifiers & ui::ControlModifier)) {
        // A pan ends a running zoom, or its anchor would pull the view back.
        if (m_animation && m_animation->isRunning()) {
            m_animation->stop();
            setZoom(m_animationTo);
        }
        m_anchored = false;
        return ScrollView::scroll(event);
    }
    if (event.value120Y != 0)
        zoomBy(std::pow(1.25, -event.value120Y / 120.0), m_pointer, true);
    else if (event.deltaY != 0)
        zoomBy(std::pow(1.006, -event.deltaY), m_pointer, false);
    return true;
}

bool PdfPreview::gesture(const ui::GestureEvent& event)
{
    if (event.type == ui::GestureEvent::Type::PinchBegin) {
        m_pinchScale = 1;
        return true;
    }
    if (event.type == ui::GestureEvent::Type::PinchUpdate) {
        const double delta = event.scale / m_pinchScale;
        m_pinchScale = event.scale;
        zoomTo(m_zoom * delta, m_pointer, false);
        return true;
    }
    return event.type == ui::GestureEvent::Type::PinchEnd;
}

void PdfPreview::hoverMove(const ui::PointerEvent& event)
{
    m_pointer = event.position;
}

} // namespace fm
