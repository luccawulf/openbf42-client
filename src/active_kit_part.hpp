// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_player_input.hpp"
#include <simd/simd.h>
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>

namespace bf {
struct ActiveKitProperties {
    simd::float3 activeAcceleration{},passiveAcceleration{};
    int trigger=55,activater=55;
    uint32_t positiveMask=0,negativeMask=0;
    std::optional<float> burstTime,burstInterval; // Unwritten by the original constructor.
    float activeHeatPerTick=0,passiveHeatPerTick=0,coolingPerTick=0,damping=1,effectPersistenceFrames=0;
    std::string defaultEffect;
    struct Animations { std::string fallback,lower,upper; };
    Animations standing,airborne,crouching,lying;
};
inline uint64_t activeKitActions(const AiPlayerInput& input){
    uint64_t actions=0;
    for(unsigned i=0;i<input.values.size();++i)if(input.admits(i)&&input.values[i]>.5f)actions|=uint64_t{1}<<i;
    return actions;
}
struct ActiveKitState {
    int mode=3;
    float heat=0,burstRemaining=-1;
    bool room=true;
    explicit ActiveKitState(const ActiveKitProperties& p):mode(p.activater==55?3:4){}
    // ActiveKitPart::hasHeat sums both authored increments before the comparison.
    std::optional<float> displayedHeat(const ActiveKitProperties& p) const {
        if(mode==4||!(p.activeHeatPerTick+p.passiveHeatPerTick>0))return {};
        return heat;
    }
    // ActiveKitPart::update 0xc2e88 and getAcceleration 0xc3b1c, on the original input tick.
    template<class Clearance>
    simd::float3 advance(const ActiveKitProperties& p,uint64_t pressed,uint32_t stance,Clearance hasRoom){
        const auto down=[&](int id){return id>=0&&id<55&&(pressed&(uint64_t{1}<<id));};
        if(mode==4){
            if(down(p.activater))mode=3;
        }else{
            if((stance&p.negativeMask)||(stance&p.positiveMask)!=p.positiveMask||heat>=1)mode=3;
            else if(down(p.trigger)&&burstRemaining<=0&&(room=hasRoom())){
                mode=0;heat+=p.activeHeatPerTick;
                if(p.burstInterval)burstRemaining=*p.burstInterval;
            }else{mode=1;heat+=p.passiveHeatPerTick;}
            if(down(p.activater))mode=4;
        }
        burstRemaining-=.0333f;
        heat=std::max(0.f,heat-p.coolingPerTick);
        return mode==0?p.activeAcceleration:mode==1&&room?p.passiveAcceleration:simd::float3{};
    }
};
}
