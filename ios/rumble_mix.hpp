// SPDX-License-Identifier: GPL-3.0-or-later
// Turns what the player feels (bf::PlayerFeedback) into motor strengths, frame by frame. Plain C++
// so it can be tested anywhere. docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md
#pragma once
#include "player_feedback.hpp"
#include <algorithm>
#include <vector>

namespace bf::ios {
struct Motors {float grips=0,trigger=0;}; // 0 to 1; the trigger is the right one, on controllers that have it
class RumbleMix {
    struct Pulse {float strength,length,left;bool trigger;};
    std::vector<Pulse> pulses_;
    size_t shots_=0;bool seen_=false;
    float soldier_=-1,vehicle_=-1;
    void add(float strength,float length,bool trigger=false){
        strength=std::clamp(strength,0.f,1.f);if(strength>0)pulses_.push_back({strength,length,length,trigger});
    }
    // Health only rumbles when it drops: a medic, a new life or a new vehicle stay silent.
    static float lost(float before,float now){return before>=0&&now>=0&&now<before?before-now:0;}
public:
    Motors update(const PlayerFeedback& f,double dt){
        const bool fired=seen_&&f.shots>shots_,fresh=!seen_; // a fresh mix starts from now: earlier blasts are old news
        const float soldierLost=lost(soldier_,f.soldierHealth),vehicleLost=lost(vehicle_,f.vehicleHealth);
        shots_=f.shots;seen_=true;soldier_=f.soldierHealth;vehicle_=f.vehicleHealth;
        if(!f.playing){pulses_.clear();return {};} // menus, pause and death: silent, and nothing saved up
        if(fired){ // as hard as the game's own camera shake for the weapon: rifles light, cannons heavy
            add(.25f+f.shotKick*.15f,.12f);add(.5f+f.shotKick*.2f,.08f,true);
        }
        if(soldierLost>0)add(.3f+soldierLost*1.4f,.2f+soldierLost*.3f);
        if(vehicleLost>0)add(.25f+vehicleLost*1.5f,.25f+vehicleLost*.3f);
        for(size_t i=0;!fresh&&i<f.explosionDistances.size();++i){
            const float distance=f.explosionDistances[i],radius=i<f.explosionRadii.size()?f.explosionRadii[i]:0;
            if(distance<60)add((1-distance/60)*std::clamp(.5f+radius/40,.5f,1.f),.3f);
        }
        Motors out;
        for(const auto& p:pulses_){
            const float now=p.strength*p.left/p.length;
            if(p.trigger)out.trigger=std::max(out.trigger,now);else out.grips=std::max(out.grips,now);
        }
        out.grips=std::min(1.f,out.grips+std::clamp(f.engine,0.f,1.f)*.25f); // a light engine rumble on land and water
        out.trigger=std::min(1.f,out.trigger);
        for(auto& p:pulses_)p.left-=float(dt);
        pulses_.erase(std::remove_if(pulses_.begin(),pulses_.end(),[](const Pulse& p){return p.left<=0;}),pulses_.end());
        return out;
    }
};
// When the rumble is made again (0.18.1): for another controller always; when iOS asks (its engine stopped
// or reset), at once if the last one worked, else after 30 s, so a controller whose rumble can't be made
// (the Xbox controller on iOS 27) isn't retried, and logged, on every shot.
inline constexpr double rumbleRetrySeconds=30;
inline bool rumbleRebuild(bool controllerChanged,bool needsBuild,bool lastHadMotors,double sinceLastBuild){
    if(controllerChanged)return true;
    return needsBuild&&(lastHadMotors||sinceLastBuild>=rumbleRetrySeconds);
}
}
