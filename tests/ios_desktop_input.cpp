// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Iios tests/ios_desktop_input.cpp
// Run from the repository root; the key coverage test reads the engine's own table.
#include "desktop_input.hpp"
#include "play_input.hpp"
#include "held_sources.hpp"
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <regex>
#include <string>

using namespace bf::ios;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

static bool maps(long usage,unsigned short mac){auto code=macKeyFromHid(usage);return code&&*code==mac;}

static void translatesUsbKeysToMacKeyCodes(){
    CHECK(maps(0x1A,13));CHECK(maps(0x04,0));CHECK(maps(0x16,1));CHECK(maps(0x07,2)); // W A S D
    CHECK(maps(0x08,14));CHECK(maps(0x15,15));                                        // E R
    CHECK(maps(0x22,23));CHECK(maps(0x23,22));                                        // 5 and 6 are swapped on a Mac
    CHECK(maps(0x2C,49));CHECK(maps(0x29,53));                                        // Space, Escape
    CHECK(maps(0xE0,59));CHECK(maps(0xE1,56));CHECK(maps(0x52,126));                  // left Ctrl, left Shift, Up
    CHECK(!macKeyFromHid(0x03));CHECK(!macKeyFromHid(-1));CHECK(!macKeyFromHid(100000));
}
static void reachesEveryKeyTheEngineKnows(){
    std::ifstream file("src/front_key_bindings.cpp");CHECK(bool(file));
    const std::string text(std::istreambuf_iterator<char>(file),{});
    const auto from=text.find("std::string frontMacKey(");CHECK(from!=std::string::npos);
    const auto to=text.find("};",from);CHECK(to!=std::string::npos);
    const std::string table=text.substr(from,to-from);
    std::set<int> reachable;for(long usage=0;usage<256;++usage)if(auto code=macKeyFromHid(usage))reachable.insert(*code);
    size_t known=0;const std::regex entry("\\{(\\d+),\"(\\w+)\"\\}");
    for(std::sregex_iterator i(table.begin(),table.end(),entry),end;i!=end;++i){
        ++known;
        if(!reachable.count(std::stoi((*i)[1]))){std::cerr<<"No USB key gives "<<(*i)[2]<<'\n';CHECK(!"missing key");}
    }
    CHECK(known>90);
}
static void reportsOnePressForAHeldKey(){
    DesktopInput in;in.key(0x1A,true);in.key(0x1A,true);
    auto f=in.take();CHECK(f.held.count(13));CHECK(f.pressed.size()==1&&f.pressed[0]==13);
    f=in.take();CHECK(f.held.count(13));CHECK(f.pressed.empty());
    in.key(0x1A,false);CHECK(in.take().held.empty());
}
static void keepsATapThatStartsAndEndsBetweenFrames(){
    DesktopInput in;in.key(0x2C,true);in.key(0x2C,false);
    const auto f=in.take();CHECK(f.held.empty());CHECK(f.pressed.size()==1&&f.pressed[0]==49);
}
static void ignoresKeysItDoesNotKnow(){
    DesktopInput in;in.key(0x03,true);const auto f=in.take();CHECK(f.held.empty());CHECK(f.pressed.empty());
}
static void clearReleasesEverythingAndDropsPendingInput(){
    DesktopInput in;in.key(0x1A,true);in.mouseMoved(5,5);in.mouseButton(0,true);in.mouseButton(1,true);in.scrolled(.6f);
    in.clear();
    auto f=in.take();CHECK(f.held.empty());CHECK(f.pressed.empty());CHECK(!f.left&&!f.right&&!f.leftPressed);
    CHECK(f.mouseX==0&&f.mouseY==0&&f.moves==0);
    in.scrolled(.6f);CHECK(in.take().wheel==0); // the old fraction must not carry over
}
static void addsUpSmallMouseMovement(){
    DesktopInput in;in.mouseMoved(.4f,.25f);in.mouseMoved(.4f,.25f);
    auto f=in.take();CHECK(std::fabs(f.mouseX-.8f)<1e-5f);CHECK(std::fabs(f.mouseY+.5f)<1e-5f);CHECK(f.moves==2);
    f=in.take();CHECK(f.mouseX==0&&f.mouseY==0&&f.moves==0);
}
static void turnsWheelFractionsIntoWholeNotches(){
    DesktopInput in;in.scrolled(.6f);CHECK(in.take().wheel==0);
    in.scrolled(.6f);CHECK(in.take().wheel==1);
    DesktopInput down;down.scrolled(-1.5f);CHECK(down.take().wheel==-1);
    down.scrolled(-.5f);CHECK(down.take().wheel==-1);
}
static void doesNotMissAQuickClick(){
    DesktopInput in;in.mouseButton(0,true);in.mouseButton(0,false);
    auto f=in.take();CHECK(!f.left);CHECK(f.leftPressed);
    CHECK(!in.take().leftPressed);
    in.mouseButton(1,true);f=in.take();CHECK(f.right&&!f.left&&!f.leftPressed);
}
static DesktopFrame holding(std::initializer_list<unsigned short> keys){DesktopFrame f;f.held=keys;return f;}
static void anIdleControllerDoesNotCancelTheKeyboard(){
    PadFrame idle;idle.connected=true;
    const auto p=mergeHeld(holding({13,59}),idle,false);
    CHECK(p.keys==(std::set<unsigned short>{13,59}));CHECK(!p.fire&&!p.altFire);
}
static void keyboardAndControllerAddTogether(){
    PadFrame pad;pad.connected=true;pad.moveY=1;pad.crouch=true;pad.use=true;pad.kit=true;pad.fire=true;
    DesktopFrame f=holding({2});f.right=true;
    const auto p=mergeHeld(f,pad,false);
    CHECK(p.keys==(std::set<unsigned short>{2,5,13,14,59}));CHECK(p.fire&&p.altFire);
}
static void stickNeedsAClearPush(){
    PadFrame pad;pad.connected=true;pad.moveX=.2f;pad.moveY=-.2f;
    CHECK(mergeHeld({},pad,false).keys.empty());
    pad.moveX=-.9f;pad.moveY=-.9f;CHECK(mergeHeld({},pad,false).keys==(std::set<unsigned short>{0,1}));
}
static void eitherCtrlCrouchesAndEitherShiftWalks(){
    CHECK(mergeHeld(holding({62}),{},false).keys==(std::set<unsigned short>{59}));
    CHECK(mergeHeld(holding({56}),{},false).keys==(std::set<unsigned short>{56}));
    CHECK(mergeHeld(holding({60}),{},false).keys==(std::set<unsigned short>{60}));
}
static void spaceIsAHeldKeyOnlyInAircraft(){
    CHECK(mergeHeld(holding({49}),{},false).keys.empty());
    CHECK(mergeHeld(holding({49}),{},true).keys==(std::set<unsigned short>{49}));
}
static void otherKeysDoNotLeakIntoMovement(){
    CHECK(mergeHeld(holding({12,46,122,36}),{},false).keys.empty()); // Q, M, F1, Enter
}
static void onlyFunctionKeysAreRadioKeys(){
    CHECK(radioHeld(holding({122,120,100,13}))==(std::set<unsigned short>{100,120,122}));
}
static void numberKeysPickWeaponsSeatsAndParachute(){
    CHECK(digitAction(18,false).seat==1);CHECK(digitAction(22,false).seat==6);       // 1 and 6 on foot
    CHECK(digitAction(26,false).seat==0&&!digitAction(26,false).parachute);          // 7 does nothing on foot
    CHECK(digitAction(25,false).parachute&&digitAction(25,false).seat==0);           // 9 opens the parachute
    CHECK(digitAction(25,true).seat==9&&!digitAction(25,true).parachute);            // 9 is a seat in a vehicle
    CHECK(digitAction(28,true).seat==8);CHECK(digitAction(13,false).seat==0);
}
// Apple reports vertical wheel movement on the first axis, negative when the wheel moves up.
static void wheelUsesTheFirstAxisAndUpIsNegative(){
    DesktopInput in;in.scrollAxes(-1,0);CHECK(in.take().wheel==1);
    in.scrollAxes(1,0);CHECK(in.take().wheel==-1);
    in.scrollAxes(0,1);CHECK(in.take().wheel==0); // sideways is not a weapon change
}
static DesktopFrame mouse(bool left,bool right=false){DesktopFrame f;f.left=left;f.right=right;return f;}
static void theClickThatClosesTheMenuDoesNotFire(){
    MenuClickGuard guard;
    CHECK(!guard.filter(mouse(true),true).left);   // clicking Done, menu still up this frame
    CHECK(!guard.filter(mouse(true),false).left);  // menu gone, button still down
    CHECK(!guard.filter(mouse(false),false).left); // released
    CHECK(guard.filter(mouse(true),false).left);   // the next press is a real shot
}
static void aMenuClosedByTouchBetweenFramesDoesNotFireEither(){
    MenuClickGuard guard;
    guard.filter(mouse(false),true);                              // menu up, nothing pressed yet
    CHECK(!guard.filter(mouse(true,true),false).left);            // closed and pressed before this frame
    CHECK(!guard.filter(mouse(true,true),false).right);
    guard.filter(mouse(false),false);CHECK(guard.filter(mouse(false,true),false).right);
}
static void theGuardLeavesNormalPlayAlone(){
    MenuClickGuard guard;DesktopFrame f=holding({13});f.left=true;f.mouseX=3;
    const auto g=guard.filter(f,false);CHECK(g.left&&g.held.count(13)&&g.mouseX==3);
}
static void aKeyStaysDownUntilEverySourceLetsGo(){
    HeldSources held;
    CHECK(held.press(0,13));CHECK(!held.press(1,13)); // keyboard, then controller
    CHECK(!held.release(1,13));CHECK(held.release(0,13));
    CHECK(!held.release(0,13));                       // already up
}
static void repeatedPressesFromOneSourceCountOnce(){
    HeldSources held;CHECK(held.press(0,2));CHECK(!held.press(0,2));CHECK(held.release(0,2));
}
static void releasingASourceOnlyLiftsKeysNobodyElseHolds(){
    HeldSources held;held.press(0,13);held.press(0,2);held.press(1,13);
    CHECK(held.releaseAll(0)==(std::vector<unsigned short>{2}));
    CHECK(held.releaseAll(1)==(std::vector<unsigned short>{13}));CHECK(held.releaseAll(0).empty());
}

int main(){
#define RUN(test) current=#test;test()
    RUN(aKeyStaysDownUntilEverySourceLetsGo);
    RUN(repeatedPressesFromOneSourceCountOnce);
    RUN(releasingASourceOnlyLiftsKeysNobodyElseHolds);
    RUN(wheelUsesTheFirstAxisAndUpIsNegative);
    RUN(theClickThatClosesTheMenuDoesNotFire);
    RUN(aMenuClosedByTouchBetweenFramesDoesNotFireEither);
    RUN(theGuardLeavesNormalPlayAlone);
    RUN(anIdleControllerDoesNotCancelTheKeyboard);
    RUN(keyboardAndControllerAddTogether);
    RUN(stickNeedsAClearPush);
    RUN(eitherCtrlCrouchesAndEitherShiftWalks);
    RUN(spaceIsAHeldKeyOnlyInAircraft);
    RUN(otherKeysDoNotLeakIntoMovement);
    RUN(onlyFunctionKeysAreRadioKeys);
    RUN(numberKeysPickWeaponsSeatsAndParachute);
    RUN(translatesUsbKeysToMacKeyCodes);
    RUN(reachesEveryKeyTheEngineKnows);
    RUN(reportsOnePressForAHeldKey);
    RUN(keepsATapThatStartsAndEndsBetweenFrames);
    RUN(ignoresKeysItDoesNotKnow);
    RUN(clearReleasesEverythingAndDropsPendingInput);
    RUN(addsUpSmallMouseMovement);
    RUN(turnsWheelFractionsIntoWholeNotches);
    RUN(doesNotMissAQuickClick);
    std::cout<<"24 input tests passed\n";
}
