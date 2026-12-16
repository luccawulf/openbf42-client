// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "mod_extension.hpp"
#include "vehicle_projectile_world.hpp"
#include "land_sea_controls.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
namespace bf {
inline std::optional<ModProjectileProfile> localModProjectileProfile(ModExtensionRuntime& runtime,const std::string& projectile){
    ModExtensionEvent event;
    event.strings["projectile"]=canonical(projectile);
    for(const auto& command:runtime.dispatch("projectileSpawn",event)){
        const auto op=command.strings.find("op");
        const auto ground=command.numbers.find("ground"),air=command.numbers.find("air");
        if(op==command.strings.end()||op->second!="followRunningEngine"||
           ground==command.numbers.end()||air==command.numbers.end())continue;
        const float g=float(ground->second),a=float(air->second);
        if(!std::isfinite(g)||!std::isfinite(a)||g<0||a<0)continue;
        ModProjectileProfile profile;profile.ground=g;profile.air=a;
        if(auto scale=command.numbers.find("lifetimeScale");scale!=command.numbers.end()){
            if(!std::isfinite(scale->second)||scale->second<=0||scale->second>16)continue;
            profile.lifetimeScale=float(scale->second);
        }
        profile.aircraftOnly=command.numbers.count("aircraftOnly")&&command.numbers.at("aircraftOnly")==1;
        profile.lockedActor=command.numbers.count("lockedActor")&&command.numbers.at("lockedActor")==1;
        profile.hostileOnly=command.numbers.count("hostileOnly")&&command.numbers.at("hostileOnly")==1;
        profile.linearOnly=command.numbers.count("linearOnly")&&command.numbers.at("linearOnly")==1;
        if(auto tag=command.strings.find("impactProfile");tag!=command.strings.end())profile.impactProfile=tag->second;
        return profile;
    }
    return {};
}

inline std::optional<float> localModDirectHitFraction(ModExtensionRuntime& runtime,const std::string& profile,const VehicleNode& root){
    if(profile.empty()||root.type!="playercontrolobject")return {};
    ModExtensionEvent event;event.strings={{"profile",profile},{"root",canonical(root.name)}};
    event.numbers["vehicleCategory"]=vehicleCategory(root);
    for(const auto& command:runtime.dispatch("projectileImpact",event)){
        const auto op=command.strings.find("op");const auto fraction=command.numbers.find("fraction");
        if(op!=command.strings.end()&&op->second=="damageHullFraction"&&fraction!=command.numbers.end()&&
           fraction->second>0&&fraction->second<=1)return float(fraction->second);
    }
    return {};
}

inline std::optional<ModWeaponLockRules> localModWeaponLockRules(ModExtensionRuntime& runtime,const std::string& projectile,ModWeaponStation station){
    ModExtensionEvent event;event.strings["projectile"]=canonical(projectile);
    event.strings["station"]=station==ModWeaponStation::Hand?"hand":station==ModWeaponStation::Aircraft?"aircraft":"vehicle";
    for(const auto& command:runtime.dispatch("weaponLock",event)){
        const auto op=command.strings.find("op");
        const auto seconds=command.numbers.find("seconds"),radius=command.numbers.find("screenRadius"),range=command.numbers.find("rangeScale");
        if(op==command.strings.end()||op->second!="reticleLock"||seconds==command.numbers.end()||
           radius==command.numbers.end()||range==command.numbers.end())continue;
        if(!(seconds->second>0&&seconds->second<=60&&radius->second>0&&radius->second<=1&&range->second>0&&range->second<=16))continue;
        ModWeaponLockRules rule{float(seconds->second),float(radius->second),float(range->second)};
        rule.aircraftOnly=command.numbers.count("aircraftOnly")&&command.numbers.at("aircraftOnly")==1;
        rule.requireScope=command.numbers.count("requireScope")&&command.numbers.at("requireScope")==1;
        rule.requireLockToFire=command.numbers.count("requireLockToFire")&&command.numbers.at("requireLockToFire")==1;
        if(auto ref=command.strings.find("lifetimeProjectile");ref!=command.strings.end())
            rule.lifetimeProjectile=canonical(ref->second);
        return rule;
    }
    return {};
}

// Apply the selected local mod's declarations to the same catalog consumed by
// the soldier, vehicles and spawned equipment before any firing state is created.
inline void applyLocalModEquipment(ModExtensionRuntime* runtime,VehicleWeaponCatalog& catalog){
    if(!runtime||!runtime->handles("equipmentTemplates"))return;
    for(const auto& command:runtime->dispatch("equipmentTemplates",{})){
        const auto op=command.strings.find("op"),name=command.strings.find("name");
        if(op==command.strings.end()||name==command.strings.end())continue;
        const auto key=canonical(name->second);
        auto valid=[&](std::initializer_list<const char*> fields){
            return std::all_of(fields.begin(),fields.end(),[&](const char* field){
                const auto it=command.numbers.find(field);
                return it!=command.numbers.end()&&std::isfinite(it->second)&&
                    std::abs(it->second)<=std::numeric_limits<float>::max();
            });
        };
        auto field=[&](const char* fieldName){return command.numbers.at(fieldName);};
        if(op->second=="setMountedLaunch"){
            auto found=catalog.weapons.find(key);
            if(found==catalog.weapons.end()||found->second.handheld)continue;
            if(!valid({"velocity"})||field("velocity")<0){
                catalog.issues.push_back("Invalid launch velocity for "+key);
                continue;
            }
            found->second.velocity=float(field("velocity"));
        }else if(op->second=="setPointProjectile"){
            auto found=catalog.projectiles.find(key);
            if(found==catalog.projectiles.end()||!found->second.pointPhysics||found->second.model.nodes.size()!=1)continue;
            if(!valid({"gravityModifier","lifetime","onTimeEffect","invisibleAtEndEffect"})||field("lifetime")<=0||
                (field("onTimeEffect")!=0&&field("onTimeEffect")!=1)||
                (field("invisibleAtEndEffect")!=0&&field("invisibleAtEndEffect")!=1)){
                catalog.issues.push_back("Invalid point projectile parameters for "+key);
                continue;
            }
            auto& projectile=found->second;
            projectile.gravityModifier=float(field("gravityModifier"));
            projectile.lifetime={ParticleDistribution::None,float(field("lifetime")),0,false};
            projectile.onTimeEffect=field("onTimeEffect")!=0;
            projectile.invisibleAtEndEffect=field("invisibleAtEndEffect")!=0;
        }
    }
}
}
