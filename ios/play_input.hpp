// SPDX-License-Identifier: GPL-3.0-or-later
// Controller keys, and who gets each keyboard press: the game or text entry.
// Plain C++ so it can be tested on any machine.
#pragma once
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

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
// GCKeyboard reports game keys and UIKit reports typed text: two reports for each
// physical press, in either order and sometimes late. Exactly one of them acts.
class KeyRouter {
    enum class Game {None,Used,Ignored};     // a game report still waiting for its text report
    enum class Text {None,Used,Ignored};     // a text report still waiting for its game report
    struct Key {bool gameHeld=false;Game game=Game::None;Text text=Text::None;};
    std::map<long,Key> keys_; // by USB HID usage
public:
    bool gameDown(long usage,bool textMode){
        Key& key=keys_[usage];const Text earlier=std::exchange(key.text,Text::None);key.game=Game::None;
        if(earlier==Text::Used)return false;
        if(earlier==Text::None)key.game=textMode?Game::Ignored:Game::Used;
        if(textMode)return false;
        key.gameHeld=true;return true;
    }
    bool textDown(long usage,bool textMode){
        Key& key=keys_[usage];const Game earlier=std::exchange(key.game,Game::None);
        if(earlier==Game::Used)return false;
        if(earlier==Game::None)key.text=textMode?Text::Used:Text::Ignored;
        return textMode;
    }
    // True when the game saw this key go down and so needs to see it come up.
    bool gameUp(long usage){
        const auto found=keys_.find(usage);
        return found!=keys_.end()&&std::exchange(found->second.gameHeld,false);
    }
    void clear(){keys_.clear();}
};
// The simulation samples input 30 times a second, so a very short tap is held for one step.
class TapKeeper {
    static constexpr double step=.034;
    std::map<unsigned short,double> down_,due_;
public:
    // True when an earlier, still delayed "up" must be sent before this press.
    bool down(unsigned short code,double now){down_[code]=now;return due_.erase(code)!=0;}
    // True when the "up" can be sent now; otherwise due() returns it later.
    bool up(unsigned short code,double now){
        const auto found=down_.find(code);if(found==down_.end()||now-found->second>=step)return true;
        due_[code]=found->second+step;return false;
    }
    std::vector<unsigned short> due(double now){
        std::vector<unsigned short> ready;
        for(auto i=due_.begin();i!=due_.end();)if(now>=i->second){ready.push_back(i->first);i=due_.erase(i);}else ++i;
        return ready;
    }
    void clear(){down_.clear();due_.clear();}
};
// One button, two jobs: a tap acts on release, a long press acts while held.
class TapOrHold {
    double since_=-1;bool held_=false;
public:
    enum class Result {None,Tap,Hold};
    Result update(bool down,double now){
        if(!down){
            const bool tap=since_>=0&&!held_;since_=-1;held_=false;return tap?Result::Tap:Result::None;
        }
        if(since_<0)since_=now;
        if(!held_&&now-since_>=.6){held_=true;return Result::Hold;}
        return Result::None;
    }
};
struct Point {double x=0,y=0;};
// The far edges count as outside a view, where the game would hide its pointer.
inline Point insideView(Point p,double width,double height){
    return {std::max(0.,std::min(p.x,width-1)),std::max(1.,std::min(p.y,height-1))};
}
// How far the right stick turns the view in dt seconds: gentle near the centre, down is positive.
inline Point padLook(float x,float y,double dt,double speed,bool inverted){
    const auto curve=[](double v){return v*std::fabs(v);};
    return {curve(x)*dt*900*speed,curve(y)*dt*700*speed*(inverted?1:-1)};
}
// UIKit reports a held key once, so the editing keys are repeated here.
class KeyRepeat {
    long usage_=0;double next_=0;
public:
    void press(long usage,double now){
        const bool repeats=usage==0x2A||usage==0x4C||usage==0x4F||usage==0x50; // Backspace, Delete, Right, Left
        usage_=repeats?usage:0;next_=now+.45;
    }
    void release(long usage){if(usage==usage_)usage_=0;}
    void clear(){usage_=0;}
    // The key to press again now, if any.
    std::optional<long> due(double now){
        if(!usage_||now<next_)return std::nullopt;
        next_=now+.05;return usage_;
    }
};
// How much of the view a docked on-screen keyboard covers. A floating or empty one covers nothing.
inline double hiddenByKeyboard(double top,double bottom,double height){
    return bottom<=top||bottom<height-1?0:std::max(0.,height-top);
}
// How far to move the picture up so the text box at y (from the top) clears the
// on-screen keyboard, which hides the lowest part of the view.
inline double liftForKeyboard(double y,double height,double hidden){
    return std::max(0.,std::min(y+60-(height-hidden),hidden));
}
// Online play keeps only whole mouse steps, so fractions wait for the next frame.
class WholeSteps {
    float x_=0,y_=0;
public:
    std::pair<float,float> take(float dx,float dy){
        x_+=dx;y_+=dy;const float x=std::trunc(x_),y=std::trunc(y_);x_-=x;y_-=y;return {x,y};
    }
};
}
