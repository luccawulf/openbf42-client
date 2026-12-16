// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_projectile_world.hpp"

namespace bf {
// Local mod reticle in game camera coordinates. Equipment, life, target and
// uninterrupted simulation ticks determine the progress shared with the HUD.
struct ModAimTracker {
    ModWeaponLock state;
    const void* equipment=nullptr;
    const ObjectNode* soldier=nullptr;
    std::string projectile;
    unsigned continuous=0;
    uint64_t lastTick=UINT64_MAX;

    void update(uint64_t tick,const void* item,const ObjectNode& actor,const std::string& round,
                const M4& camera,const ModWeaponLockRules& rules,float range,int team,
                const ObjectNode* ownVehicle,const std::vector<ModRunningEngine>& engines){
        if(tick==lastTick)return;
        const auto eye=camera.columns[3].xyz;
        const ModRunningEngine* selected=nullptr;
        float bestCenter=rules.screenRadius*rules.screenRadius,bestDistance=range;
        for(const auto& engine:engines){
            if(rules.aircraftOnly&&!engine.aircraftTarget)continue;
            if(!engine.rootId||engine.team==0||engine.team==team||!engine.component)continue;
            auto& root=engine.component->root();
            if(&root==ownVehicle)continue;
            const auto delta=root.worldPosition()-eye;
            const float depth=simd_dot(delta,camera.columns[2].xyz);
            if(depth<=0)continue;
            const float distance=simd_length(delta);
            if(distance>range)continue;
            const float x=simd_dot(delta,camera.columns[0].xyz)/depth;
            const float y=simd_dot(delta,camera.columns[1].xyz)/depth;
            const float center=x*x+y*y;
            if(state.acquired&&engine.rootId==state.targetId&&item==equipment&&round==projectile&&soldier==&actor&&
               tick==lastTick+1&&center<=rules.screenRadius*rules.screenRadius){
                selected=&engine;break;
            }
            if(center>bestCenter||(center==bestCenter&&distance>=bestDistance))continue;
            selected=&engine;bestCenter=center;bestDistance=distance;
        }
        auto chosen=selected?selected->rootId:std::nullopt;
        if(!chosen||chosen!=state.targetId||item!=equipment||soldier!=&actor||round!=projectile||tick!=lastTick+1)continuous=0;
        state.equipped=true;state.targetId=chosen;
        state.targetPosition=selected?selected->component->root().worldPosition():V3{};
        const auto required=std::max(1u,unsigned(std::ceil(30.f*rules.seconds)));
        if(chosen&&continuous<required)++continuous;
        state.progress=float(continuous)/float(required);
        state.acquired=continuous==required;
        equipment=item;soldier=&actor;projectile=round;lastTick=tick;
    }
};
}
