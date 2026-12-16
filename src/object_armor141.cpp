// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_armor141.hpp"
#include "armor_effect_selection.hpp"
#include "object_template_registry.hpp"
namespace bf {
namespace {
ArmorParameters initialArmor(){
    ArmorParameters p;
    // Armor C1 +0x100/+0x12a differ from SimpleObjectTemplate defaults.
    p.explosionDamage=0;p.canBeRepairedAndDestroyed=true;
    return p;
}
}
ObjectArmorConstruction141::ObjectArmorConstruction141():state(initialArmor()){}
void ObjectArmorConstruction141::stopParticles(const ArmorParticleOutput& output){
    for(const auto& active:playingParticles)output.stop(active.first);
    playingParticles.clear();playingStage=nullptr;
}
void ObjectArmorConstruction141::updateParticles(const ArmorParticleOutput& output,const ArmorParticleMotion& motion){
    if(!effects||effects->empty()||!output.start)return;
    const auto pose=owner->worldTransform();
    const float damage=state.maxHitpoints>0?1.f-state.hitpoints/state.maxHitpoints:0.f;
    auto attached=[&](simd::float3 offset){
        auto transform=pose;
        transform.columns[3]=pose*simd::float4{offset.x,offset.y,offset.z,1};
        return transform;
    };
    if(!finalStage){
        const auto it=originalArmorEffectStage(*effects,state.hitpoints,state.lastHitMaterial,state.collisionWithWater);
        const auto* stage=it==effects->end()?nullptr:&it->second;
        if(stage!=playingStage){
            stopParticles(output);playingStage=stage;
            if(stage)for(const auto& binding:*stage)if(auto effect=binding.effect.lock()){
                const auto handle=output.start(effect->name,attached(binding.offset),motion.velocity,damage);
                playingParticles.emplace_back(handle,binding.offset);
            }
        }
        finalStage=state.hitpoints<=.001f;
    }
    for(const auto& active:playingParticles)output.move(active.first,attached(active.second),motion,damage);
}
std::unique_ptr<ObjectArmorConstruction141> originalConstructArmor141(ObjectNode& owner,
    const ObjectArmorTemplate141& definition,const ObjectArmorConstructionServices141& services){
    demand(!owner.parent&&!owner.firstChild,"Initial Armor needs its original fresh SimpleObject base");
    if(!definition.effectsBuilt){
        ArmorEffectTable141 resolved;
        for(const auto& declaration:definition.effectDeclarations){
            if(canonical(declaration.name)=="none"){
                resolved.try_emplace(declaration.threshold);
                continue;
            }
            demand(bool(services.findTemplate),"Armor effect resolution requires the actual ObjectTemplateManager");
            const auto effect=services.findTemplate(declaration.name);
            if(!effect)continue; // addEffect returns immediately on a registry miss.
            auto [stage,inserted]=resolved.try_emplace(declaration.threshold);
            demand(inserted||!stage->second.empty(),
                "Original Armor effect follows a null 'none' stage at the same threshold");
            stage->second.push_back({effect,declaration.offset});
        }
        definition.resolvedEffects=std::move(resolved);definition.effectsBuilt=true;
    }
    auto armor=std::make_unique<ObjectArmorConstruction141>();armor->owner=&owner;armor->effects=&definition.resolvedEffects;
    armor->state.maxHitpoints=std::min(float(definition.maxHitpoints),128.f);
    armor->state.message=[&](unsigned message){
        if(message==21){
            demand(bool(services.playerPresent),"Initial destroyed Armor needs the actual PlayerManager lookup");
            demand(!services.playerPresent(-1),"Initial Armor reached a player score owner for ID -1");
        }
        demand(bool(services.initialOwnerMessage),"Initial Armor needs its fresh owner message dispatch");
        services.initialOwnerMessage(message);
    };
    armor->state.setHitpoints(float(definition.hitpoints));
    // These template setters occur AFTER the first status/HP store. In
    // particular authored explosion damage must not explode a new zero-HP part.
    const auto& p=definition.parameters;auto& target=armor->state.parameters;
    target.damageMod=p.damageMod;target.damageFromWater=p.damageFromWater;target.speedMod=p.speedMod;
    target.criticalDamage=p.criticalDamage;target.angleMod=p.angleMod;
    target.explosionRadius=p.explosionRadius;target.explosionMaterial=p.explosionMaterial;
    target.explosionDamage=p.explosionDamage;target.explosionForce=p.explosionForce;
    target.explosionForceMod=p.explosionForceMod;target.explosionForceMax=p.explosionForceMax;
    target.hpLostWhileCriticalDamage=p.hpLostWhileCriticalDamage;target.hpLostWhileUpSideDown=p.hpLostWhileUpSideDown;
    target.hpLostWhileDamageFromWater=p.hpLostWhileDamageFromWater;target.canBeRepairedAndDestroyed=p.canBeRepairedAndDestroyed;
    target.waterDamageDelay=p.waterDamageDelay;target.hpLostWhileDamageFromDeepWater=p.hpLostWhileDamageFromDeepWater;
    target.damageFromDeepWater=p.damageFromDeepWater;target.deepWaterLevel=p.deepWaterLevel;target.deepWaterDamageDelay=p.deepWaterDamageDelay;
    // Prevent a constructor-local callback from escaping. A later gameplay
    // owner must bind its actual damage/message routing before updating Armor.
    armor->state.message=[](unsigned){throw std::runtime_error("Armor update needs its live owner message routing");};
    // setComponent holds one reference; release of the factory reference leaves
    // one component-owned reference. No status call is made during attachment.
    ++armor->references;armor->attached=true;--armor->references;
    return armor;
}
}
