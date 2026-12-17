// SPDX-License-Identifier: GPL-3.0-or-later
// The sea under the weather (0.24.0): a storm lifts it, up to a metre and a half, and rolls a swell over
// it that boats ride. The game has neither, so it is this client's own and only in games made on this
// device: online the server says where the water is, and only the drawn swell shows.
// How high a map's sea may rise is worked out from the map (seaRiseLimit): no flag, spawn point or land
// vehicle that stands dry ever ends up more than 30 cm under.
// docs/superpowers/specs/2026-12-17-ios-rising-sea-design.md
#pragma once
#include "weather.hpp"
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace bf {
namespace swellmaths {
using simd::float2;using std::sin;using std::cos;using std::floor;
#define OPENBF42_SEA_SWELL(...) __VA_ARGS__
#include "sea_swell.inc"
#undef OPENBF42_SEA_SWELL
}
inline constexpr float seaHighestRise=1.5f,seaWadeDepth=.3f; // metres
struct SeaTarget {float rise=0,swell=0;}; // metres above the map's own sea; metres each side of it
// What the weather asks of the sea: half a metre in rain, a metre and a half in a storm, nothing for light
// snow, most of a metre in a blizzard. The swell goes by the wind.
inline SeaTarget seaTarget(const WeatherLook& w){
    const float wet=std::clamp(w.rain,0.f,1.f),snow=std::clamp(w.snow,0.f,1.f),wind=std::clamp(w.wind,0.f,1.f);
    return {std::max(seaHighestRise*std::pow(wet,2.15f),.8f*std::pow(snow,2.15f)),std::min(.5f,.5f*std::pow(wind/.8f,1.4f))};
}
// From how high above the sea the map's dry places stand (metres; anything else isn't given).
inline float seaRiseLimit(const std::vector<float>& heights){
    float limit=seaHighestRise;for(float h:heights)if(h>0)limit=std::min(limit,h+seaWadeDepth);
    return limit;
}
struct SeaState {
    float limit=0;             // this map's, 0 where the sea stays as it is
    bool drawnOnly=false;      // online: the level stays, a swell is only drawn
    float rise=0,swell=0;      // now
    double time=0;             // the swell's clock
    // Up a metre and a half in about three minutes, down in about four; the swell grows and dies in about
    // a minute and a half.
    void step(const WeatherLook& w,float seconds){
        time+=seconds;const auto want=seaTarget(w);const float to=std::min(want.rise,limit);
        rise=rise<to?std::min(to,rise+seconds*seaHighestRise/190):std::max(to,rise-seconds*seaHighestRise/240);
        const float calmer=limit>0||drawnOnly?want.swell:0;
        swell=swell<calmer?std::min(calmer,swell+seconds*.5f/90):std::max(calmer,swell-seconds*.5f/90);
    }
};
// How much of the swell a hull of this radius feels: a landing craft all of it, a destroyer a quarter, a
// carrier a tenth (its length lies over several waves at once), so nothing slides off a deck.
inline float seaSwellShare(float hullRadius){return hullRadius<=14?1.f:14/hullRadius;}
}
