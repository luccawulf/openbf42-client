// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_damage.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <set>
#include <sstream>
#pragma STDC FP_CONTRACT OFF
namespace bf {
std::optional<simd::float3> originalClientExplosionSoldierSpeed(simd::float3 delta,float radius) {
    const float squared=std::fma(delta.z,delta.z,std::fma(delta.x,delta.x,delta.y*delta.y));
    if(!(float(std::sqrt(double(squared)))<radius))return {};
    const float horizontal=std::fma(delta.z,delta.z,std::fma(delta.x,delta.x,0.f));
    constexpr auto epsilon=std::numeric_limits<float>::epsilon();
    if(std::abs(horizontal-1.f)>=epsilon){
        if(std::abs(horizontal)<epsilon){delta.x=delta.z=0;}
        else {
            const float reciprocal=1.f/float(std::sqrt(double(horizontal)));
            delta.x*=reciprocal;delta.z*=reciprocal;
        }
    }
    return simd::float3{-11.f*delta.x,7.f,-11.f*delta.z};
}
bool ArmorCollisionHistory::contains(uint64_t other) const {
    for(unsigned i=begin_;i!=end_;i=(i+1)&15)if(objects_[i]==other)return true;
    return false;
}
void ArmorCollisionHistory::add(uint64_t other) {
    float remaining=1;
    for(unsigned i=begin_;i!=end_;i=(i+1)&15)remaining-=delay_[i];
    if(remaining<0)remaining=0;
    objects_[end_]=other;delay_[end_]=remaining;end_=(end_+1)&15;
    if(end_==begin_)begin_=(begin_+1)&15;
}
void ArmorCollisionHistory::update(float dt) {
    while(begin_!=end_) {
        delay_[begin_]-=dt;
        if(delay_[begin_]>=0)break;
        dt=-delay_[begin_];begin_=(begin_+1)&15;
    }
}
namespace {
const DamageMaterials::Material* findMaterial(const DamageMaterials& m,uint32_t id) {
    auto found=m.materials.find(id);if(found==m.materials.end())found=m.materials.find(0);
    return found==m.materials.end()?nullptr:&found->second;
}
float literal(const std::string& text) {
    // ConsoleClass37::setArgFromString (0x539da8) extracts one number
    // without testing end-of-input. Its num_get<float> reads double and
    // rounds with frsp (0x802710). Retail contains six "0.1.0" values.
    std::istringstream in(text);in.imbue(std::locale::classic());double out=0;in>>out;
    if(in.fail()||!std::isfinite(float(out)))throw std::runtime_error("Invalid damage numeric literal: "+text);
    return float(out);
}
uint32_t idLiteral(const std::string& text) {
    uint32_t id;std::istringstream argument(text);
    argument.imbue(std::locale::classic());
    if(!(argument>>id))throw std::runtime_error("Invalid damage material ID: "+text);
    return id;
}
float originalDot(simd::float3 a,simd::float3 b) {return std::fma(a.z,b.z,std::fma(a.x,b.x,a.y*b.y));}
simd::float3 normalize(simd::float3 v) {
    float square=originalDot(v,v),epsilon=std::numeric_limits<float>::epsilon();
    if(std::fabs(square-1)<epsilon)return v;
    if(std::fabs(square)<epsilon)return {0,0,0};
    float inverse=1/float(std::sqrt(double(square)));return v*inverse;
}
}
float DamageMaterials::damageFor(uint32_t id) const {auto m=findMaterial(*this,id);return m?m->damage:0;}
float DamageMaterials::damageMod(uint32_t attacker,uint32_t defender) const {
    auto a=findMaterial(*this,attacker),d=findMaterial(*this,defender);
    if(!a||!d)return defaultDamageMod;
    auto c=cells.find({a->attack,d->defense});return c==cells.end()?defaultDamageMod:c->second;
}
DamageMaterials DamageMaterials::load(Vfs& v,const std::string& entry) {
    DamageMaterials result;std::set<std::string> active;
    std::optional<uint32_t> material,attack,defense;size_t bytes=0;
    const std::set<std::string> irrelevant={"materialmanager.materialfriction","materialmanager.materialelasticity",
        "materialmanager.materialresistance","materialmanager.seteffecttemplate"};
    std::function<void(std::string)> run=[&](std::string name) {
        name=canonical(name);std::filesystem::path path(name);
        if(path.is_absolute())throw std::runtime_error("Absolute damage script path");
        for(const auto& part:path)if(part=="..")throw std::runtime_error("Parent traversal in damage script");
        if(!path.has_extension())path+=".con";name=path.lexically_normal().generic_string();
        if(active.size()>=32||result.scriptCount>=1024||!active.insert(name).second)throw std::runtime_error("Damage script recursion/resource limit");
        if(!v.contains(name)){result.issues.push_back("Missing script: "+name);active.erase(name);return;}
        ++result.scriptCount;auto text=v.text(name);bytes+=text.size();
        if(bytes>16*1024*1024)throw std::runtime_error("Damage script size limit");
        std::istringstream lines(text);std::string line;bool block=false;size_t lineNumber=0;
        while(std::getline(lines,line)) {
            ++lineNumber;std::istringstream in(line);std::string key;in>>key;key=canonical(key);
            if(key=="endrem"){block=false;continue;}if(key=="beginrem"){block=true;continue;}
            if(block||key.empty()||key=="rem")continue;
            if(irrelevant.count(key))continue;
            std::string arg;in>>arg;
            if(key=="run")run((path.parent_path()/arg).generic_string());
            else if(key=="materialmanager.material"){material=idLiteral(arg);result.materials.try_emplace(*material);}
            else if(key=="materialmanager.materialattgroup"||key=="materialmanager.materialdefgroup"||key=="materialmanager.materialdamage") {
                if(!material)throw std::runtime_error("Damage material assignment without selection");
                auto& m=result.materials.at(*material);
                if(key=="materialmanager.materialattgroup")m.attack=idLiteral(arg);
                else if(key=="materialmanager.materialdefgroup")m.defense=idLiteral(arg);
                else m.damage=literal(arg);
            }else if(key=="materialmanager.attgroup")attack=idLiteral(arg);
            else if(key=="materialmanager.defgroup")defense=idLiteral(arg);
            else if(key=="materialmanager.damagemod") {
                if(!attack||!defense)throw std::runtime_error("Damage cell assignment without groups");
                result.cells[{*attack,*defense}]=literal(arg);
            }else if(key=="materialmanager.setcell") {
                std::string amount;in>>amount;if(!attack)throw std::runtime_error("Damage cell assignment without attack group");
                result.cells[{*attack,idLiteral(arg)}]=literal(amount);
            }else if(key=="materialmanager.defaultdamagemod")result.defaultDamageMod=literal(arg);
            else result.issues.push_back(name+":"+std::to_string(lineNumber)+": unsupported command "+key);
        }
        if(block)result.issues.push_back(name+": unterminated comment");active.erase(name);
    };
    if(!v.contains(entry))throw std::runtime_error("Missing damage entry script: "+entry);
    run(entry);return result;
}
ArmorParameters ArmorParameters::fromNode(const VehicleNode& n) {
    ArmorParameters p;p.enabled=n.properties.count("hasarmor")&&n.scalar("hasarmor")!=0;
    auto f=[&](const char* key,float& value){if(n.properties.count(key))value=n.scalar(key);};
    auto b=[&](const char* key,bool& value){if(n.properties.count(key))value=n.scalar(key)!=0;};
    for(const auto& property:armorScalarProperties)f(property.name,p.*property.member);
    f("hitpoints",p.hitpoints);f("maxhitpoints",p.maxHitpoints);
    b("damagefromwater",p.damageFromWater);b("damagefromdeepwater",p.damageFromDeepWater);
    f("deepwaterdamagedelay",p.deepWaterDamageDelay);f("deepwaterlevel",p.deepWaterLevel);
    f("hplostwhiledamagefromdeepwater",p.hpLostWhileDamageFromDeepWater);
    f("timetostartfadeafterdeath",p.timeToStartFadeAfterDeath);
    b("fadeattimetoliveafterdeath",p.fadeAtTimeToLiveAfterDeath);b("canberepairedanddestroyed",p.canBeRepairedAndDestroyed);
    if(n.properties.count("explosionmaterial"))p.explosionMaterial=uint32_t(n.scalar("explosionmaterial"));
    return p;
}
float vehicleCollisionDamage(const DamageMaterials& m,const ArmorParameters& defender,const ArmorParameters* attacker,
    simd::float3 velocity,simd::float3 normal,uint32_t attackerMaterial,uint32_t defenderMaterial) {
    float angle=std::fabs(originalDot(normalize(velocity),normalize(normal)));
    angle=std::clamp(1.5707963705062866f*angle,-1000.f,1000.f);
    float angleFactor=std::fma(float(std::sin(double(angle))),1-defender.angleMod,defender.angleMod);
    float speed=float(std::sqrt(double(originalDot(velocity,velocity))));
    float speedFactor=speed*(speed*defender.speedMod);
    float value=(attacker?attacker->damageMod:1)*angleFactor;
    value=speedFactor*value;value=m.damageMod(attackerMaterial,defenderMaterial)*value;
    value=m.damageFor(attackerMaterial)*value;
    return value>1?value:0;
}
float vehicleTerrainCollisionDamage(const DamageMaterials& m,const ArmorParameters& defender,
    simd::float3 velocity,simd::float3 normal,uint32_t terrainMaterial,uint32_t defenderMaterial) {
    if(terrainMaterial==1&&!defender.damageFromWater)return 0;
    float angle=std::fabs(originalDot(normalize(velocity),normalize(normal)));
    angle=terrainMaterial==1?angle*angle:angle*(angle*angle);
    float speed=float(std::sqrt(double(originalDot(velocity,velocity))));
    float value=angle*(speed*(speed*defender.speedMod));
    value=m.damageMod(terrainMaterial,defenderMaterial)*value;value=m.damageFor(terrainMaterial)*value;
    return terrainMaterial==1||value>1?value:0;
}
int collisionDriverAfterExit(int current,int previous,double exitTime,double now){
    if(current!=-1)return current;
    return now-exitTime<2.0?previous:-1;
}
bool collisionDriverResponsible(simd::float3 relative,simd::float3 attacker,simd::float3 victim){
    // handleCollisionObjectVsObject 0x3fc7dc..0x3fc950 uses the unscaled
    // relative velocity, including for tangential contacts. Ties retain credit.
    float square=relative.z*relative.z+(relative.x*relative.x+relative.y*relative.y);
    if(square==0)return true;
    auto projectedSpeed=[&](simd::float3 speed){
        auto projected=relative*(originalDot(speed,relative)/square);
        return float(std::sqrt(double(originalDot(projected,projected))));
    };
    return projectedSpeed(attacker)>=projectedSpeed(victim);
}
void ArmorState::environmentalDamage(float amount,simd::float3 place){
    if(amount<=0||!parameters.enabled||destroyed)return;
    if(giveEnvironmentalDamage)giveEnvironmentalDamage(amount,place);
    else damage(amount);
}
void ArmorState::collisionDamage(const CollisionDamage& impact){
    if(impact.amount<=0||!parameters.enabled||destroyed)return;
    if(giveCollisionDamage&&giveCollisionDamage(impact))return;
    damage(impact.amount,true);
}
bool armorUpsideDown(const simd::float4x4& pose,float radius,float terrainHeight,
    simd::float3 terrainNormal,float lastCollisionHeight,bool collision,bool sleeping) {
    if(!collision&&!sleeping)return false;
    // PPC fnmsubs: rootY - 2*radius, with a single fused rounding.
    float lower=std::fma(-2.f,radius,pose.columns[3].y);
    if(terrainHeight<=lower)return false;
    if(lastCollisionHeight<terrainHeight+.1f)return originalDot(terrainNormal,pose.columns[1].xyz)<.3f;
    return pose.columns[1].y<.3f;
}
ArmorState::ArmorState(ArmorParameters p):parameters(p),hitpoints(p.hitpoints),maxHitpoints(std::max(p.maxHitpoints,p.hitpoints)),deathRemaining(p.timeToLiveAfterDeath) {
    waterDelay_=0;deepWaterDelay_=0;
}
void ArmorState::setHitpoints(float value) {
    if(destroyed&&!parameters.canBeRepairedAndDestroyed)return;
    if(value<=.001f)value=0;
    // status(newHP) precedes the HP store in both setHitPoints and damage.
    // Events 19/20 precede flag changes; event 21 follows the flag changes.
    sendingMessage=true;
    if(double(value)<=.001) {
        if(!destroyed)++destructionCount;
        destroyed=true;critical=true;
        if(selectDestroyedLod)selectDestroyedLod(true);
        if(message)message(21);
        if(parameters.explosionDamage>.001f&&explosion)explosion();
    }else if(((hitpoints<=parameters.criticalDamage&&hitpoints>.001f)||parameters.criticalDamage<value)) {
        if((hitpoints<=parameters.criticalDamage||hitpoints<=.001f)&&parameters.criticalDamage<value) {
            if(hitpoints<.001f&&selectDestroyedLod)selectDestroyedLod(false);
            if(message)message(19);destroyed=false;critical=false;
        }
    }else {
        if(hitpoints<=.001f&&selectDestroyedLod)selectDestroyedLod(false);
        if(message)message(20);destroyed=false;critical=true;
    }
    sendingMessage=false;
    hitpoints=value;if(value>maxHitpoints)maxHitpoints=value;
}
bool ArmorState::damage(float amount,bool fromCollision,const std::function<void()>& onDestroyed) {
    if(!parameters.enabled||destroyed||amount<=0)return false;
    if(beforeDamage)beforeDamage(amount);
    // A destroy-on-exit continuation can synchronously destroy this Armor.
    if(destroyed)return false;
    if(filterDamage){amount=filterDamage(amount);if(amount<=0)return false;}
    bool before=destroyed;setHitpoints(hitpoints-amount);
    if(fromCollision&&destroyed)deathObserved_=true;
    if(destroyed&&onDestroyed)onDestroyed();
    if(afterDamage)afterDamage(amount);
    return !before&&destroyed;
}
void ArmorState::heal(float amount) {
    demand(std::isfinite(amount)&&amount>=0,"Invalid positive armor healing amount");
    if(destroyed&&!parameters.canBeRepairedAndDestroyed)return;
    // Status notification precedes the store; no damage continuation or
    // max-HP growth, and no enabled flag gate in the recovered heal branch.
    setHitpoints(std::min(hitpoints+amount,maxHitpoints));
}
void ArmorState::rememberPlayerHit(int player,bool canTeamKill,bool weaponKnown,const std::string& weaponTemplate){
    // _giveDamage calls setLastHitPlayer, setLastHitDamageType and setLastHitCanTK.
    if(player==-1||destroyed)return;
    lastHitPlayer=player;lastHitPlayerTime_=2.f;lastHitCanTeamKill=canTeamKill;
    lastHitWeaponKnown=weaponKnown;lastHitWeaponTemplate=weaponTemplate;
}
void ArmorState::update(float dt,ArmorUpdateInputs input) {
    if(!parameters.enabled||removed)return;
    collisionWithWater=input.waterCollision;
    auto periodicDamage=[&](float amount) {
        if(destroyed||amount<=0)return;
        if(beforePeriodicDamage)beforePeriodicDamage();
        environmentalDamage(amount,{0,0,0});
    };
    if(!destroyed) {
        periodic_+=dt;
        if(periodic_>=1) {
            if(!input.soldier&&hitpoints<=parameters.criticalDamage&&parameters.hpLostWhileCriticalDamage!=0)
                periodicDamage(parameters.hpLostWhileCriticalDamage*periodic_);
            if(!input.soldier&&parameters.hpLostWhileUpSideDown>.01f&&input.upsideDown)
                periodicDamage(parameters.hpLostWhileUpSideDown*periodic_);
            periodic_=0;
        }
        if(input.waterCollision&&parameters.damageFromWater) {
            waterDelay_-=dt;if(waterDelay_<0){periodicDamage(parameters.hpLostWhileDamageFromWater);waterDelay_=1;}
        }else waterDelay_=parameters.waterDamageDelay;
        if(input.deepWater&&parameters.damageFromDeepWater) {
            deepWaterDelay_-=dt;if(deepWaterDelay_<0){periodicDamage(parameters.hpLostWhileDamageFromDeepWater);deepWaterDelay_=1;}
        }else deepWaterDelay_=parameters.deepWaterDamageDelay;
    }
    if(updateEffects)updateEffects();
    collisions.update(dt);
    // 0x534ef4..0x534f68 decrements a soldier's clock only on collision frames.
    if(!input.soldier||input.collisionSinceUpdate){
        lastHitPlayerTime_-=dt;
        if(lastHitPlayerTime_<0){lastHitPlayerTime_=0;lastHitPlayer=-1;lastHitCanTeamKill=true;}
    }
    if(!destroyed||parameters.noDeath)return;
    if(!deathObserved_){deathObserved_=true;return;}
    if(input.retainWreck)return;
    if(deathRemaining<0){removed=true;return;}
    deathRemaining-=dt;
    if(deathRemaining<0){removed=true;return;}
    float span=parameters.timeToLiveAfterDeath-parameters.timeToStartFadeAfterDeath;
    if(parameters.fadeAtTimeToLiveAfterDeath&&deathRemaining<span) {
        float alpha=deathRemaining/span;
        if(alpha>0)opacity=uint8_t(int(255*std::min(alpha,1.f))&255);
    }
}
}
