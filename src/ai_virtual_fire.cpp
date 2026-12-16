// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_virtual_fire.hpp"
#include "ai_bot_firing_state.hpp"
#include "ai_bot_sensing.hpp"
#include "ai_spotted_counter.hpp"
#include "ai_information_unit.hpp"
#include "ai_server_playing.hpp"
#include "ai_weapon_template.hpp"
#include <cmath>
#include <limits>
#pragma STDC FP_CONTRACT OFF
namespace bf {
simd::float3 originalAiVirtualHitPoint(simd::float3 shooter,simd::float3 target,float radius){
    auto direction=shooter-target;
    const float square=std::fma(float(direction.z),float(direction.z),
        std::fma(float(direction.x),float(direction.x),float(direction.y*direction.y)));
    constexpr float epsilon=std::numeric_limits<float>::epsilon();
    if(std::fabs(square-1.f)>=epsilon){
        if(std::fabs(square)<epsilon)direction={0,0,0};
        else direction*=1.f/float(std::sqrt(double(square)));
    }
    const simd::float3 offset=direction*radius;
    return target+offset;
}
bool originalAiRegisterVirtualShot(AiBotRuntime& manager,uint32_t shooterSlot,int shooterType,
    const AiWeaponTemplate& weapon,unsigned activeSlot,const AiVirtualShotTarget& target,
    AiSpottedObject* seen,const std::function<float()>& sharedUniform,const std::function<float()>& botSkill){
    float defence=target.unit?target.unit->battle.at(shooterType):0.f;
    if(defence==0.f)defence=.5f;
    const float strength=float(weapon.battleStrength.at(target.strengthType));
    const float base=.1f*(strength/defence);
    if(!seen)return false; // Retail compares zero score and zero roll.
    auto& forecast=seen->estimates.at(activeSlot);
    // Retail only sets +0x28 here, and VisionMemoryObject's constructor leaves
    // +0x2c and +0x30 as the pool had them (1942 server 0x8521b80): zero in fresh
    // memory. Start them as createPlan does, or BBFire reads an unwritten word.
    originalAiInitializeFireObservation(*seen);
    addSpottedCounter(seen->notificationCount,1);
    forecast+=strength;
    const float roll=sharedUniform();
    const float score=std::fma(base,std::fma(.5f,botSkill(),.5f),-roll);
    if(!(score>0.f||roll>.9f))return false;

    const float maxHealth=target.maxHealth();
    float damage;
    if(target.informationTypes&0x40u){
        damage=(.2f*score)*maxHealth;
        if(damage<1.f)damage=1.f;
    }else damage=(2.f*score)*maxHealth;
    originalAiRegisterBotDamage(manager,damage,target.botSlot,shooterSlot);
    addSpottedCounter(seen->field30,1);
    seen->previousEstimates[activeSlot]+=strength;
    return true;
}
}
