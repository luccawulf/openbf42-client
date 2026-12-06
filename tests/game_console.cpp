// SPDX-License-Identifier: GPL-3.0-or-later
// The in-game console (0.15.0): typing, history, Tab completion as the original's, and lines run by
// the game's own console language against the live commands.
// clang++ -std=c++17 -Isrc tests/game_console.cpp src/game_console.cpp src/ai_startup.cpp
#include "game_console.hpp"
#include "../src/vehicle_turret.hpp"
#include <cstdlib>
#include <iostream>

// The interpreter's engine constants reach the turret controls; these tests use none of them.
std::optional<unsigned> bf::VehicleTurretInput::namedChannel(const std::string&){return {};}

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

static bool printed(const GameConsole& c,const std::string& text){
    for(const auto& line:c.visible(1000))if(line.find(text)!=std::string::npos)return true;return false;
}
static GameConsole withCommands(float& fov,int& fps){
    GameConsole c([](const std::string& path)->std::optional<std::string>{
        if(path=="Settings/console_test.con")return std::string("renderer.fieldOfView 1.4\necho done\n");return {};});
    c.add({"renderer.fieldOfView","<radians>",[&](const std::vector<std::string>& a)->AiStartupCommandResult{
        if(a.empty())return {AiStartupCommandStatus::Applied,"renderer.fieldOfView "+std::to_string(fov)};
        fov=std::stof(a[0]);return {AiStartupCommandStatus::Applied,{}};}});
    c.add({"console.showFPS","<0|1>",[&](const std::vector<std::string>& a)->AiStartupCommandResult{
        fps=a.empty()?!fps:std::stoi(a[0]);return {AiStartupCommandStatus::Applied,{}};}});
    c.add({"console.showStats","<0|1>",[](const std::vector<std::string>&)->AiStartupCommandResult{return {AiStartupCommandStatus::Applied,{}};}});
    c.add({"admin.restartMap","",[](const std::vector<std::string>&)->AiStartupCommandResult{return {AiStartupCommandStatus::Applied,{}};}});
    c.alias("fps","console.showFPS");
    return c;
}
static void typeLine(GameConsole& c,const std::string& text){for(char ch:text)c.insert(std::string(1,ch));}

// ~ opens and closes it; typing edits the line where the cursor is.
static void typingEditsTheLine(){
    float fov=1;int fps=0;auto c=withCommands(fov,fps);
    CHECK(!c.open);c.toggle();CHECK(c.open);
    typeLine(c,"gme");c.left();c.left();c.insert("a");CHECK(c.line()=="game"&&c.cursor()==2);
    c.end();c.backspace();CHECK(c.line()=="gam");c.home();c.erase();CHECK(c.line()=="am");
    c.insert("\x01");CHECK(c.line()=="am"); // not a typed character
    c.toggle();CHECK(!c.open);
}
// Enter runs the line through the game's console language; what it changes is changed at once.
static void enterRunsTheLine(){
    float fov=1;int fps=0;auto c=withCommands(fov,fps);c.toggle();
    typeLine(c,"renderer.fieldOfView 1.2");c.submit();
    CHECK(fov>1.19f&&fov<1.21f);CHECK(c.line().empty());CHECK(printed(c,"> renderer.fieldOfView 1.2"));
    typeLine(c,"RENDERER.FIELDOFVIEW");c.submit();CHECK(printed(c,"renderer.fieldOfView 1.2")); // any case; no value: shows it
    typeLine(c,"fps 1");c.submit();CHECK(fps==1); // the original's short form
    typeLine(c,"game.noSuchThing 3");c.submit();CHECK(printed(c,"Unknown object or method: game.noSuchThing"));
    typeLine(c,"objectTemplate.create Bundle Foo");c.submit();CHECK(printed(c,"while a map loads"));
    typeLine(c,"echo hello");c.submit();CHECK(printed(c,"hello"));
    typeLine(c,"var v_x = 2");c.submit();typeLine(c,"echo v_x");c.submit();CHECK(printed(c,"2"));
    typeLine(c,"run Settings/console_test");c.submit();CHECK(fov>1.39f&&fov<1.41f);CHECK(printed(c,"done"));
}
// Up and Down walk back through what was entered.
static void theHistoryRemembers(){
    float fov=1;int fps=0;auto c=withCommands(fov,fps);c.toggle();
    typeLine(c,"fps 1");c.submit();typeLine(c,"fps 0");c.submit();
    c.previous();CHECK(c.line()=="fps 0");c.previous();CHECK(c.line()=="fps 1");c.previous();CHECK(c.line()=="fps 1");
    c.next();CHECK(c.line()=="fps 0");c.next();CHECK(c.line().empty());
}
// Tab completes as far as it can; Tab twice lists what matches, or every object on an empty line.
static void tabCompletesAndTwiceLists(){
    float fov=1;int fps=0;auto c=withCommands(fov,fps);c.toggle();
    typeLine(c,"rend");c.complete();CHECK(c.line()=="renderer.fieldOfView ");
    c.home();while(!c.line().empty()){c.end();c.backspace();}
    typeLine(c,"console.sh");c.complete();CHECK(c.line()=="console.show");
    c.complete();CHECK(printed(c,"console.showFPS")&&printed(c,"console.showStats"));
    while(!c.line().empty())c.backspace();
    c.complete();c.complete();CHECK(printed(c,"admin")&&printed(c,"renderer")&&printed(c,"console"));
}
// The output keeps its last lines and pages back through them.
static void theOutputPages(){
    float fov=1;int fps=0;auto c=withCommands(fov,fps);
    for(int i=0;i<500;++i)c.print("line "+std::to_string(i));
    auto shown=c.visible(10);CHECK(shown.size()==10&&shown.back()=="line 499");
    c.scroll(5);shown=c.visible(10);CHECK(shown.back()=="line 494");
    c.scroll(100000);shown=c.visible(10);CHECK(!shown.empty()&&shown.front().rfind("line ",0)==0);
    c.scroll(-100000);CHECK(c.visible(1).back()=="line 499");
    CHECK(c.visible(1000).size()<=GameConsole::kept);
}
// bind (0.18.0): a key runs a console line; bind with a key alone shows it, unbind forgets it. What's
// bound and what was typed are kept between sessions (changed tells the app to save them).
static void aKeyRunsABoundLine(){
    float fov=1;int fps=0;auto c=withCommands(fov,fps);int saved=0;c.changed=[&]{++saved;};
    typeLine(c,"bind F9 renderer.fieldOfView 1.5");c.submit();CHECK(c.binds.at("F9")=="renderer.fieldOfView 1.5");CHECK(saved>0);
    c.run(c.binds.at("F9"));CHECK(fov>1.49f&&fov<1.51f);
    typeLine(c,"bind f9");c.submit();CHECK(printed(c,"F9: renderer.fieldOfView 1.5"));
    typeLine(c,"bind P fps 1");c.submit();CHECK(!c.binds.count("P")); // the game's pause key stays the game's
    typeLine(c,"bind F13 fps 1");c.submit();CHECK(printed(c,"No key called F13"));CHECK(!c.binds.count("F13"));
    typeLine(c,"unbind F9");c.submit();CHECK(!c.binds.count("F9"));
    auto other=withCommands(fov,fps);other.setHistory({"fps 1","fps 0"});other.previous();CHECK(other.line()=="fps 0");
    CHECK(c.history().size()>=4);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(typingEditsTheLine);
    RUN(enterRunsTheLine);
    RUN(theHistoryRemembers);
    RUN(tabCompletesAndTwiceLists);
    RUN(theOutputPages);
    RUN(aKeyRunsABoundLine);
    std::cout<<"game console tests passed"<<std::endl;
}
