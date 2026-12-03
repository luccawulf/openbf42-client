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
// Apple reports vertical wheel movement on the first axis, negative when the wheel moves up.
static void wheelUsesTheFirstAxisAndUpIsNegative(){
    DesktopInput in;in.scrollAxes(-1,0);CHECK(in.take().wheel==1);
    in.scrollAxes(1,0);CHECK(in.take().wheel==-1);
    in.scrollAxes(0,1);CHECK(in.take().wheel==0); // sideways is not a weapon change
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

static void clearReleasesButtonsAndDropsPendingMovement(){
    DesktopInput in;in.mouseMoved(5,5);in.mouseButton(0,true);in.mouseButton(1,true);in.scrolled(.6f);in.clear();
    const auto f=in.take();CHECK(!f.left&&!f.right&&!f.leftPressed&&!f.rightPressed);CHECK(f.mouseX==0&&f.mouseY==0&&f.moves==0);
    in.scrolled(.6f);CHECK(in.take().wheel==0);
}
static void doesNotMissAQuickRightClick(){
    DesktopInput in;in.mouseButton(1,true);in.mouseButton(1,false);
    const auto f=in.take();CHECK(!f.right&&f.rightPressed&&!f.leftPressed);CHECK(!in.take().rightPressed);
}
static void stickAndButtonsBecomeTheDefaultKeys(){
    PadFrame pad;CHECK(padKeys(pad).empty());
    pad.moveX=.2f;pad.moveY=-.2f;CHECK(padKeys(pad).empty()); // resting drift
    pad.moveX=-.9f;pad.moveY=.9f;pad.crouch=pad.use=pad.kit=pad.jump=pad.reload=pad.prone=pad.parachute=pad.map=pad.camera=true;
    CHECK(padKeys(pad)==(std::set<unsigned short>{0,13,59,14,5,49,15,6,25,46,8}));
}
// Game keys come from one Apple API and typed text from another, in either order.
static void aGameKeyIsNotAlsoTyped(){
    KeyRouter router;
    CHECK(router.gameDown(0x0E,false));      // K opens chat in the game...
    CHECK(!router.textDown(0x0E,true));      // ...and must not also type "k"
    CHECK(router.gameUp(0x0E));CHECK(router.textDown(0x0E,true)); // the next K is text
}
static void aTypedKeyDoesNotAlsoReachTheGame(){
    KeyRouter router;
    CHECK(!router.gameDown(0x1A,true));CHECK(router.textDown(0x1A,true));CHECK(!router.gameUp(0x1A));
    CHECK(router.textDown(0x28,true));       // Enter sends the line and closes chat...
    CHECK(!router.gameDown(0x28,false));     // ...and must not also open the spawn menu
    CHECK(!router.gameUp(0x28));CHECK(router.gameDown(0x28,false));
}
static void textKeysAreIgnoredWhilePlaying(){
    KeyRouter router;CHECK(!router.textDown(0x1A,false));CHECK(router.gameDown(0x1A,false));CHECK(router.gameUp(0x1A));
}
static void clearForgetsHalfFinishedKeys(){
    KeyRouter router;router.gameDown(0x1A,false);router.textDown(0x04,true);router.clear();
    CHECK(!router.gameUp(0x1A));CHECK(router.gameDown(0x04,false));
}

// A slow frame can deliver a key's down and up before UIKit's press for it.
static void aLatePressAfterAHitchNeitherTypesNorLosesTheNextKey(){
    KeyRouter router;
    CHECK(router.gameDown(0x0E,false));CHECK(router.gameUp(0x0E)); // K opened chat
    CHECK(!router.textDown(0x0E,true));                            // its own press arrives late
    CHECK(router.gameDown(0x0E,false));CHECK(router.gameUp(0x0E));
}
static void aShortTapStaysDownForOneSimulationStep(){
    TapKeeper taps;taps.down(14,10.0);
    CHECK(!taps.up(14,10.005));CHECK(taps.due(10.01).empty());     // too soon
    CHECK(taps.due(10.04)==(std::vector<unsigned short>{14}));CHECK(taps.due(11).empty());
    taps.down(14,20.0);CHECK(taps.up(14,20.5));                    // a long press ends at once
}
static void pressingAgainFinishesTheEarlierTapFirst(){
    TapKeeper taps;taps.down(14,1.0);CHECK(!taps.up(14,1.001));
    CHECK(taps.down(14,1.01));CHECK(taps.due(1.02).empty());       // the caller sends the old "up" first
    CHECK(taps.up(14,1.2));
}
static void menuButtonTapsAndHolds(){
    TapOrHold button;using R=TapOrHold::Result;
    CHECK(button.update(true,0)==R::None);CHECK(button.update(true,.2)==R::None);CHECK(button.update(false,.3)==R::Tap);
    CHECK(button.update(true,1)==R::None);CHECK(button.update(true,1.7)==R::Hold);
    CHECK(button.update(true,2)==R::None);CHECK(button.update(false,2.1)==R::None);
}
static void smallLookStepsAddUpOnline(){
    WholeSteps steps;float x=0,y=0;
    for(int i=0;i<10;++i){const auto [dx,dy]=steps.take(.3f,-.25f);CHECK(dx==std::trunc(dx)&&dy==std::trunc(dy));x+=dx;y+=dy;}
    CHECK(x==3||x==2);CHECK(y==-2);
}

static void thePointerStaysInsideTheView(){ // a point on the far edge counts as outside, which hid the pointer
    auto p=insideView({-5,900},800,600);CHECK(p.x==0);CHECK(p.y<600&&p.y>=599);
    p=insideView({5000,-3},800,600);CHECK(p.x<800&&p.x>=799);CHECK(p.y>=0&&p.y<=1);
    p=insideView({400,300},800,600);CHECK(p.x==400&&p.y==300);
}
static void controllerLookFollowsSpeedAndInversion(){
    auto p=padLook(1,1,.1,1,false);CHECK(std::fabs(p.x-90)<1e-3);CHECK(std::fabs(p.y+70)<1e-3); // stick up looks up
    p=padLook(.5f,-.5f,.1,1,false);CHECK(std::fabs(p.x-22.5)<1e-3);CHECK(std::fabs(p.y-17.5)<1e-3); // gentle near the centre
    p=padLook(1,1,.1,2,true);CHECK(std::fabs(p.x-180)<1e-3);CHECK(std::fabs(p.y-140)<1e-3);
}
static void aHeldEditingKeyRepeatsAfterAPause(){
    KeyRepeat keys;keys.press(0x2A,10);
    CHECK(!keys.due(10.3));CHECK(keys.due(10.5)==0x2A);CHECK(!keys.due(10.51));CHECK(keys.due(10.6)==0x2A);
    keys.release(0x2A);CHECK(!keys.due(20));
}
static void onlyEditingKeysRepeat(){
    KeyRepeat keys;keys.press(0x04,10);CHECK(!keys.due(20)); // A
    for(const long usage:{0x2A,0x4C,0x4F,0x50}){keys.press(usage,10);CHECK(keys.due(20)==usage);keys.clear();CHECK(!keys.due(30));}
}
static void theLatestHeldKeyRepeats(){
    KeyRepeat keys;keys.press(0x2A,10);keys.press(0x50,11);keys.release(0x2A);CHECK(keys.due(12)==0x50);
    keys.press(0x04,12);CHECK(!keys.due(20)); // typing a letter stops the repeat
}

static void thePictureLiftsOnlyWhenTheKeyboardCoversTheBox(){ // 400 high, the keyboard hides the lowest 200
    CHECK(liftForKeyboard(50,400,200)==0);CHECK(liftForKeyboard(300,400,0)==0);
    CHECK(liftForKeyboard(190,400,200)==50);CHECK(liftForKeyboard(395,400,200)==200); // never past the bottom edge
}

static void onlyAKeyboardAtTheBottomHidesThePicture(){ // iPadOS can report an empty or floating keyboard
    CHECK(hiddenByKeyboard(200,400,400)==200);CHECK(hiddenByKeyboard(200,420,400)==200);
    CHECK(hiddenByKeyboard(400,600,400)==0);CHECK(hiddenByKeyboard(0,0,400)==0);CHECK(hiddenByKeyboard(100,300,400)==0);
}

int main(){
#define RUN(test) current=#test;test()
    RUN(clearReleasesButtonsAndDropsPendingMovement);
    RUN(doesNotMissAQuickRightClick);
    RUN(stickAndButtonsBecomeTheDefaultKeys);
    RUN(aGameKeyIsNotAlsoTyped);
    RUN(aTypedKeyDoesNotAlsoReachTheGame);
    RUN(textKeysAreIgnoredWhilePlaying);
    RUN(clearForgetsHalfFinishedKeys);
    RUN(aLatePressAfterAHitchNeitherTypesNorLosesTheNextKey);
    RUN(aShortTapStaysDownForOneSimulationStep);
    RUN(pressingAgainFinishesTheEarlierTapFirst);
    RUN(menuButtonTapsAndHolds);
    RUN(smallLookStepsAddUpOnline);
    RUN(aKeyStaysDownUntilEverySourceLetsGo);
    RUN(repeatedPressesFromOneSourceCountOnce);
    RUN(releasingASourceOnlyLiftsKeysNobodyElseHolds);
    RUN(wheelUsesTheFirstAxisAndUpIsNegative);
    RUN(translatesUsbKeysToMacKeyCodes);
    RUN(reachesEveryKeyTheEngineKnows);
    RUN(addsUpSmallMouseMovement);
    RUN(turnsWheelFractionsIntoWholeNotches);
    RUN(doesNotMissAQuickClick);
    RUN(thePointerStaysInsideTheView);
    RUN(controllerLookFollowsSpeedAndInversion);
    RUN(aHeldEditingKeyRepeatsAfterAPause);
    RUN(onlyEditingKeysRepeat);
    RUN(theLatestHeldKeyRepeats);
    RUN(thePictureLiftsOnlyWhenTheKeyboardCoversTheBox);
    RUN(onlyAKeyboardAtTheBottomHidesThePicture);
    std::cout<<"28 input tests passed"<<std::endl;
}
