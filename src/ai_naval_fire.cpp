// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_naval_fire.hpp"
#include "ai_infantry_fire_internal.hpp"
#include "ai_plan_combiners.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_infantry_fire_target.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#pragma STDC FP_CONTRACT OFF
namespace bf {
AiLargeBoreWeaponChoice originalAiLargeBoreWeapon(AiServerVehiclePositions& station,uint32_t handle,int targetClass,
        float distance,const AiSpottedObject* sighting){
    AiLargeBoreWeaponChoice choice;
    for(int slot=0;slot<8;++slot){
        const auto weapon=station.fireWeapon(handle,slot);
        if(!weapon)continue;
        const auto& definition=weapon->definition();
        const int strength=definition.battleStrength.at(targetClass);
        const float spent=sighting?sighting->estimates[slot]-sighting->previousEstimates[slot]:0.f;
        const float score=originalAiFireWeaponStrength(strength,weapon->ammunition(),spent);
        // Only the personal sighting loop tests minimum range at this point.
        if(!(sighting&&distance<definition.minimumRange)&&score>choice.strength){
            choice.strength=score;choice.slot=slot;
        }
        // Both loops collect range even for a slot which cannot win the strength comparison.
        if(definition.maximumRange>choice.maximumRange)choice.maximumRange=definition.maximumRange;
    }
    return choice;
}
bool originalAiLargeBoreTargetInRange(const AiLargeBoreWeaponChoice& choice,bool mobileGunner,
    bool groundGunAgainstAircraft,bool antiAircraft,float distance,float targetSpeed){
    if(choice.slot<0)return false;
    if(groundGunAgainstAircraft&&!antiAircraft&&(distance>.5f*choice.maximumRange||targetSpeed>15.f))return false;
    // Mobile stations may consider approaching a more distant contact; fixed ones cannot.
    return mobileGunner||!(distance>.89f*choice.maximumRange);
}
AiLargeBoreScore originalAiFixedLargeBoreScore(float unitStrength,float enemyStrength,int harmlessThreshold,
        const AiLargeBoreWeaponChoice& choice,float distance,float speed,bool aaAgainstAircraft,
        bool personal,float timeSinceLost,std::optional<float> timeSinceAttack){
    if(choice.slot<0||!(choice.maximumRange>0))return {};
    // The two original loops place 1.5 on opposite sides of the division.
    const float relative=personal?(1.5f*distance)/choice.maximumRange:distance/(1.5f*choice.maximumRange);
    const float range=1.f-std::clamp(relative,.1f,1.f);
    const float movement=aaAgainstAircraft&&distance<.9f*choice.maximumRange?1.f:1.f/std::fma(.5f,speed,1.f);
    const float attack=timeSinceAttack?std::fma(-.5f,std::clamp(*timeSinceAttack/30.f,0.f,1.f),1.5f):1.f;
    float factor=choice.strength*range;
    if(personal)factor=(1.f/std::fma(.05f,timeSinceLost,1.f))*factor;
    factor=movement*factor;
    factor=attack*factor;
    if(!personal)factor=.75f*factor;
    float value=unitStrength*factor;
    const bool harmless=enemyStrength<=float(harmlessThreshold);
    if(personal&&harmless)value*=.33f;
    return {value,!personal&&!harmless};
}
bool AiIndirectFireSight::clear(const AiWeaponTemplate& weapon,float worldGravity,V3 start,V3 target,
    const std::function<double()>& time,const std::function<V3()>& weaponPosition,const std::function<bool(V3,V3)>& blocked){
    demand(weapon.initialized&&time&&weaponPosition&&blocked,"Indirect fire sight requires the actual weapon, clock and collision world");
    aimer_.drag=weapon.drag;
    aimer_.speed=weapon.exitVelocity;
    aimer_.gravity=worldGravity*weapon.gravityModifier;
    const V3 relative=target-start;
    aimer_.addTargetSample(relative,V3{},float(time()-.1f));
    aimer_.addTargetSample(relative,V3{},time());
    V3 direction{},predicted{};
    if(!aimer_.firingDirection(time(),.5f,true,direction,predicted))return false;
    const float length2=std::fma(float(direction.z),float(direction.z),
        std::fma(float(direction.x),float(direction.x),float(direction.y*direction.y)));
    const float epsilon=std::numeric_limits<float>::epsilon();
    if(!(std::fabs(length2-1.f)<epsilon)){
        if(std::fabs(length2)<epsilon)direction=V3{};
        else direction*=1.f/float(std::sqrt(double(length2)));
    }
    // 0x671a0c..0x671ae0 reconstructs the two rays using the weapon's
    // current position and world gravity; only the preceding solver uses
    // projectile-specific gravity and drag.
    const float halfFlight=*aimer_.verticalExtreme();
    const V3 displacement=(direction*weapon.exitVelocity)*halfFlight;
    V3 middle=weaponPosition()+displacement;
    middle.y+=.5f*((worldGravity*halfFlight)*halfFlight);
    return !blocked(start,middle)&&!blocked(middle,target);
}
AiFire2dMode originalAiFire2dMode(bool mobile,float distance,float maxRange,
    bool spottedAndVisible,const std::function<bool()>& hasIndirectLineOfFire){
    if(!(double(distance)>.95*double(maxRange))){ // ble at 0x681aa4 also takes unordered.
        if(spottedAndVisible)return AiFire2dMode::Spotted;
        demand(bool(hasIndirectLineOfFire),"Fire2d requires the Environment's indirect sight test");
        if(hasIndirectLineOfFire())return AiFire2dMode::Indirect;
    }
    return mobile?AiFire2dMode::Approach:AiFire2dMode::NoShot;
}
namespace {
// The float form of BAPWrapperWeapon samples heat continuously alongside AimAtObject.
class GunHeatSample final:public AiPlanStatement {
    std::shared_ptr<AiFireWeapon> weapon_;std::shared_ptr<float> value_;
public:
    GunHeatSample(std::shared_ptr<AiFireWeapon> weapon,std::shared_ptr<float> value,int behavior):
        AiPlanStatement(behavior),weapon_(std::move(weapon)),value_(std::move(value)){}
    unsigned id()const override{return 17;}
    bool executeDefault(AiPlanContext&,AiPlanFlow& flow)override{
        *value_=weapon_->heat();flow={true,false};return true;
    }
};
AiPlanCondition fire2dHeat(const std::shared_ptr<AiFireWeapon>& weapon,float threshold){
    return [weapon,threshold,over=false](AiPlanContext&)mutable{
        if(over){if(weapon->heat()<=threshold)over=false;}
        else if(weapon->heat()>=threshold)over=true;
        return !over;
    };
}

}
float originalAiFire2dPrecisionRadius(V3 minimum,V3 maximum,bool air,float distance,const AiWeaponTemplate& weapon){
    const auto size=maximum-minimum;
    const float dimension=std::max(float(size.x),std::max(float(size.y),float(size.z)));
    const float fraction=(distance-weapon.minimumRange)/(weapon.maximumRange-weapon.minimumRange);
    const float factor=float(std::fma(.1,double(1.f-fraction),double(5.f*fraction)));
    // 0x683e74 tests the generator's allocated per-bot byte array pointer.
    return factor*(air?std::max(.5f,.8f*dimension):std::max(10.f,2.5f*dimension));
}
std::shared_ptr<AiPlanStatement> originalAiFixedGunFiringTree(int behavior,uint32_t target,int slot,
    std::shared_ptr<AiFireWeapon> weapon,const AiControlProperty& controls,
    const AiInfantryFireInternalServices& internal,float distance){
    const auto& definition=weapon->definition();
    auto fire=std::make_shared<AiSerialPlan>(behavior);
    demand(definition.activationInput&&definition.fireInput,"Heavy gun has no authored activation or fire input");
    if(*definition.activationInput!=55)fire->append(std::make_shared<AiChangeWeaponPlan>(internal.final.fire,slot,behavior));
    auto zero=[] {return 0;};
    auto no=[](AiPlanContext&){return false;};
    auto yes=[](AiPlanContext&){return true;};
    auto variable=[weapon]{return weapon;};
    const auto empty=originalAiWeaponMagazineCondition(variable,zero,false);
    auto reload=[&]{return std::make_shared<AiFireTriggerPlan>(24,false,yes,no,AiFireCondition{},0x1000000,behavior);};
    fire->append(std::make_shared<AiIfPlan>(empty,reload(),nullptr,behavior,false));
    auto keep=originalAiNotCondition(originalAiOrCondition({originalAiObjectHealthCondition(target,0,internal.final.objects),empty}));
    auto cycle=std::make_shared<AiSerialPlan>(behavior);
    const auto& gun=weapon->firearm().definition();
    if(!gun.autoReload)cycle->append(std::make_shared<AiWhilePlan>(empty,reload(),behavior));
    const auto lookMask=uint64_t(int64_t(originalAiFireLookControls(controls)));
    const auto aimMask=uint64_t(int64_t(originalAiFireAimControls(controls)));
    if(definition.isThrown||!(gun.heatPerFire>gun.coolingPerSecond)){
        auto cool=std::make_shared<AiSerialPlan>(behavior);
        cool->append(std::make_shared<AiLookAtObjectPlan>(internal.conditions.aim,target,.1f,fire2dHeat(weapon,.7f),lookMask,behavior));
        cool->append(std::make_shared<AiResetControlsPlan>(false,false,true,behavior));
        cycle->append(std::make_shared<AiIfPlan>(fire2dHeat(weapon,.8f),cool,nullptr,behavior,false));
    }
    auto magazine=std::make_shared<int>(0);
    cycle->append(originalAiWeaponMagazineSnapshot(weapon,magazine,behavior));
    auto firing=std::make_shared<AiParallelPlan>(behavior,false);
    auto aim=std::make_shared<AiAimAtObjectPlan>(internal.conditions.aim,target,V3{},no,aimMask,behavior,true);
    firing->append(aim);
    auto heat=std::make_shared<float>(0);
    firing->append(std::make_shared<GunHeatSample>(weapon,heat,behavior));
    const auto bounds=internal.final.targetBounds(target);
    const float radius=originalAiFire2dPrecisionRadius(bounds.first,bounds.second,internal.final.targetTypes(target)&0x10u,distance,definition);
    auto precision=originalAiAimPrecision(aim,radius,!definition.burst);
    auto stop=originalAiOrCondition({originalAiWeaponMagazineCondition(variable,[magazine]{return *magazine;},true),
        [heat](AiPlanContext&){return .5f<*heat;}});
    const auto input=definition.fireInput.value();
    const int32_t mask=input<32?int32_t(uint32_t(1)<<input):0;
    if(definition.burst)firing->append(std::make_shared<AiFireTriggerPlan>(input,true,precision,stop,AiFireCondition{},uint64_t(int64_t(mask)),behavior));
    else{
        auto shot=std::make_shared<AiFireTriggerPlan>(input,false,precision,no,AiFireCondition{},uint64_t(int64_t(mask)),behavior);
        firing->append(std::make_shared<AiWhilePlan>(originalAiNotCondition(stop),shot,behavior));
    }
    cycle->append(firing);
    cycle->append(originalAiFiringNotification(target,internal.final.notifyTarget,behavior));
    fire->append(std::make_shared<AiWhilePlan>(keep,cycle,behavior));
    auto reset=std::make_shared<AiResetControlsPlan>(true,false,false,behavior);
    if(!(aimMask&uint64_t(int64_t(originalAiWaypointDriveControls(controls))))){
        auto root=std::make_shared<AiParallelPlan>(behavior);root->append(reset);root->append(fire);return root;
    }
    auto root=std::make_shared<AiSerialPlan>(behavior);root->append(reset);root->append(fire);return root;
}

}
