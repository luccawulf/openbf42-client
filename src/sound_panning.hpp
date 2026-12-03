// SPDX-License-Identifier: GPL-3.0-or-later
// Where a sound sits between the ears, and how loud it is. The numbers are the
// original Mac table's (retailMacSoundSpatial), but that formula is a quarter turn
// off for sounds that are not lined up with the map axes, and its per-ear rounding
// silences faint sounds in one ear only. Plain C++ so it can be tested anywhere.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace bf {
// Left, right and distance gain for a position relative to the listener: x right, y up, z ahead.
inline std::array<float,3> soundSpatial(float x,float y,float z,float minimum){
    constexpr float quiet=.4f,pi=3.14159265f;
    const float flat=std::sqrt(x*x+z*z),distance=std::sqrt(x*x+y*y+z*z);
    if(distance<=0)return {1,1,1};
    const float quarter=flat>0?std::atan2(x,z)/(pi/2):0; // 0 ahead, 1 right, -1 left, 2 and -2 behind
    const auto ear=[&](float side){ // side: 1 for the right ear, -1 for the left
        const float turn=side*quarter;
        const float level=turn>=0?1-(1-quiet)*std::max(0.f,turn-1):1-(1-quiet)*std::min(1.f,-turn);
        return 1+(level-1)*(flat/distance); // straight overhead is in the middle
    };
    return {ear(-1),ear(1),distance<=minimum?1.f:std::clamp(minimum/distance,0.f,1.f)};
}
// Whole decibel steps as in the original. Both ears fall silent together, below 1/256.
inline float soundGain(float volume,float spatial,float pan){
    if(volume<=0)return 0;
    const float decibels=6.f*float(std::log(double(std::min(volume,1.f))))*1.4426950216293335f*100.f;
    const int attenuation=std::clamp(int(decibels),-10000,0);
    if(attenuation==-10000)return 0;
    float gain=1;for(int i=0;i<-(attenuation/100);++i)gain=float(double(gain)*0.8912509383736036);
    const float level=gain*spatial;
    return level*256.f<1?0:level*pan;
}
}
