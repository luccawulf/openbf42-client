// SPDX-License-Identifier: GPL-3.0-or-later
// Which controller button does which game action, and how far the left stick is pushed. Plain
// C++ so it can be tested anywhere. docs/superpowers/specs/2026-12-04-ios-controller-layout-design.md
#pragma once
#include <array>
#include <cmath>
#include <optional>
#include <sstream>
#include <string>

namespace bf::ios {
enum class PadButton {A,B,X,Y,LeftShoulder,RightShoulder,LeftTrigger,RightTrigger,LeftStick,RightStick,Up,Down,Left,Right,Menu,Options,Count};
enum class PadAction {Fire,AlternateFire,Jump,Crouch,Prone,Reload,Use,NextWeapon,PreviousWeapon,Map,Camera,Parachute,Kit,Scoreboard,Menu,Count};

inline const char* padButtonName(PadButton b){
    static const char* names[]={"A","B","X","Y","Left shoulder","Right shoulder","Left trigger","Right trigger",
        "Left stick press","Right stick press","D-pad up","D-pad down","D-pad left","D-pad right","Menu","Options"};
    return size_t(b)<size_t(PadButton::Count)?names[size_t(b)]:"";
}
inline const char* padActionName(PadAction a){
    static const char* names[]={"Fire","Alternate fire (zoom)","Jump","Crouch","Prone","Reload","Use or enter","Next weapon",
        "Previous weapon","Map","Camera","Parachute","Kit (inventory in Battle Royale)","Scoreboard","Spawn menu (tap), main menu (hold)"};
    return size_t(a)<size_t(PadAction::Count)?names[size_t(a)]:"";
}
// Short names for saving.
inline const char* padButtonId(PadButton b){
    static const char* ids[]={"A","B","X","Y","LB","RB","LT","RT","L3","R3","Up","Down","Left","Right","Menu","Options"};
    return size_t(b)<size_t(PadButton::Count)?ids[size_t(b)]:"";
}

struct PadLayout {
    std::array<PadButton,size_t(PadAction::Count)> buttons{};
    // Today's layout, which stays the default.
    static PadLayout standard(){
        PadLayout l;auto put=[&](PadAction a,PadButton b){l.buttons[size_t(a)]=b;};
        put(PadAction::Fire,PadButton::RightTrigger);put(PadAction::AlternateFire,PadButton::LeftTrigger);
        put(PadAction::Jump,PadButton::A);put(PadAction::Crouch,PadButton::B);put(PadAction::Reload,PadButton::X);put(PadAction::Use,PadButton::Y);
        put(PadAction::NextWeapon,PadButton::RightShoulder);put(PadAction::PreviousWeapon,PadButton::LeftShoulder);
        put(PadAction::Kit,PadButton::Left);put(PadAction::Map,PadButton::Right);put(PadAction::Parachute,PadButton::Up);put(PadAction::Prone,PadButton::Down);
        put(PadAction::Camera,PadButton::RightStick);put(PadAction::Scoreboard,PadButton::Options);put(PadAction::Menu,PadButton::Menu);
        return l;
    }
    std::optional<PadAction> actionOn(PadButton b)const{
        for(size_t a=0;a<buttons.size();++a)if(buttons[a]==b)return PadAction(a);
        return std::nullopt;
    }
    // The action moves to the button; an action that was on it takes the old button, so none is left without one.
    void assign(PadAction a,PadButton b){
        if(const auto other=actionOn(b))buttons[size_t(*other)]=buttons[size_t(a)];
        buttons[size_t(a)]=b;
    }
    std::string save()const{
        std::string out;for(size_t a=0;a<buttons.size();++a){if(a)out+=',';out+=padButtonId(buttons[a]);}
        return out;
    }
    // A layout saved by another version, or a damaged one, falls back to the standard layout.
    static PadLayout load(const std::string& text){
        PadLayout l;std::array<bool,size_t(PadButton::Count)> used{};std::istringstream in(text);std::string id;size_t a=0;
        while(std::getline(in,id,',')){
            if(a>=l.buttons.size())return standard();
            int found=-1;for(int b=0;b<int(PadButton::Count);++b)if(id==padButtonId(PadButton(b)))found=b;
            if(found<0||used[size_t(found)])return standard();
            used[size_t(found)]=true;l.buttons[a++]=PadButton(found);
        }
        return a==l.buttons.size()?l:standard();
    }
};

// The left stick as a share of full in each direction: a resting stick (within 10% of the centre)
// gives nothing, and the rest is spread over 0 to 1, never more than 1 in total.
struct StickShare {float x=0,y=0;};
inline StickShare stickShare(float x,float y){
    constexpr float dead=.1f;const float length=std::hypot(x,y);
    if(!(length>dead))return {};
    const float scaled=(std::fmin(length,1.f)-dead)/(1-dead);
    return {x/length*scaled,y/length*scaled};
}
// On foot the game only takes a direction: one of eight, each axis counting once it is more than
// 22.5 degrees off the other.
struct StickDirection {int forward=0,strafe=0;};
inline StickDirection stickDirection(const StickShare& s){
    const float length=std::hypot(s.x,s.y);if(!(length>0))return {};
    constexpr float sin22=.3827f;
    return {std::fabs(s.y)>sin22*length?(s.y>0?1:-1):0,std::fabs(s.x)>sin22*length?(s.x>0?1:-1):0};
}
// On foot the game only takes a direction; a light push walks (as Shift does), a full one runs.
inline bool stickWalks(const StickShare& s){const float length=std::hypot(s.x,s.y);return length>0&&length<.6f;}
// On-screen touch controls (0.18.0, Apple's virtual controller): setting 0 Automatic (in a round with
// no controller, keyboard or mouse), 1 On (in a round), 2 Off.
inline bool touchControlsShown(int setting,bool controller,bool keyboard,bool mouse,bool inRound){
    if(!inRound||setting==2)return false;
    return setting==1||(!controller&&!keyboard&&!mouse);
}
}
