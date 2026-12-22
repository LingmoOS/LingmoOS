// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "widgets/useravatar.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include <unicode/unistr.h>
#include <unicode/utf16.h>

#include "base/transform.h"
#include "ui/animation.h"
#include "ui/image_view.h"
#include "ui/cell_layout.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "widgets/metrics.h"

using namespace Lingmo;
using namespace Lingmo::ui;

namespace settings {

namespace {

std::string avatarInitial(const std::string& name)
{
    // The first character, upper case, as QString::charAt(0).toUpper() gives it.
    icu::UnicodeString text = icu::UnicodeString::fromUTF8(name);
    std::string initial = "?";
    if (!text.isEmpty()) {
        icu::UnicodeString first = text.tempSubString(0, text.length() > 0 && U16_IS_LEAD(text[0]) ? 2 : 1);
        first.toUpper();
        initial.clear();
        first.toUTF8String(initial);
    }
    return initial;
}

} // namespace

class UserAvatar::EditOverlay : public View
{
public:
    explicit EditOverlay(UserAvatar* avatar)
        : m_avatar(avatar)
    {
    }

protected:
    void paint(Painter& painter) override
    {
        const double t = m_avatar->m_hover;
        if (t <= 0)
            return;
        painter.fillEllipse(localRect(), Color {0, 0, 0, 255}.withAlpha(0.35 * t));
        // The pencil on its 24 by 24 grid, drawn 18 across and centred.
        constexpr double kIcon = 18;
        Path pencil;
        pencil.moveTo(13.26, 3.59997);
        pencil.lineTo(5.04997, 12.29);
        pencil.cubicTo(4.73997, 12.62, 4.43997, 13.27, 4.37997, 13.72);
        pencil.lineTo(4.00997, 16.96);
        pencil.cubicTo(3.87997, 18.13, 4.71997, 18.93, 5.87997, 18.73);
        pencil.lineTo(9.09997, 18.18);
        pencil.cubicTo(9.54997, 18.1, 10.18, 17.77, 10.49, 17.43);
        pencil.lineTo(18.7, 8.73997);
        pencil.cubicTo(20.12, 7.23997, 20.76, 5.52997, 18.55, 3.43997);
        pencil.cubicTo(16.35, 1.36997, 14.68, 2.09997, 13.26, 3.59997);
        pencil.close();
        pencil.moveTo(11.89, 5.05005);
        pencil.cubicTo(12.32, 7.81005, 14.56, 9.92005, 17.34, 10.2);
        pencil.moveTo(3, 22);
        pencil.lineTo(21, 22);
        const double scale = kIcon / 24;
        const base::AffineTransform place(scale, 0, 0, scale, rounding::centeredStart(geometry().width, kIcon),
                                          rounding::centeredStart(geometry().height, kIcon));
        painter.strokePath(pencil.transformed(place), Color {255, 255, 255, 255}.withAlpha(t), 1.5,
                           LineCap::Round, LineJoin::Round);
    }

private:
    UserAvatar* m_avatar;
};

UserAvatar::UserAvatar(double size, bool editable)
    : m_size(size)
    , m_editable(editable)
{
    m_initial = addChild<Label>();
    m_initial->setFontSize(std::max(10.0, 22 * m_size / kSize));
    // Drawn once decoded; the initial shows until then.
    m_picture = addChild<ImageView>();
    m_picture->setCornerRadius(m_size / 2);
    m_picture->onStatusChanged = [this](ImageView::Status) {
        requestLayout();
        requestPaint();
    };
    if (m_editable)
        m_overlay = addChild<EditOverlay>(this);
}

UserAvatar::~UserAvatar() = default;

void UserAvatar::setUserName(const std::string& name)
{
    m_initial->setText(avatarInitial(name));
    requestLayout();
}

void UserAvatar::setPicture(const std::string& path)
{
    if (path == m_picture->source())
        return;
    m_picture->setSource(path);
    requestLayout();
    requestPaint();
}

void UserAvatar::setOnAccent(bool onAccent)
{
    if (onAccent == m_onAccent)
        return;
    m_onAccent = onAccent;
    requestLayout();
    requestPaint();
}

void UserAvatar::layout()
{
    const Theme& theme = Theme::current();
    m_initial->setColor(m_onAccent ? theme.highlightedText : theme.disabledText);
    const SizeF size = m_initial->sizeHint();
    m_initial->setGeometry({rounding::centeredStart(m_size, size.width),
                            rounding::centeredStart(m_size, size.height), size.width, size.height});
    m_initial->setVisible(!hasPicture());
    m_picture->setGeometry(localRect());
    if (m_overlay)
        m_overlay->setGeometry(localRect());
}

void UserAvatar::paint(Painter& painter)
{
    // The account's initial, as on the lock screen, for an account with no
    // picture: the icon theme has no avatar that size.
    if (!hasPicture()) {
        const Theme& theme = Theme::current();
        const Color fill = m_onAccent ? theme.highlightedText.withAlpha(0.2) : theme.text.withAlpha(0.12);
        painter.fillEllipse(localRect(), fill);
    }
}

void UserAvatar::pointerRelease(const PointerEvent& event)
{
    if (m_editable && event.button == MouseButton::Left && localRect().contains(event.position) && onClicked)
        onClicked();
}

void UserAvatar::pointerEnter()
{
    if (m_editable)
        setHovered(true);
}

void UserAvatar::pointerLeave()
{
    if (m_editable)
        setHovered(false);
}

bool UserAvatar::hasPicture() const
{
    return m_picture->status() == ImageView::Status::Ready;
}

void UserAvatar::setHovered(bool hovered)
{
    Window* window = this->window();
    if (!window) {
        setHover(hovered ? 1 : 0);
        return;
    }
    if (!m_hoverAnimation) {
        m_hoverAnimation = std::make_unique<Animation>(window);
        m_hoverAnimation->setDuration(std::chrono::milliseconds(80));
        m_hoverAnimation->setEasing(Animation::Easing::OutQuad);
        m_hoverAnimation->onUpdate = [this](double value) {
            setHover(m_hoverFrom + (m_hoverTarget - m_hoverFrom) * value);
        };
    }
    // From wherever it is now, as a Behavior retargets.
    m_hoverFrom = m_hover;
    m_hoverTarget = hovered ? 1 : 0;
    m_hoverAnimation->stop();
    m_hoverAnimation->start();
}

void UserAvatar::setHover(double value)
{
    m_hover = value;
    // A picture shows through the dim; an initial would cross the pencil.
    m_initial->setOpacity(1 - value);
    if (m_overlay)
        m_overlay->requestPaint();
}

} // namespace settings
