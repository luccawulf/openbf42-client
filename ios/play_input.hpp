// SPDX-License-Identifier: GPL-3.0-or-later
// Controller keys, and who gets each keyboard press: the game or text entry.
// Plain C++ so it can be tested on any machine.
#pragma once
#include <map>
#include <set>

namespace bf::ios {
struct PadFrame {
    float moveX=0,moveY=0;
    bool crouch=false,use=false,kit=false,jump=false,reload=false,prone=false,parachute=false,map=false,camera=false;
};
// The controller presses the game's default keys, as Mac key codes.
inline std::set<unsigned short> padKeys(const PadFrame& pad){
    constexpr float push=.35f;std::set<unsigned short> keys;
    if(pad.moveY>push)keys.insert(13);
    if(pad.moveY<-push)keys.insert(1);
    if(pad.moveX>push)keys.insert(2);
    if(pad.moveX<-push)keys.insert(0);
    if(pad.crouch)keys.insert(59);
    if(pad.use)keys.insert(14);
    if(pad.kit)keys.insert(5);
    if(pad.jump)keys.insert(49);
    if(pad.reload)keys.insert(15);
    if(pad.prone)keys.insert(6);
    if(pad.parachute)keys.insert(25);
    if(pad.map)keys.insert(46);
    if(pad.camera)keys.insert(8);
    return keys;
}
// GCKeyboard reports game keys and UIKit reports typed text, in either order.
// Whichever claims a physical key first keeps it until the key comes up.
class KeyRouter {
    enum class Owner {Game,Text};
    std::map<long,Owner> owner_; // by USB HID usage
public:
    bool gameDown(long usage,bool textMode){
        if(owner_.count(usage)||textMode)return false;
        owner_[usage]=Owner::Game;return true;
    }
    bool textDown(long usage,bool textMode){
        const auto found=owner_.find(usage);
        if(!textMode||(found!=owner_.end()&&found->second==Owner::Game))return false;
        owner_[usage]=Owner::Text;return true;
    }
    // True when the game saw this key go down and so needs to see it come up.
    bool gameUp(long usage){
        const auto found=owner_.find(usage);if(found==owner_.end())return false;
        const bool game=found->second==Owner::Game;owner_.erase(found);return game;
    }
    void clear(){owner_.clear();}
};
}
