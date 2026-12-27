// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>

#include "lingmo/graphics/canvas.h"
#include "lingmo/graphics/controls.h"
#include "lingmo/graphics/style_context.h"
#include "lingmo/graphics/widget.h"

namespace render = Lingmo::render;

namespace
{

std::string
readFile( const std::string& path )
{
    std::ifstream file( path );
    if ( !file )
    {
        return { };
    }
    std::ostringstream contents;
    contents << file.rdbuf();
    return contents.str();
}

void
addLabel( render::Widget& root,
          const std::string& text,
          const render::Rect& rect,
          const std::vector< std::string >& classes = { } )
{
    auto label = std::make_unique< render::Label >();
    label->setText( text );
    label->setBounds( rect );
    label->setStyleClasses( classes );
    root.addChild( std::move( label ) );
}

render::Image
renderTheme( const render::StyleSheet& sheet, bool dark )
{
    render::StyleContext context( sheet, dark );
    render::Canvas canvas( 760, 520, 3 );

    const render::Color background
        = context.theme().color( "--background" ).value_or( render::Color { 0xF4, 0xF5, 0xF7 } );
    canvas.clear( background );

    render::Widget root;
    root.setContext( &context );

    auto card = std::make_unique< render::Label >();
    card->setBounds( { 24, 16, 712, 488 } );
    card->addStyleClass( "card" );
    root.addChild( std::move( card ) );

    addLabel( root, "lingmo-graphics", { 48, 40, 400, 36 }, { "title" } );
    addLabel( root, "CSS 主题与独立参考控件", { 48, 78, 400, 24 }, { "muted" } );

    auto save = std::make_unique< render::Button >();
    save->setText( "保存" );
    save->setStyleId( "save" );
    save->setStyleClasses( { "primary" } );
    save->setBounds( { 48, 128, 112, 40 } );
    root.addChild( std::move( save ) );

    auto cancel = std::make_unique< render::Button >();
    cancel->setText( "取消" );
    cancel->setStyleClasses( { "secondary" } );
    cancel->setBounds( { 172, 128, 112, 40 } );
    root.addChild( std::move( cancel ) );

    auto hovered = std::make_unique< render::Button >();
    hovered->setText( "悬停" );
    hovered->setBounds( { 296, 128, 112, 40 } );
    hovered->setState( "hover", true );
    root.addChild( std::move( hovered ) );

    auto disabled = std::make_unique< render::Button >();
    disabled->setText( "禁用" );
    disabled->setBounds( { 420, 128, 112, 40 } );
    disabled->setState( "disabled", true );
    root.addChild( std::move( disabled ) );

    auto focused = std::make_unique< render::Button >();
    focused->setText( "聚焦" );
    focused->setStyleClasses( { "outline" } );
    focused->setBounds( { 544, 128, 112, 40 } );
    focused->setState( "focus", true );
    root.addChild( std::move( focused ) );

    auto field = std::make_unique< render::TextField >();
    field->setPlaceholder( "搜索设置…" );
    field->setBounds( { 48, 208, 320, 42 } );
    root.addChild( std::move( field ) );

    auto filled = std::make_unique< render::TextField >();
    filled->setText( "LingmoOS" );
    filled->setBounds( { 388, 208, 320, 42 } );
    root.addChild( std::move( filled ) );

    auto checked = std::make_unique< render::CheckBox >();
    checked->setText( "启用动画" );
    checked->setState( "checked", true );
    checked->setBounds( { 48, 278, 200, 28 } );
    root.addChild( std::move( checked ) );

    auto unchecked = std::make_unique< render::CheckBox >();
    unchecked->setText( "显示电池百分比" );
    unchecked->setBounds( { 48, 316, 240, 28 } );
    root.addChild( std::move( unchecked ) );

    auto switchOn = std::make_unique< render::Switch >();
    switchOn->setState( "checked", true );
    switchOn->setBounds( { 48, 372, 60, 32 } );
    root.addChild( std::move( switchOn ) );

    auto switchOff = std::make_unique< render::Switch >();
    switchOff->setBounds( { 128, 372, 60, 32 } );
    root.addChild( std::move( switchOff ) );

    addLabel( root, "命名空间 render::；样式由独立引擎解析。", { 48, 440, 640, 24 }, { "muted" } );

    root.paint( canvas );
    return canvas.image();
}

}  // namespace

int
main( int argc, char** argv )
{
    std::string themePath;
    if ( argc > 1 )
    {
        themePath = argv[ 1 ];
    }
    else
    {
        const std::string source = std::string( LINGMO_GRAPHICS_DEMO_DIR ) + "/theme.css";
        themePath = std::filesystem::exists( source ) ? source : "/usr/share/lingmo-graphics/theme.css";
    }

    const std::string outputDirectory = argc > 2 ? argv[ 2 ] : ".";

    const std::string text = readFile( themePath );
    if ( text.empty() )
    {
        std::cerr << "Cannot read theme file: " << themePath << "\n";
        return 1;
    }

    const render::ParseResult parsed = render::StyleSheet::parse( text );
    for ( const render::ParseError& error : parsed.errors )
    {
        std::cerr << themePath << ":" << error.line << ":" << error.column << ": " << error.message << "\n";
    }
    if ( !parsed.ok() )
    {
        std::cerr << "Theme has " << parsed.errors.size() << " parse error(s)\n";
        return 1;
    }

    std::filesystem::create_directories( outputDirectory );

    for ( const bool dark : { false, true } )
    {
        const render::Image image = renderTheme( parsed.sheet, dark );
        const std::string path = outputDirectory + ( dark ? "/demo-dark.png" : "/demo-light.png" );
        std::string error;
        if ( !image.savePng( path, &error ) )
        {
            std::cerr << "Cannot save " << path << ": " << error << "\n";
            return 1;
        }
        std::cout << "Wrote " << path << "\n";
    }

    const render::Theme light = render::Theme::fromStyleSheet( parsed.sheet, false );
    if ( const auto background = light.color( "--background" ) )
    {
        std::cout << "Light background: #" << std::hex << ( background->argb() & 0xFFFFFFu ) << std::dec << "\n";
    }

    return 0;
}
