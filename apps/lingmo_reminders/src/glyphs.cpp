// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "glyphs.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "ui/painter.h"
#include "ui/path.h"
#include "ui/theme.h"

namespace Reminders::glyphs {
namespace {

using ui::Color;
using ui::Painter;
using ui::Path;
using ui::PointF;
using ui::RectF;

// 24x24 units mapped into the box, so every glyph is written at the size a
// designer would draw it and scaled by one factor.
class Sketch
{
public:
    Sketch(Painter& painter, const RectF& box, double stroke)
        : m_painter(painter)
        , m_size(std::min(box.width, box.height))
        , m_x(box.x + (box.width - m_size) / 2)
        , m_y(box.y + (box.height - m_size) / 2)
        , m_stroke(stroke)
    {
    }

    PointF at(double x, double y) const { return {m_x + x * m_size / 24.0, m_y + y * m_size / 24.0}; }
    double unit(double value) const { return value * m_size / 24.0; }

    void line(double x1, double y1, double x2, double y2, const Color& color) const
    {
        m_painter.drawLine(at(x1, y1), at(x2, y2), color, m_stroke);
    }
    void dot(double cx, double cy, double radius, const Color& color) const
    {
        const PointF centre = at(cx, cy);
        const double r = unit(radius);
        m_painter.fillEllipse({centre.x - r, centre.y - r, r * 2, r * 2}, color);
    }
    void ring(double cx, double cy, double radius, const Color& color) const
    {
        const PointF centre = at(cx, cy);
        const double r = unit(radius);
        m_painter.strokeRoundedRect({centre.x - r, centre.y - r, r * 2, r * 2}, r, color,
                                    std::max(1, int(std::lround(m_stroke))));
    }
    void rect(double x, double y, double w, double h, double radius, const Color& color) const
    {
        const PointF topLeft = at(x, y);
        m_painter.strokeRoundedRect({topLeft.x, topLeft.y, unit(w), unit(h)}, unit(radius), color,
                                    std::max(1, int(std::lround(m_stroke))));
    }
    void filledRect(double x, double y, double w, double h, double radius, const Color& color) const
    {
        const PointF topLeft = at(x, y);
        m_painter.fillRoundedRect({topLeft.x, topLeft.y, unit(w), unit(h)}, unit(radius), color);
    }

    void lineTo(double x, double y) { m_path.lineTo(at(x, y)); }
    void curveTo(double c1x, double c1y, double c2x, double c2y, double x, double y)
    {
        m_path.cubicTo(at(c1x, c1y), at(c2x, c2y), at(x, y));
    }
    void close() { m_path.close(); }
    void start(double x, double y) { m_path.moveTo(at(x, y)); }
    void fill(const Color& color)
    {
        m_path.close();
        m_painter.fillPath(m_path, color);
        m_path = Path();
    }
    void stroke(const Color& color)
    {
        m_painter.strokePath(m_path, color, m_stroke);
        m_path = Path();
    }
    // Points in 24-unit space, filled as one closed shape.
    void polygon(const std::vector<PointF>& points, const Color& color) const
    {
        if (points.size() < 3)
            return;
        Path path;
        bool first = true;
        for (const PointF& point : points) {
            const PointF scaled = at(point.x, point.y);
            if (first) {
                path.moveTo(scaled);
                first = false;
            } else {
                path.lineTo(scaled);
            }
        }
        path.close();
        m_painter.fillPath(path, color);
    }
    double strokeWidth() const { return m_stroke; }

private:
    Painter& m_painter;
    double m_size;
    double m_x;
    double m_y;
    double m_stroke;
    Path m_path;
};

void calendar(Sketch& s, const Color& c, bool grid)
{
    s.rect(3.5, 5, 17, 15.5, 3, c);
    s.line(3.5, 9.5, 20.5, 9.5, c);
    s.line(8, 3.2, 8, 6.4, c);
    s.line(16, 3.2, 16, 6.4, c);
    if (grid) {
        s.dot(8.2, 13, 1.15, c);
        s.dot(12, 13, 1.15, c);
        s.dot(15.8, 13, 1.15, c);
        s.dot(8.2, 16.8, 1.15, c);
        s.dot(12, 16.8, 1.15, c);
    } else {
        s.line(12, 12, 12, 15.4, c);
        s.line(12, 15.4, 14.6, 15.4, c);
    }
}

void tray(Sketch& s, const Color& c)
{
    s.rect(2.8, 5.5, 18.4, 13.5, 3, c);
    s.line(2.8, 13, 8, 13, c);
    s.line(16, 13, 21.2, 13, c);
    // The lips that make a tray read as one, rather than a plain box.
    s.start(8, 13);
    s.curveTo(9.2, 13, 9.6, 15.6, 12, 15.6);
    s.curveTo(14.4, 15.6, 14.8, 13, 16, 13);
    s.stroke(c);
}

void flagGlyph(Sketch& s, const Color& c)
{
    s.line(5.6, 3.2, 5.6, 21, c);
    s.start(5.6, 4);
    s.lineTo(18.4, 4);
    s.lineTo(18.4, 13.2);
    s.lineTo(5.6, 13.2);
    s.fill(c);
}

void personGlyph(Sketch& s, const Color& c)
{
    s.dot(12, 7.6, 3.6, c);
    s.start(4.8, 20.4);
    s.curveTo(4.8, 15.2, 8, 12.6, 12, 12.6);
    s.curveTo(16, 12.6, 19.2, 15.2, 19.2, 20.4);
    s.close();
    s.fill(c);
}

void listGlyph(Sketch& s, const Color& c)
{
    for (int row = 0; row < 3; ++row) {
        const double y = 6.6 + row * 5.4;
        s.dot(4.6, y, 1.35, c);
        s.line(9, y, row == 2 ? 16.5 : 20, y, c);
    }
}

void heartGlyph(Sketch& s, const Color& c)
{
    s.start(12, 20.4);
    s.curveTo(6.2, 16.4, 3.2, 13.2, 3.2, 9.2);
    s.curveTo(3.2, 6.2, 5.4, 4.2, 8.2, 4.2);
    s.curveTo(10.2, 4.2, 11.2, 5.2, 12, 6.8);
    s.curveTo(12.8, 5.2, 13.8, 4.2, 15.8, 4.2);
    s.curveTo(18.6, 4.2, 20.8, 6.2, 20.8, 9.2);
    s.curveTo(20.8, 13.2, 17.8, 16.4, 12, 20.4);
    s.fill(c);
}

void starGlyph(Sketch& s, const Color& c)
{
    std::vector<PointF> points;
    for (int i = 0; i < 10; ++i) {
        const double radius = (i % 2 == 0) ? 8.6 : 3.7;
        const double rad = (-90 + i * 36) * std::numbers::pi / 180.0;
        points.push_back({12 + std::cos(rad) * radius, 12.4 + std::sin(rad) * radius});
    }
    s.polygon(points, c);
}

void tentGlyph(Sketch& s, const Color& c)
{
    s.start(12, 4.4);
    s.lineTo(21.4, 19.8);
    s.lineTo(2.6, 19.8);
    s.close();
    s.fill(c);
}

void pizzaGlyph(Sketch& s, const Color& c)
{
    s.start(12, 3.6);
    s.lineTo(21.2, 20.2);
    s.lineTo(2.8, 20.2);
    s.close();
    s.fill(c);
}

void bookGlyph(Sketch& s, const Color& c)
{
    s.rect(4.4, 3.4, 15.2, 17.2, 2.4, c);
    s.line(7.4, 3.4, 7.4, 20.6, c);
    s.line(10.4, 8, 16.4, 8, c);
    s.line(10.4, 11.4, 16.4, 11.4, c);
}

void sunGlyph(Sketch& s, const Color& c)
{
    s.dot(12, 12, 4.2, c);
    for (int i = 0; i < 8; ++i) {
        const double angle = i * 45 * std::numbers::pi / 180.0;
        s.line(12 + std::cos(angle) * 6.6, 12 + std::sin(angle) * 6.6,
               12 + std::cos(angle) * 9, 12 + std::sin(angle) * 9, c);
    }
}

void bubbleGlyph(Sketch& s, const Color& c)
{
    s.filledRect(3, 4.6, 18, 12.4, 4.2, c);
    s.start(9, 16.4);
    s.lineTo(7.2, 20.6);
    s.lineTo(13, 16.6);
    s.fill(c);
}

void peopleGlyph(Sketch& s, const Color& c)
{
    s.dot(9, 8.4, 3.1, c);
    s.start(2.8, 19.6);
    s.curveTo(2.8, 15, 5.4, 13, 9, 13);
    s.curveTo(12.6, 13, 15.2, 15, 15.2, 19.6);
    s.close();
    s.fill(c);
    s.dot(16.6, 9, 2.5, c);
    s.start(15.4, 13.4);
    s.curveTo(18.8, 13.6, 21.2, 15.6, 21.2, 19.6);
    s.lineTo(16.4, 19.6);
    s.stroke(c);
}

void gearGlyph(Sketch& s, const Color& c)
{
    s.ring(12, 12, 7.6, c);
    s.ring(12, 12, 2.6, c);
    for (int i = 0; i < 8; ++i) {
        const double angle = i * 45 * std::numbers::pi / 180.0;
        s.line(12 + std::cos(angle) * 7.4, 12 + std::sin(angle) * 7.4,
               12 + std::cos(angle) * 9.6, 12 + std::sin(angle) * 9.6, c);
    }
}

void shareGlyph(Sketch& s, const Color& c)
{
    s.line(12, 15.6, 12, 3.6, c);
    s.start(8.2, 7.2);
    s.lineTo(12, 3.4);
    s.lineTo(15.8, 7.2);
    s.stroke(c);
    s.start(5.4, 12.4);
    s.lineTo(5.4, 20.4);
    s.lineTo(18.6, 20.4);
    s.lineTo(18.6, 12.4);
    s.stroke(c);
}

void sortGlyph(Sketch& s, const Color& c)
{
    s.line(4, 6.4, 20, 6.4, c);
    s.line(4, 12, 14.6, 12, c);
    s.line(4, 17.6, 9.4, 17.6, c);
}

void plusGlyph(Sketch& s, const Color& c)
{
    s.line(12, 4.6, 12, 19.4, c);
    s.line(4.6, 12, 19.4, 12, c);
}

void searchGlyph(Sketch& s, const Color& c)
{
    s.ring(10.4, 10.4, 6.4, c);
    s.line(15.4, 15.4, 20.4, 20.4, c);
}

void chevron(Sketch& s, const Color& c)
{
    s.start(7.6, 10);
    s.lineTo(12, 14.4);
    s.lineTo(16.4, 10);
    s.stroke(c);
}

void sidebarGlyph(Sketch& s, const Color& c)
{
    s.rect(3, 5, 18, 14, 2.6, c);
    s.line(9.6, 5, 9.6, 19, c);
}

void rowsGlyph(Sketch& s, const Color& c)
{
    s.rect(3.4, 5.4, 17.2, 13.2, 2.4, c);
    s.line(3.4, 10, 20.6, 10, c);
    s.line(3.4, 14.2, 20.6, 14.2, c);
    s.rect(6.2, 2.4, 11.6, 3.6, 1.2, c);
}

// The mark a reminder that comes back round carries: a ring with a gap at the
// top and an arrow head closing it.
void repeatGlyph(Sketch& s, const Color& c)
{
    s.start(8.4, 4.9);
    s.curveTo(5.0, 6.2, 3.3, 9.8, 4.2, 13.6);
    s.curveTo(5.1, 17.8, 9.2, 20.4, 13.5, 19.5);
    s.curveTo(17.4, 18.7, 19.8, 15.2, 19.5, 11.2);
    s.curveTo(19.3, 8.4, 17.9, 6.1, 15.8, 4.7);
    s.stroke(c);
    // The head sits in the gap, turned the way the ring turns.
    s.polygon({{13.3, 2.2}, {13.3, 6.2}, {17.8, 4.2}}, c);
}

} // namespace

void draw(Painter& painter, const std::string& name, const RectF& box, const Color& color,
          double stroke)
{
    Sketch sketch(painter, box, stroke);
    if (name == "calendar") {
        calendar(sketch, color, false);
    } else if (name == "calendar-grid") {
        calendar(sketch, color, true);
    } else if (name == "tray") {
        tray(sketch, color);
    } else if (name == "flag") {
        flagGlyph(sketch, color);
    } else if (name == "check") {
        sketch.start(5.2, 12.6);
        sketch.lineTo(9.8, 17.2);
        sketch.lineTo(18.8, 7.4);
        sketch.stroke(color);
    } else if (name == "person") {
        personGlyph(sketch, color);
    } else if (name == "list") {
        listGlyph(sketch, color);
    } else if (name == "heart") {
        heartGlyph(sketch, color);
    } else if (name == "star") {
        starGlyph(sketch, color);
    } else if (name == "tent") {
        tentGlyph(sketch, color);
    } else if (name == "pizza") {
        pizzaGlyph(sketch, color);
    } else if (name == "book") {
        bookGlyph(sketch, color);
    } else if (name == "sun") {
        sunGlyph(sketch, color);
    } else if (name == "bubble") {
        bubbleGlyph(sketch, color);
    } else if (name == "people") {
        peopleGlyph(sketch, color);
    } else if (name == "gear") {
        gearGlyph(sketch, color);
    } else if (name == "share") {
        shareGlyph(sketch, color);
    } else if (name == "sort") {
        sortGlyph(sketch, color);
    } else if (name == "plus") {
        plusGlyph(sketch, color);
    } else if (name == "search") {
        searchGlyph(sketch, color);
    } else if (name == "chevron-down") {
        chevron(sketch, color);
    } else if (name == "sidebar") {
        sidebarGlyph(sketch, color);
    } else if (name == "rows") {
        rowsGlyph(sketch, color);
    } else if (name == "repeat") {
        repeatGlyph(sketch, color);
    }
}

} // namespace Reminders::glyphs
