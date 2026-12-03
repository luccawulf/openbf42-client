// SPDX-License-Identifier: GPL-3.0-or-later
// Turns keyboard, mouse and controller state into the Mac key codes and
// buttons the renderer reads while playing. Plain C++ so it can be tested.
#pragma once
#include "desktop_input.hpp"

namespace bf::ios {
struct PadFrame {
    bool connected=false;
    float moveX=0,moveY=0;
    bool crouch=false,use=false,kit=false,fire=false,altFire=false;
};
struct PlayHeld {
    std::set<unsigned short> keys; // replaces the renderer's held keys each frame
    bool fire=false,altFire=false;
};
// Built from both sources every frame, so neither can cancel the other.
inline PlayHeld mergeHeld(const DesktopFrame& desktop,const PadFrame& pad,bool aircraft){
    // W A S D, E, G, both Shifts and the arrows.
    static const std::set<unsigned short> playKeys={13,0,1,2,14,5,56,60,123,124,125,126};
    PlayHeld result;
    for(const auto code:desktop.held){
        if(playKeys.count(code))result.keys.insert(code);
        else if(code==59||code==62)result.keys.insert(59);             // either Ctrl crouches
        else if(aircraft&&(code==49||code==82))result.keys.insert(code); // Space and Numpad0 fire in aircraft
    }
    result.fire=desktop.left;result.altFire=desktop.right;
    if(pad.connected){
        constexpr float push=.35f;
        if(pad.moveY>push)result.keys.insert(13);
        if(pad.moveY<-push)result.keys.insert(1);
        if(pad.moveX>push)result.keys.insert(2);
        if(pad.moveX<-push)result.keys.insert(0);
        if(pad.crouch)result.keys.insert(59);
        if(pad.use)result.keys.insert(14);
        if(pad.kit)result.keys.insert(5);
        result.fire|=pad.fire;result.altFire|=pad.altFire;
    }
    return result;
}
// The click that closes a menu must not also fire. Mouse buttons that were down
// while the menu was up, or on the first frame after it, count again once released.
class MenuClickGuard {
    bool waiting_=false,menuBefore_=false;
public:
    DesktopFrame filter(DesktopFrame frame,bool menu){
        const bool down=frame.left||frame.right;
        if(menu||menuBefore_)waiting_=down;
        else if(!down)waiting_=false;
        menuBefore_=menu;
        if(waiting_)frame.left=frame.right=false;
        return frame;
    }
};
// F1 to F8 open the radio menus.
inline std::set<unsigned short> radioHeld(const DesktopFrame& desktop){
    std::set<unsigned short> result;
    for(const unsigned short code:{122,120,99,118,96,97,98,100})if(desktop.held.count(code))result.insert(code);
    return result;
}
struct DigitAction {int seat=0;bool parachute=false;};
// On foot 1-6 pick weapons and 9 opens the parachute; in a vehicle 1-9 pick seats.
inline DigitAction digitAction(unsigned short code,bool driving){
    static const unsigned short digits[]={18,19,20,21,23,22,26,28,25};
    for(int i=0;i<9;++i)if(code==digits[i]){
        if(driving||i<6)return {i+1,false};
        return {0,i==8};
    }
    return {};
}
}
