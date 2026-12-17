// SPDX-License-Identifier: GPL-3.0-or-later
// Rough air (0.24.0): inside a cloud, and a little everywhere in a storm, a plane is buffeted. Its elevator
// and ailerons wander and every second or two take a bump, and the view trembles.
// The wander and the bumps are those of WeatherSphere's buffeting (crates/weathersphere-core/src/buffet.rs,
// version of 8 December 2026), Copyright (c) 2026 Bryan J. Amrein (ZALIAS), MIT licence:
// licenses/ZaliaS-BF1943-Reborn.txt.
#pragma once
#include "weather.hpp"
#include <algorithm>
#include <cmath>

namespace bf {
struct AirBump {float pitch=0,roll=0;}; // added to the controls, each -1 to 1
// rough: 0 to 1; seconds on any steady clock.
inline AirBump roughAirBump(double t,float rough){
    if(!(rough>.02f))return {};
    auto bump=[&](double rate,double phase){const double s=std::sin(t*rate+phase),q=std::max(std::fabs(s)-.9,0.)/.1;return float(q*q*(s>0?1:-1));};
    const float share=.7f*std::min(rough,1.f); // of what a pad's stick takes there: these reach the plane whole
    return {share*(.12f*float(std::sin(t*2.1+1.1)*std::sin(t*.67+.3))+.25f*bump(2.6,.9)),
            share*(.10f*float(std::sin(t*1.7+.6)*std::sin(t*.59+2.2))+.20f*bump(2.1,2.7))};
}
// How rough it is for a plane: the cloud it is in, or a storm's wind.
inline float airRoughness(float insideCloud,const WeatherLook& w){return std::max(std::clamp(insideCloud,0.f,1.f),.35f*weatherGust(w));}
}
