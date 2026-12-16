// SPDX-License-Identifier: GPL-3.0-or-later
#include "supply_depot.hpp"
#include "binary.hpp"
#include "vfs.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
template<class... T> void read(const std::string& text,T&... values){std::istringstream in(text);std::string extra;if(!bool((in>>...>>values))||(in>>extra))throw std::runtime_error("Invalid SupplyDepot arguments: "+text);}
uint32_t unsignedFloat(float value){
    // Compiler helper0x7a4420: saturating double->unsigned, then truncation.
    demand(std::isfinite(value),"Nonfinite SupplyDepot conversion");
    if(value<0)return 0;if(double(value)>=4294967296.0)return UINT32_MAX;
    return uint32_t(value);
}
float needed(float amount,float hp,float maximum){float remainder=amount-(maximum-hp);return remainder<0?amount:amount-remainder;}
bool within(ObjectNode& depot,const SupplyTarget& target,float radius){
    return withinSupplyRadius(depot,*target.object,radius);
}
}
bool withinSupplyRadius(ObjectNode& depot,ObjectNode& candidate,float radius){
    auto d=candidate.worldPosition()-depot.worldPosition();
    auto square=std::fma(d.z,d.z,std::fma(d.x,d.x,d.y*d.y));
    return float(std::sqrt(double(square)))<=radius;
}
bool SupplyDepotDefinition::command(const std::string& property,const std::string& args){
    if(property=="radius")read(args,radius);
    else if(property=="team")read(args,team);
    else if(property=="workonsoldiers"||property=="workonvehicles") {int value;read(args,value);demand(value==0||value==1,"Unsupported SupplyDepot bool");(property=="workonsoldiers"?workOnSoldiers:workOnVehicles)=bool(value);}
    else if(property=="sethealth")read(args,healthStock,healthRate,healthRecharge);
    else if(property=="addammotype"){SupplyAmmoDefinition value;read(args,value.type,value.stock,value.rate,value.recharge);ammunition.push_back(value);}
    else if(property=="addvehicletype"){SupplyRepairDefinition value;read(args,value.vehicle,value.stock,value.amount,value.recharge);value.vehicle=canonical(value.vehicle);repairs.push_back(std::move(value));}
    else return false;
    return true;
}
float originalSupplyInitialTime(int randomValue,float simulationFps){
    demand(std::isfinite(simulationFps)&&simulationFps>=1&&double(simulationFps)<2147483648.0,"Invalid SupplyDepot simulation rate");
    return float(randomValue%int(simulationFps))/simulationFps;
}
ClientSupplyDepot::ClientSupplyDepot(const SupplyDepotDefinition& d,
        const std::function<std::optional<uint32_t>(const std::string&)>& find):stocks(d,std::nullopt){
    for(const auto& entry:d.repairs)repairTemplateIds.push_back(find(entry.vehicle).value_or(UINT32_MAX));
}
SupplyHudState originalSupplyHud(const SupplyDepotDefinition& d,ObjectNode& depot,const SupplyHudPlayer& p){
    SupplyHudState out;
    if(!p.alive||!p.soldier||!p.controlled||(d.team!=0&&d.team!=p.team))return out;
    auto inRange=[&](ObjectNode& object){SupplyTarget t;t.object=&object;return within(depot,t,d.radius);};
    auto matches=[&](const std::vector<int>& types){for(int type:types)for(const auto& a:d.ammunition)if(type==a.type)return true;return false;};
    const bool mounted=p.soldier!=p.controlled;
    const bool soldierEligible=d.workOnSoldiers&&(!mounted||&p.soldier->root()==&depot.root())&&inRange(*p.soldier);
    out.heal=d.healthRate>0&&soldierEligible;
    if(mounted&&d.workOnVehicles&&inRange(*p.controlled))
        for(const auto& r:d.repairs)if(r.vehicle==p.controlledTemplate){out.repair=true;break;}
    if(!mounted)out.ammo=soldierEligible&&matches(p.soldierAmmoTypes);
    else {
        // showAmmoIcon0x160ae4 returns immediately when the vehicle-root
        // distance fails, even if this depot also works on soldiers.
        if(d.workOnVehicles){if(!inRange(p.controlled->root()))return out;out.ammo=matches(p.vehicleAmmoTypes);}
        if(!out.ammo)out.ammo=soldierEligible&&matches(p.soldierAmmoTypes);
    }
    return out;
}
SupplyDepotState::SupplyDepotState(SupplyDepotDefinition definition,std::optional<float> initial):definition_(std::move(definition)),lastUpdate_(initial),healthStock_(uint32_t(definition_.healthStock)){
    for(const auto& a:definition_.ammunition){ammoStock_.push_back(float(a.stock));ammoTime_.push_back(0);allowance_.push_back(0);}
    for(const auto& r:definition_.repairs)repairStock_.push_back(float(r.stock));
}
void SupplyDepotState::reload(const SupplyTarget& target){
    for(const auto& weapon:target.weapons)for(size_t i=0;i<ammoStock_.size();++i){
        const auto& a=definition_.ammunition[i];const int amount=allowance_[i];
        if(amount!=0&&weapon.ammunitionType!=a.type)continue;
        demand(bool(weapon.reload),"Missing SupplyDepot weapon reload provider");
        auto& stock=ammoStock_[i];
        if(stock==-1)weapon.reload(unsigned(amount));
        else if(stock<=float(amount)){auto unused=weapon.reload(unsignedFloat(stock));stock=stock-(stock-float(int32_t(unused)));}
        else {auto unused=weapon.reload(unsigned(amount));stock-=float(int32_t(uint32_t(amount)-unused));}
    }
}
void SupplyDepotState::heal(const SupplyTarget& target){
    if(!target.soldier||!target.heal)return;
    if(healthStock_==UINT32_MAX){target.heal(healAmount_);return;}
    if(float(healthStock_)<=healAmount_){
        const auto spent=needed(float(healthStock_),target.hitpoints,target.maxHitpoints);
        // 0x15fd60 negates the unsigned stock in an integer register, then
        // converts its unsigned bits to float before giveDamage. Preserve this
        // surprising finite-stock behavior instead of correcting retail code.
        target.heal(-float(uint32_t(0)-healthStock_));healthStock_-=uint32_t(int32_t(spent));
    }else{
        const auto spent=needed(healAmount_,target.hitpoints,target.maxHitpoints);
        target.heal(healAmount_);healthStock_-=unsignedFloat(spent);
    }
}
void SupplyDepotState::repair(const SupplyTarget& target){
    if(target.playerControlTemplate&&target.pcoRepairField19c==0)return;
    for(size_t i=0;i<repairStock_.size();++i)if(definition_.repairs[i].vehicle==target.templateName){
        if(!target.heal)return;auto& stock=repairStock_[i];const auto amount=definition_.repairs[i].amount;
        if(stock==-1){target.heal(amount);return;}
        const auto grant=stock<=amount?stock:amount;const auto spent=needed(grant,target.hitpoints,target.maxHitpoints);
        target.heal(grant);stock-=spent;return;
    }
}
bool SupplyDepotState::update(double time,bool destroyed,ObjectNode& object,const std::vector<SupplyTarget>& soldiers,const std::vector<SupplyTarget>& vehicles){
    demand(std::isfinite(time),"Invalid SupplyDepot world time");
    double elapsed=time-double(lastUpdateTime());if(elapsed<=double(definition_.updateInterval))return false;
    const float dt=float(elapsed);
    if(destroyed){lastUpdate_=float(time);return true;}
    reloading_=false;
    for(size_t i=0;i<ammoStock_.size();++i){const auto& a=definition_.ammunition[i];auto& stock=ammoStock_[i];
        if(stock!=-1){stock=std::fma(dt,a.recharge,stock);if(float(a.stock)<stock)stock=float(a.stock);}
        if(stock==0)continue;auto& timer=ammoTime_[i];timer-=dt;
        if(timer<0){const float amount=-timer*a.rate;demand(std::isfinite(amount)&&amount>=INT32_MIN&&double(amount)<2147483648.0,"Unsupported SupplyDepot allowance range");allowance_[i]=int(amount);
            if(allowance_[i]>0){timer=std::fma(1.f/a.rate,float(allowance_[i]),timer);reloading_=true;}}
    }
    if(definition_.workOnSoldiers){
        if(definition_.healthRate!=0){
            if(healthStock_!=UINT32_MAX){healthStock_+=unsignedFloat(definition_.healthRecharge*dt);if(float(healthStock_)>float(definition_.healthStock))healthStock_=unsignedFloat(float(definition_.healthStock));}
            healAmount_=definition_.healthRate*dt;
        }
        for(const auto& target:soldiers)if(target.alive&&target.object&&(!target.object->parent||&target.object->root()==&object.root())&&
            (definition_.team==0||definition_.team==target.team)&&within(object,target,definition_.radius)){
            if(reloading_)reload(target);if(definition_.healthRate!=0)heal(target);
        }
    }
    if(definition_.workOnVehicles){
        for(size_t i=0;i<repairStock_.size();++i)if(repairStock_[i]!=-1){repairStock_[i]=std::fma(dt,definition_.repairs[i].recharge,repairStock_[i]);if(repairStock_[i]>float(definition_.repairs[i].stock))repairStock_[i]=float(definition_.repairs[i].stock);}
        for(const auto& target:vehicles)if(target.object&&!target.object->parent&&!target.soldier&&(definition_.team==0||definition_.team==target.team)&&within(object,target,definition_.radius)){
            if(reloading_)reload(target);if(!repairStock_.empty())repair(target);
        }
    }
    lastUpdate_=float(time);return true;
}
}
