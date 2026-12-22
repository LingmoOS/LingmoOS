// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <string>

#include "ui/view.h"

namespace Lingmo::ui {
class Animation;
class ImageView;
class Label;
}

namespace settings {

// An account's picture in a circle, or its upper-case initial as on the lock
// screen when the account has no picture. The same avatar is used on the
// Users page and in the sidebar identity row; with editable set, hovering dims
// it under a pencil because a click changes the picture.
class UserAvatar : public Lingmo::ui::View
{
public:
    static constexpr double kSize = 48;

    explicit UserAvatar(double size = kSize, bool editable = true);
    ~UserAvatar() override;

    void setUserName(const std::string& name);
    void setPicture(const std::string& path);
    // The selected sidebar row sits on the accent; the initial turns white
    // there so it reads like the other sidebar glyphs.
    void setOnAccent(bool onAccent);
    double size() const { return m_size; }

    Lingmo::ui::SizeF sizeHint() const override { return {m_size, m_size}; }
    bool acceptsPointer() const override { return m_editable; }
    Lingmo::ui::CursorShape cursorShape() const override
    {
        return m_editable ? Lingmo::ui::CursorShape::Pointer : Lingmo::ui::CursorShape::Default;
    }

    std::function<void()> onClicked;

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;
    void pointerRelease(const Lingmo::ui::PointerEvent& event) override;
    void pointerEnter() override;
    void pointerLeave() override;

private:
    class EditOverlay;

    bool hasPicture() const;
    void setHovered(bool hovered);
    void setHover(double value);

    Lingmo::ui::Label* m_initial = nullptr;
    Lingmo::ui::ImageView* m_picture = nullptr;
    EditOverlay* m_overlay = nullptr;
    std::unique_ptr<Lingmo::ui::Animation> m_hoverAnimation;
    double m_size = kSize;
    bool m_editable = true;
    bool m_onAccent = false;
    double m_hover = 0;
    double m_hoverFrom = 0;
    double m_hoverTarget = 0;
};

} // namespace settings
