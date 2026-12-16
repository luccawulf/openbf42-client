// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_infantry_fire.hpp"
#include "ai_server_vehicle_positions.hpp"
namespace bf { namespace {
void set(AiPlayerInput& input,unsigned id,float value){if(input.admits(id))input.values[id]=value;}
const AiLiveInformation* own(const AiInfantryFireServices& s){
    demand(s.information&&s.armament&&bool(s.currentHandle),"Missing actual infantry fire Information/Armament");
    const auto* info=s.information->lookup(s.currentHandle());
    if(info){demand(info->object&&info->object->templateClass==0x9493,"Infantry fire requires actual on-foot Soldier Information");
        demand(s.armament->hasInformation(*info),"Fire Armament belongs to another Information generation");}
    return info;
}
bool prepareWeaponTrigger(const AiInfantryFireServices& s){
    const auto* info=s.station?s.information->lookup(s.currentHandle()):own(s);
    demand(info,"Native guard: original Trigger requires current Information");
    std::shared_ptr<AiHandWeapon> hand;
    std::optional<AiMountedAimWeapon> mounted;
    if(s.station){auto weapon=s.station->activeFirearm(info->handle);if(!weapon)return true;mounted.emplace(*weapon);}
    else{
        if(s.armament->activeWeapon(info->handle)==-1)return true;
        hand=s.armament->weapon(info->handle,s.armament->activeWeapon(info->handle));if(!hand)return false;
    }
    float penalty=0;
    if(!(info->types&0x10)){
        demand(bool(s.targetTypes),"Missing actual selected target Information producer");
        const auto target=s.targetTypes();if(!target)return true;
        if(*target&0x10){
            const bool primary=!s.station||s.station->position(*info->object).isPrimary();
            penalty=primary||(info->types&0x40)?10.f:30.f;
        }
    }
    demand(bool(s.botSkill)&&bool(s.firingTargetTime),"Missing bot skill or firing-target timestamp");
    const float stamp=s.firingTargetTime();const float skill=s.botSkill();
    if(mounted){
        demand(bool(s.time),"Mounted deviation requires the AI timer");
        mounted->firearm.setAiDeviation(originalAiWeaponDeviation(mounted->definition,skill,stamp,penalty,float(s.time())));
    }else{
        demand(bool(s.weaponInput),"Hand deviation requires the owning soldier input");
        hand->setBotSkill(skill,stamp,penalty,s.weaponInput());
    }
    return true;
}
}
AiChangeWeaponPlan::AiChangeWeaponPlan(AiInfantryFireServices s,int slot,int behavior)
    :AiPlanStatement(behavior),services_(std::move(s)),weaponSlot(slot){
    const auto* info=services_.station?services_.information->lookup(services_.currentHandle()):own(services_);demand(info,"ChangeWeapon construction requires actual Information");
    weapon_=services_.station?services_.station->fireWeapon(info->handle,slot):services_.armament->weapon(info->handle,slot);demand(bool(weapon_),"ChangeWeapon requested absent actual IWeapon");
    const auto key=weapon_->definition().activationInput;demand(key&&*key<64,"Unsupported original ChangeWeapon control shift");controls_=uint64_t(1)<<*key;
}
bool AiChangeWeaponPlan::executeDefault(AiPlanContext& c,AiPlanFlow& f){
    const auto* info=services_.station?services_.information->lookup(services_.currentHandle()):own(services_);if(!info){f={false,true};return true;}
    const auto key=weapon_->definition().activationInput;demand(key.has_value(),"Lost original weapon activation input");
    const int active=services_.station?services_.station->activeFireSlot(info->handle):services_.armament->activeWeapon(info->handle);
    if(active==weaponSlot){
        set(c.input,*key,0);set(c.input,8,0);set(c.input,23,0);set(c.input,24,0);
        f={true,weapon_->ready()};
        if(!f.done&&!weapon_->magazineRounds().empty()&&weapon_->magazineRounds().front()==0)set(c.input,24,1);
    }else{set(c.input,8,0);set(c.input,23,0);set(c.input,24,0);set(c.input,*key,1);f={true,false};}
    return true;
}
AiFireTriggerPlan::AiFireTriggerPlan(unsigned key,bool burst,AiFireCondition begin,AiFireCondition end,
    AiFireCondition keep,uint64_t controls,int behavior):AiPlanStatement(behavior),controls_(controls),input(key),continuous(burst),
    start(std::move(begin)),stop(std::move(end)),continuation(std::move(keep)){
    demand(bool(start)&&bool(stop),"Original trigger requires start and stop conditions");
    demand(continuous||!continuation,"Single Trigger has no continuation condition");
}
bool AiFireTriggerPlan::executeDefault(AiPlanContext&,AiPlanFlow& f){f={false,true};return false;}
bool originalAiTriggerEntry(AiPlanStatement& base,AiPlanContext& c,AiPlanFlow& f,const AiInfantryFireServices* s){
    auto* p=dynamic_cast<AiFireTriggerPlan*>(&base);demand(p,"Trigger interpreter received another statement type");
    if(p->input==8||p->input==23){
        demand(s,"Original weapon Trigger requires the invoking bot's fire services");
        if(!prepareWeaponTrigger(*s)){f={false,true};return true;}
    }
    if(p->stop(c)){if(!p->continuous)set(c.input,p->input,0);f={true,true};return true;}
    if(!p->continuous&&p->triggered){set(c.input,p->input,0);p->triggered=false;f={true,true};return true;}
    if(p->start(c)){set(c.input,p->input,1);p->triggered=true;}
    else if(p->continuous&&p->continuation&&p->triggered&&!p->continuation(c))set(c.input,p->input,1);
    else set(c.input,p->input,0);
    f={true,false};return true;
}
bool originalAiInfantryTriggerEntry(AiPlanStatement& p,AiPlanContext& c,AiPlanFlow& f,const AiInfantryFireServices& s){
    return originalAiTriggerEntry(p,c,f,&s);
}
void originalAiRegisterInfantryTriggerEntries(AiPlanInterpreter& interpreter,unsigned lod,const AiInfantryFireServices& s){
    demand(lod<3,"Unsupported original trigger interpreter LOD");
    for(unsigned id:{10u,11u})demand(interpreter.addEntry(id,lod,[s](AiPlanStatement& p,AiPlanContext& c,AiPlanFlow& f){return originalAiInfantryTriggerEntry(p,c,f,s);}),"Could not register original Trigger entry");
}
std::shared_ptr<AiFireTriggerPlan> originalAiOrdinaryFireTrigger(const AiFireWeapon& weapon,AiFireCondition precision,AiFireCondition stop,int behavior){
    const auto& d=weapon.definition();demand(d.initialized&&(d.fireInput==8||d.fireInput==23)&&!d.healing&&(!d.indirect||d.isThrown)&&!weapon.firearm().definition().projectile.empty(),
        "Infantry fire leaf requires an initialized direct firearm or thrown projectile");
    const uint32_t mask=uint32_t(1)<<*d.fireInput;
    return std::make_shared<AiFireTriggerPlan>(*d.fireInput,d.burst,std::move(precision),std::move(stop),AiFireCondition{},uint64_t(int64_t(int32_t(mask))),behavior);
}

}
