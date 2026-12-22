// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>
#include <atomic>
#include <optional>
#include <string>
#include <vector>
#include "pagetest.h"
#include "input_test_support.h"
#include "base/dbus.h"
#include "base/settings.h"
#include "base/paths.h"
#include "ui/icon.h"
#include "ui/test_input.h"
#include "widgets/choicerow.h"
#include "widgets/imageselectionitem.h"
#include "widgets/listrow.h"
#include "window/page.h"
using namespace Lingmo::ui;
using settings::testing::ServiceThread;
using settings::testing::findView;
using settings::testing::hasSessionBus;
using settings::testing::waitFor;
using settings::testing::waitForNameGone;
namespace {
void checkChoices(View* view){
 if(auto* row=dynamic_cast<settings::ChoiceRow*>(view)){
  const auto box=row->options()->geometry();EXPECT_GE(box.x,0);EXPECT_LE(box.right(),row->geometry().width+.5);
  for(const auto& child:row->options()->children()){EXPECT_GT(child->geometry().width,0);EXPECT_LE(child->geometry().right(),box.width+.5);}
 }
 for(const auto& child:view->children())checkChoices(child.get());
}
Icon* checkIcon(View* view){
 for(const auto& child:view->children())if(auto* icon=dynamic_cast<Icon*>(child.get()))return icon;
 return nullptr;
}
void clickView(Window& window,View* view){
 const RectF box=view->geometry();
 TestInput::click(window,view->mapToWindow({box.width/2,box.height/2}));
}
struct FakeAppearance{
 std::atomic<bool> dark{false};
 std::atomic<int> schedule{0};
 std::atomic<int> accent{0};
};
std::shared_ptr<void> serveAppearance(Lingmo::base::dbus::Connection& bus,FakeAppearance& fake){
 using namespace Lingmo::base;
 auto object=std::make_shared<dbus::Object>(&bus,"/org/lingmo/Services/Appearance","org.lingmo.Services.Appearance");
 object->addProperty("isDarkMode",[&fake]{return fake.dark.load();});
 object->addProperty("darkModeSchedule",[&fake]{return int32_t(fake.schedule.load());});
 object->addProperty("accentColor",[&fake]{return int32_t(fake.accent.load());});
 object->addProperty("controlStyle",[]{return int32_t(0);});
 object->addMethod("setDarkMode",[&fake,object=object.get()](bool value){
  fake.dark=value;object->emitSignal("darkModeChanged",value);
 });
 object->addMethod("setDarkModeSchedule",[&fake,object=object.get()](int32_t value){
  fake.schedule=value;object->emitSignal("darkModeScheduleChanged",value);
 });
 object->addMethod("setAccentColor",[&fake,object=object.get()](int32_t value){
  fake.accent=value;object->emitSignal("accentColorChanged",value);
 });
 object->addMethod("setControlStyle",[](int32_t){});
 object->addSignal("darkModeChanged","b");
 object->addSignal("darkModeScheduleChanged","i");
 object->addSignal("accentColorChanged","i");
 object->addSignal("controlStyleChanged","i");
 object->publish();
 return object;
}
struct AppearanceServiceTest: ::testing::Test{
 void SetUp() override{
  if(!hasSessionBus())GTEST_SKIP()<<"no session bus";
  service.emplace("org.lingmo.Services",[this](Lingmo::base::dbus::Connection& bus){return serveAppearance(bus,fake);});
  ASSERT_TRUE(service->start());
 }
 void TearDown() override{
  if(!service)return;
  service.reset();
  waitForNameGone("org.lingmo.Services");
 }
 FakeAppearance fake;
 std::optional<ServiceThread> service;
};
}
TEST(AppearanceLayout, ChoicesFitNarrowAndWideWindows){
 PageFixture page("appearance");
 for(double width:{640.0,1000.0}){page.window->window().resize({width,820});page.window->window().grab();checkChoices(page.window->window().contentView());}
}
TEST(AppearanceLayout, WidgetStyleWritesSharedDesktopSetting){
 PageFixture page("appearance");auto& window=page.window->window();
 auto* mono=findView<settings::ImageSelectionItem>(window.contentView(),"appearance:widget-style-1");ASSERT_NE(mono,nullptr);
 mono->onClicked();window.grab();EXPECT_TRUE(mono->isChecked());
 EXPECT_EQ(Lingmo::base::Settings(Lingmo::base::paths::lingmoConfig("filemanager")).intValue("DesktopWidgets/colorMode",0),1);
 auto* full=findView<settings::ImageSelectionItem>(window.contentView(),"appearance:widget-style-2");ASSERT_NE(full,nullptr);full->onClicked();window.grab();EXPECT_TRUE(full->isChecked());EXPECT_FALSE(mono->isChecked());
}
TEST(AppearanceLayout, ControlStyleWritesSharedServiceSetting){
 PageFixture page("appearance");auto& window=page.window->window();
 auto* classic=findView<settings::ImageSelectionItem>(window.contentView(),"appearance:control-style-0");ASSERT_NE(classic,nullptr);
 auto* liquid=findView<settings::ImageSelectionItem>(window.contentView(),"appearance:control-style-1");ASSERT_NE(liquid,nullptr);
 liquid->onClicked();window.grab();EXPECT_TRUE(liquid->isChecked());EXPECT_FALSE(classic->isChecked());
 EXPECT_EQ(Lingmo::base::Settings(Lingmo::base::paths::lingmoConfig("services")).intValue("Appearance/ControlStyle",0),1);
 classic->onClicked();window.grab();EXPECT_TRUE(classic->isChecked());EXPECT_FALSE(liquid->isChecked());
 EXPECT_EQ(Lingmo::base::Settings(Lingmo::base::paths::lingmoConfig("services")).intValue("Appearance/ControlStyle",0),0);
}
TEST(AppearanceLayout, ThemeControlsAndPageLinksArePresentAndFit){
 PageFixture page("appearance");auto& window=page.window->window();
 for(const char* name:{"appearance:modes","appearance:mode-grid","appearance:mode-auto","appearance:mode-light","appearance:mode-dark",
                       "appearance:accent","appearance:accent-options","appearance:widget-card","appearance:control-card",
                       "appearance:menu-bar","appearance:desktop-dock","appearance:fonts","appearance:icontheme","appearance:cursortheme"})
  EXPECT_NE(findView<View>(window.contentView(),name),nullptr)<<name;
 auto* grid=findView<View>(window.contentView(),"appearance:mode-grid");ASSERT_NE(grid,nullptr);
 auto* options=findView<View>(window.contentView(),"appearance:accent-options");ASSERT_NE(options,nullptr);
 for(double width:{640.0,1000.0}){
  window.resize({width,820});window.grab();
  double lastRight=-1;
  for(const auto& child:grid->children()){
   const RectF box=child->geometry();
   EXPECT_GT(box.width,40);EXPECT_GT(box.height,40);
   EXPECT_GE(box.x,-.5);EXPECT_LE(box.right(),grid->geometry().width+.5);
   EXPECT_GE(box.x,lastRight-.5);lastRight=box.right();
  }
  ASSERT_EQ(options->children().size(),7u);
  const RectF row=options->geometry();
  EXPECT_GE(row.x,0);EXPECT_LE(row.right(),options->parent()->geometry().width+.5);
  for(const auto& child:options->children()){
   const RectF box=child->geometry();
   EXPECT_GT(box.width,0);EXPECT_GE(box.x,-.5);EXPECT_LE(box.right(),row.width+.5);
  }
 }
}
TEST(AppearanceLayout, PageLinksOpenTheRealPages){
 PageFixture page("appearance");auto& window=page.window->window();
 struct Link{const char* name;const char* title;};
 const std::vector<Link> links={{"appearance:menu-bar","Menu Bar"},{"appearance:desktop-dock","Desktop & Dock"},
                               {"appearance:fonts","Fonts"},{"appearance:icontheme","Icon Theme"},{"appearance:cursortheme","Cursor Style"}};
 for(size_t i=0;i<links.size();++i){
  if(i){page.window->switchToPage("appearance");window.grab();}
  auto* item=findView<settings::NavigationItem>(window.contentView(),links[i].name);
  ASSERT_NE(item,nullptr)<<links[i].name;ASSERT_TRUE(item->onClicked);
  item->onClicked();window.grab();
  EXPECT_EQ(page.window->currentPage()->title(),links[i].title);
 }
}
TEST_F(AppearanceServiceTest, ModeAndAccentUseTheAppearanceService){
 PageFixture page("appearance");auto& window=page.window->window();window.grab();
 auto* autoTile=findView<View>(window.contentView(),"appearance:mode-auto");ASSERT_NE(autoTile,nullptr);
 auto* lightTile=findView<View>(window.contentView(),"appearance:mode-light");ASSERT_NE(lightTile,nullptr);
 auto* darkTile=findView<View>(window.contentView(),"appearance:mode-dark");ASSERT_NE(darkTile,nullptr);
 auto* autoCheck=checkIcon(autoTile);auto* lightCheck=checkIcon(lightTile);auto* darkCheck=checkIcon(darkTile);
 ASSERT_NE(autoCheck,nullptr);ASSERT_NE(lightCheck,nullptr);ASSERT_NE(darkCheck,nullptr);
 EXPECT_TRUE(lightCheck->isVisible());EXPECT_FALSE(autoCheck->isVisible());EXPECT_FALSE(darkCheck->isVisible());
 clickView(window,darkTile);
 ASSERT_TRUE(waitFor([&]{return fake.dark.load()&&fake.schedule.load()==0;}));
 ASSERT_TRUE(waitFor([&]{return darkCheck->isVisible()&&!lightCheck->isVisible();}));
 clickView(window,autoTile);
 ASSERT_TRUE(waitFor([&]{return fake.schedule.load()==1;}));
 ASSERT_TRUE(waitFor([&]{return autoCheck->isVisible()&&!darkCheck->isVisible();}));
 clickView(window,lightTile);
 ASSERT_TRUE(waitFor([&]{return fake.schedule.load()==0&&!fake.dark.load();}));
 ASSERT_TRUE(waitFor([&]{return lightCheck->isVisible()&&!autoCheck->isVisible();}));
 auto* accents=findView<View>(window.contentView(),"appearance:accent-options");ASSERT_NE(accents,nullptr);
 ASSERT_EQ(accents->children().size(),7u);
 for(size_t i=0;i<accents->children().size();++i)
  EXPECT_EQ(accents->children()[i]->name(),"appearance:accent-"+std::to_string(i));
 auto* blue=accents->children()[0].get();auto* green=accents->children()[2].get();
 auto* blueCheck=checkIcon(blue);auto* greenCheck=checkIcon(green);
 ASSERT_NE(blueCheck,nullptr);ASSERT_NE(greenCheck,nullptr);
 EXPECT_TRUE(blueCheck->isVisible());EXPECT_FALSE(greenCheck->isVisible());
 clickView(window,green);
 ASSERT_TRUE(waitFor([&]{return fake.accent.load()==2;}));
 ASSERT_TRUE(waitFor([&]{return greenCheck->isVisible()&&!blueCheck->isVisible();}));
}
