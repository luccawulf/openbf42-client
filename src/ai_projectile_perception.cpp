// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_projectile_perception.hpp"
#include "ai_infantry_encounter_internal.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
float squareXZ(V3 d){return std::fma(d.x,d.x,float(d.z*d.z));}
float distanceToSegmentXZ(V3 p,V3 a,V3 b){
    // 7118f0 tests each end using two dot products in world coordinates.
    // The flattened interior branch uses |direction x (p-a)|² / |direction|².
    const V3 d=b-a;
    const float pastStart=std::fma(p.x,d.x,float(p.z*d.z))-std::fma(a.x,d.x,float(a.z*d.z));
    const float pastEnd=std::fma(p.x,-d.x,float(p.z*-d.z))-std::fma(b.x,-d.x,float(b.z*-d.z));
    float square;
    if(pastStart<0)square=squareXZ(p-a);
    else if(pastEnd<0)square=squareXZ(p-b);
    else {
        const V3 offset=p-a;
        const float cross=std::fma(d.z,offset.x,-float(d.x*offset.z));
        square=float(cross*cross)/std::fma(d.z,d.z,float(d.x*d.x));
    }
    return float(std::sqrt(double(square)));
}
}
bool originalAiFireWithinRange(AiFireObservation kind,V3 listener,V3 shooter,V3 projectile){
    if(kind==AiFireObservation::DirectHit)return true;
    if(kind==AiFireObservation::IndirectHit)return distanceToSegmentXZ(listener,shooter,projectile)<10.f;
    const V3 d=shooter-listener;
    return float(std::sqrt(double(std::fma(d.z,d.z,std::fma(d.x,d.x,float(d.y*d.y))))))<50.f;
}
AiFireObject originalAiProjectileFireObject(AiFireObservation kind,V3 a,V3 b,const std::array<float,6>& battle,float time){
    return {kind==AiFireObservation::DirectHit,{a.x,a.y,a.z},{b.x,b.y,b.z},battle,time,1.f};
}
void originalAiForecastProjectile(AiSpottedObject& seen,unsigned slot,const std::array<int,6>& strengths,int type){
    demand(type>=0&&type<6,"Projectile forecast Physical category outside original table");
    float& estimate=seen.estimates.at(slot);
    if(type<4)for(int i=type;i<4;++i)estimate+=float(strengths[size_t(i)]);
    else if(type==4)estimate+=float(strengths[4]);
    else for(size_t i:{2u,3u,5u})estimate+=float(strengths[i]);
}
void originalAiConfirmProjectileDamage(AiSpottedObject& seen,unsigned slot,const std::array<int,6>& strengths,int type){
    const float next=seen.previousEstimates.at(slot)+float(strengths.at(size_t(type)));
    if(next<=seen.estimates.at(slot))seen.previousEstimates[slot]=next;
}
void originalAiObserveProjectile(AiIncomingFireMemory& incomingFire,SoldierPlayerOwner& owner,SoldierPlayerOwner& shooter,
        AiFireObservation kind,V3 projectile,ObjectNode* listener,ObjectNode* controlled,const AiProjectileObserverUnit& resolve,
        const std::function<double()>& time){
    if(!owner.bot||!owner.player.alive||(kind!=AiFireObservation::DirectHit&&owner.player.side()==shooter.player.side()))return;
    if(!controlled||!listener)return;
    auto& source=controlled->root();
    const V3 first=kind==AiFireObservation::DirectHit?controlled->worldPosition():source.worldPosition();
    if(!originalAiFireWithinRange(kind,listener->worldPosition(),first,projectile))return;
    auto unit=resolve(source,owner.player.side());if(!unit)return;
    incomingFire.eventProjectile(originalAiProjectileFireObject(kind,first,projectile,unit->battle,float(time())),
        kind==AiFireObservation::DirectHit?unit->handle:UINT32_MAX);
}
void originalAiObserveInfantryProjectile(AiEncounterWorld& world,AiIncomingFireMemory& incomingFire,
    SoldierPlayerOwner& owner,SoldierPlayerOwner& shooter,AiFireObservation kind,V3 projectile){
    auto unitFor=[&](ObjectNode& source,int side)->std::optional<AiProjectileObservedUnit>{
        if(!world.primary.identity(source))return {};
        auto& pool=world.knowledge.world();
        const auto h=pool.getInformation(source,side);
        if(h==UINT32_MAX)return {};
        const AiInformationUnitState* unit=nullptr;
        if(const auto* real=world.live.lookup(h)){
            world.live.updateInformationTime(source,float(world.clock()));
            if(real->flags&8u)unit=&world.primary.unit(source).information(h);
        }else if(const auto* known=pool.lookup(h)){
            pool.setTime(h,world.clock());
            if(known->flags()&8u)unit=&world.knowledge.unit(h).state();
        }
        if(!unit)return {};
        return AiProjectileObservedUnit{h,unit->battle};
    };
    originalAiObserveProjectile(incomingFire,owner,shooter,kind,projectile,
        owner.soldier()?&owner.soldier()->state().object:nullptr,world.projectiles.controlledObjectForPlayer(shooter.player.id),unitFor,world.clock);
}
}
