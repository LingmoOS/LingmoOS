// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

#include "lingmo/graphics/icon.h"
#include "lingmo/graphics/widget.h"

namespace Lingmo::render
{

class Button : public Widget
{
public:
    Button();

    void setText( std::string text );
    const std::string& text() const { return m_text; }

protected:
    void paintSelf( Canvas& canvas ) const override;

private:
    std::string m_text;
};

class Label : public Widget
{
public:
    Label();

    void setText( std::string text );
    const std::string& text() const { return m_text; }

protected:
    void paintSelf( Canvas& canvas ) const override;

private:
    std::string m_text;
};

class CheckBox : public Widget
{
public:
    CheckBox();

    void setText( std::string text );
    const std::string& text() const { return m_text; }

protected:
    void paintSelf( Canvas& canvas ) const override;

private:
    std::string m_text;
};

class Switch : public Widget
{
public:
    Switch();

    // A custom knob icon, as BeerCSS's `.switch.icon` uses. Without one the
    // knob shows a check mark while it is on.
    void setIcon( std::optional< Icon > icon );
    // Optional glyph shown instead of the off icon while the switch is on.
    void setCheckedIcon( std::optional< Icon > icon );
    void clearIcon() { m_icon.reset(); m_checked_icon.reset(); }
    const std::optional< Icon >& icon() const { return m_icon; }

protected:
    void paintSelf( Canvas& canvas ) const override;

private:
    std::optional< Icon > m_icon;
    std::optional< Icon > m_checked_icon;
};

class TextField : public Widget
{
public:
    TextField();

    void setText( std::string text );
    void setPlaceholder( std::string placeholder );

protected:
    void paintSelf( Canvas& canvas ) const override;

private:
    std::string m_text;
    std::string m_placeholder;
};

}  // namespace Lingmo::render
