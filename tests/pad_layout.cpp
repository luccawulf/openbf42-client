// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Iios tests/pad_layout.cpp
// Controller remapping and analog movement: docs/superpowers/specs/2026-12-04-ios-controller-layout-design.md
#include "pad_layout.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <set>

using namespace bf::ios;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b){return std::fabs(a-b)<1e-3f;}
static PadButton on(const PadLayout& l,PadAction a){return l.buttons[size_t(a)];}

static void theStandardLayoutIsTodays(){
    const auto l=PadLayout::standard();
    CHECK(on(l,PadAction::Fire)==PadButton::RightTrigger);CHECK(on(l,PadAction::AlternateFire)==PadButton::LeftTrigger);
    CHECK(on(l,PadAction::Jump)==PadButton::A);CHECK(on(l,PadAction::Crouch)==PadButton::B);
    CHECK(on(l,PadAction::Reload)==PadButton::X);CHECK(on(l,PadAction::Use)==PadButton::Y);
    CHECK(on(l,PadAction::NextWeapon)==PadButton::RightShoulder);CHECK(on(l,PadAction::PreviousWeapon)==PadButton::LeftShoulder);
    CHECK(on(l,PadAction::Kit)==PadButton::Left);CHECK(on(l,PadAction::Map)==PadButton::Right);
    CHECK(on(l,PadAction::Parachute)==PadButton::Up);CHECK(on(l,PadAction::Prone)==PadButton::Down);
    CHECK(on(l,PadAction::Camera)==PadButton::RightStick);CHECK(on(l,PadAction::Scoreboard)==PadButton::Options);
    CHECK(on(l,PadAction::Menu)==PadButton::Menu);
}
static void assigningATakenButtonSwaps(){ // Fire onto the right shoulder: next weapon moves to the right trigger
    auto l=PadLayout::standard();l.assign(PadAction::Fire,PadButton::RightShoulder);
    CHECK(on(l,PadAction::Fire)==PadButton::RightShoulder);CHECK(on(l,PadAction::NextWeapon)==PadButton::RightTrigger);
    CHECK(l.actionOn(PadButton::RightShoulder)==PadAction::Fire);CHECK(l.actionOn(PadButton::RightTrigger)==PadAction::NextWeapon);
}
static void everyActionKeepsOneButton(){
    auto l=PadLayout::standard();l.assign(PadAction::Jump,PadButton::LeftStick);l.assign(PadAction::Crouch,PadButton::A);l.assign(PadAction::Fire,PadButton::B);
    std::set<int> used;for(auto b:l.buttons)used.insert(int(b));
    CHECK(used.size()==size_t(PadAction::Count)); // no two actions share a button
    CHECK(!l.actionOn(PadButton::RightTrigger)||l.actionOn(PadButton::RightTrigger)!=PadAction::Fire);
}
static void saveAndLoadRoundTrip(){
    auto l=PadLayout::standard();l.assign(PadAction::Fire,PadButton::RightShoulder);
    const auto back=PadLayout::load(l.save());CHECK(back.buttons==l.buttons);
}
static void aShortOrUnknownSavedLayoutFallsBack(){
    CHECK(PadLayout::load("").buttons==PadLayout::standard().buttons);
    CHECK(PadLayout::load("A,B").buttons==PadLayout::standard().buttons);
    auto text=PadLayout::standard().save();text.replace(0,text.find(','),"Paddle9");
    CHECK(PadLayout::load(text).buttons==PadLayout::standard().buttons);
    auto twice=PadLayout::standard().save(); // two actions on one button is not a layout
    twice.replace(0,twice.find(','),"A");CHECK(PadLayout::load(twice).buttons==PadLayout::standard().buttons);
}
static void aRestingStickDoesNotMove(){const auto s=stickShare(.08f,-.05f);CHECK(s.x==0);CHECK(s.y==0);CHECK(!stickWalks(s));}
static void fullPushIsOneAndHalfIsAboutHalf(){
    CHECK(near(stickShare(0,1).y,1));CHECK(near(stickShare(-1,0).x,-1));
    const auto half=stickShare(0,.55f);CHECK(near(half.y,.5f));CHECK(half.x==0);
    const auto corner=stickShare(1,1);CHECK(std::hypot(corner.x,corner.y)<=1.0001f); // never more than full
}
static void aLightPushWalks(){CHECK(stickWalks(stickShare(0,.4f)));CHECK(!stickWalks(stickShare(0,.9f)));CHECK(!stickWalks(stickShare(0,0)));}
static void aStickPointsInEightDirections(){ // on foot the game takes a direction only
    auto way=stickDirection(stickShare(0,.9f));CHECK(way.forward==1);CHECK(way.strafe==0);
    way=stickDirection(stickShare(.6f,.6f));CHECK(way.forward==1);CHECK(way.strafe==1);
    way=stickDirection(stickShare(.2f,-.9f));CHECK(way.forward==-1);CHECK(way.strafe==0); // a little sideways is still straight back
    way=stickDirection(stickShare(-.9f,.1f));CHECK(way.forward==0);CHECK(way.strafe==-1);
    way=stickDirection(stickShare(0,0));CHECK(way.forward==0);CHECK(way.strafe==0);
}
static void everyButtonAndActionHasAName(){
    for(int b=0;b<int(PadButton::Count);++b)CHECK(*padButtonName(PadButton(b)));
    for(int a=0;a<int(PadAction::Count);++a)CHECK(*padActionName(PadAction(a)));
}
// On-screen touch controls (0.18.0): Automatic shows them in a round with nothing else to play with (no
// controller, keyboard or mouse); On always in a round; Off never; never outside a round.
static void touchControlsShowWhenNothingElseIsThere(){
    using bf::ios::touchControlsShown;
    CHECK(touchControlsShown(0,false,false,false,true));CHECK(!touchControlsShown(0,true,false,false,true));
    CHECK(!touchControlsShown(0,false,true,false,true));CHECK(!touchControlsShown(0,false,false,true,true));
    CHECK(touchControlsShown(1,true,true,true,true));CHECK(!touchControlsShown(2,false,false,false,true));
    CHECK(!touchControlsShown(1,false,false,false,false)&&!touchControlsShown(0,false,false,false,false));
}
int main(){
#define RUN(touchControlsShowWhenNothingElseIsThere);
#define RUN(test) current=#test;test()
    RUN(theStandardLayoutIsTodays);
    RUN(assigningATakenButtonSwaps);
    RUN(everyActionKeepsOneButton);
    RUN(saveAndLoadRoundTrip);
    RUN(aShortOrUnknownSavedLayoutFallsBack);
    RUN(aRestingStickDoesNotMove);
    RUN(fullPushIsOneAndHalfIsAboutHalf);
    RUN(aLightPushWalks);
    RUN(aStickPointsInEightDirections);
    RUN(everyButtonAndActionHasAName);
    std::cout<<"pad layout tests passed"<<std::endl;
}
