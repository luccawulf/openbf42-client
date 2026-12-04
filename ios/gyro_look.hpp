// SPDX-License-Identifier: GPL-3.0-or-later
// Gyro aiming: rotation rates from a controller's or the device's gyroscope, turned into the same
// look movement the right stick sends. Plain C++ so it can be tested anywhere.
// docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md
#pragma once
#include "play_input.hpp"
#include <array>
#include <cmath>

namespace bf::ios {
// All in the sensor's own right-handed axes: rate in radians a second, gravity pointing down (any
// length), screenRight the unit direction that is "right" on the screen as the player holds it.
struct GyroReading {std::array<double,3> rate{},gravity{},screenRight{};};
// Core Motion's axes in landscape: the device's y axis lies along the screen, left or right.
inline std::array<double,3> deviceScreenRight(bool landscapeLeft){return landscapeLeft?std::array<double,3>{0,1,0}:std::array<double,3>{0,-1,0};}
// Always (0), or only while aiming (1).
inline bool gyroActive(int when,bool aiming){return when==0||aiming;}
// Turning about gravity turns the view, so holding the device upright or flat feels the same;
// tipping about the screen's right edge looks up or down. Speed 1 turns the view as far as the
// sensor turned: the degrees per look count come from the game's own mouse maths. Positive y
// looks down, as padLook's does. Rotation below half a degree a second is ignored (a device lying
// still must not drift).
inline Point gyroLook(const GyroReading& r,double dt,double yawDegreesPerCount,double pitchDegreesPerCount,double speed,bool inverted){
    constexpr double toDegrees=180/3.14159265358979,still=.5;
    const auto dot=[](const std::array<double,3>& a,const std::array<double,3>& b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
    const double g=std::sqrt(dot(r.gravity,r.gravity));
    double right=g>.1?dot(r.rate,r.gravity)/g*toDegrees:0; // about "down": a turn to the right
    // Up and down is about the screen's right edge laid level, so a device held tilted sideways
    // doesn't look up or down while it turns. A right edge pointing almost straight down keeps its own.
    auto edge=r.screenRight;
    if(g>.1){
        const double along=dot(edge,r.gravity)/(g*g);std::array<double,3> level{};
        for(int i=0;i<3;++i)level[i]=edge[i]-along*r.gravity[i];
        if(const double length=std::sqrt(dot(level,level));length>.2)for(int i=0;i<3;++i)edge[i]=level[i]/length;
    }
    double up=dot(r.rate,edge)*toDegrees;                     // the far edge tipping up
    if(std::fabs(right)<still)right=0;
    if(std::fabs(up)<still)up=0;
    return {right*dt/yawDegreesPerCount*speed,-up*dt/pitchDegreesPerCount*speed*(inverted?-1:1)};
}
}
