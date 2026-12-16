// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_model.hpp"
#include <array>
#include <functional>
#include <optional>

namespace bf {
std::optional<simd::float3> originalClientExplosionSoldierSpeed(simd::float3 blastMinusSoldier,float radius);
// Armor's differential one-second collision list. It holds 15 live entries in
// a 16-slot ring; equality at zero has not yet expired in the PPC branch.
class ArmorCollisionHistory {
    std::array<uint64_t,16> objects_{};
    std::array<float,16> delay_{};
    unsigned begin_=0,end_=0;
public:
    bool contains(uint64_t other) const;
    void add(uint64_t other);
    void update(float dt);
    size_t size() const {return (end_-begin_)&15;}
};

class DamageMaterials {
public:
    struct Material {uint32_t attack=~0u,defense=~0u;float damage=0;};
    std::map<uint32_t,Material> materials;
    std::map<std::pair<uint32_t,uint32_t>,float> cells;
    float defaultDamageMod=0;
    float damageFor(uint32_t material) const;
    float damageMod(uint32_t attacker,uint32_t defender) const;
    static DamageMaterials load(Vfs&,const std::string& entry="bf1942/game/materialmanagersettings.con");
    size_t scriptCount=0;
    std::vector<std::string> issues;
};

struct ArmorParameters {
    bool enabled=true;
    float hitpoints=10,maxHitpoints=10,damageMod=1,angleMod=0,speedMod=.05f;
    float criticalDamage=0,hpLostWhileCriticalDamage=1,hpLostWhileUpSideDown=1;
    bool damageFromWater=false,damageFromDeepWater=false;
    float waterDamageDelay=0,deepWaterDamageDelay=1,deepWaterLevel=0;
    float hpLostWhileDamageFromWater=1,hpLostWhileDamageFromDeepWater=1;
    float timeToLiveAfterDeath=10,timeToStartFadeAfterDeath=8;
    bool fadeAtTimeToLiveAfterDeath=true,respawnOnDeath=false,noDeath=false;
    bool canBeRepairedAndDestroyed=false;
    float explosionRadius=15,explosionDamage=10,explosionForce=150,explosionForceMod=1,explosionForceMax=300;
    uint32_t explosionMaterial=204;
    static ArmorParameters fromNode(const VehicleNode&);
};

// Direct float properties of SimpleObjectTemplate shared by vehicle import and
// the ordered console. Properties with setter side effects are handled separately.
struct ArmorScalarProperty {
    const char* name;
    float ArmorParameters::*member;
};
inline constexpr ArmorScalarProperty armorScalarProperties[]={
    {"damagemod",&ArmorParameters::damageMod},{"speedmod",&ArmorParameters::speedMod},
    {"anglemod",&ArmorParameters::angleMod},{"criticaldamage",&ArmorParameters::criticalDamage},
    {"waterdamagedelay",&ArmorParameters::waterDamageDelay},
    {"hplostwhilecriticaldamage",&ArmorParameters::hpLostWhileCriticalDamage},
    {"hplostwhileupsidedown",&ArmorParameters::hpLostWhileUpSideDown},
    {"hplostwhiledamagefromwater",&ArmorParameters::hpLostWhileDamageFromWater},
    {"explosionradius",&ArmorParameters::explosionRadius},{"explosiondamage",&ArmorParameters::explosionDamage},
    {"explosionforce",&ArmorParameters::explosionForce},{"explosionforcemod",&ArmorParameters::explosionForceMod},
    {"explosionforcemax",&ArmorParameters::explosionForceMax},{"timetoliveafterdeath",&ArmorParameters::timeToLiveAfterDeath}
};

// Ordinary non-soldier GameServer::handleCollisionObjectVsObject branch.
// Inputs are the unscaled notification velocity/normal and original mesh
// material IDs, not the later mass-split response impulse.
float vehicleCollisionDamage(const DamageMaterials&,const ArmorParameters& defender,
    const ArmorParameters* attacker,simd::float3 relativeVelocity,simd::float3 normal,
    uint32_t attackerMaterial,uint32_t defenderMaterial);
float vehicleTerrainCollisionDamage(const DamageMaterials&,const ArmorParameters& defender,
    simd::float3 velocity,simd::float3 normal,uint32_t terrainMaterial,uint32_t defenderMaterial);

class VehicleDynamics;
class SoldierPreview;
struct CollisionDamageSource {
    const VehicleDynamics* vehicle=nullptr;
    const SoldierPreview* soldier=nullptr;
    std::optional<simd::float3> speed;
};
struct CollisionDamage {
    size_t hitNode;
    float amount;
    simd::float3 place,relativeSpeed;
    std::optional<simd::float3> victimSpeed;
    CollisionDamageSource source;
};
bool collisionDriverResponsible(simd::float3 relative,simd::float3 attacker,simd::float3 victim);
int collisionDriverAfterExit(int current,int previous,double exitTime,double now);

struct ArmorUpdateInputs {
    // The caller must recover the original terrain/contact predicates before
    // enabling these. A rolled orientation alone is not the original test.
    bool upsideDown=false,waterCollision=false,deepWater=false;
    bool soldier=false; // Armor update excludes BFSoldier from critical/upside decay.
    bool collisionSinceUpdate=false;
    bool retainWreck=false;
};
bool armorUpsideDown(const simd::float4x4& ownerWorld,float ownerBoundingRadius,
    float terrainHeight,simd::float3 terrainNormal,float lastCollisionHeight,
    bool collisionSinceUpdate,bool sleeping);
class ArmorState {
    float periodic_=0,waterDelay_=0,deepWaterDelay_=0,lastHitPlayerTime_=0;
    bool deathObserved_=false;
public:
    ArmorParameters parameters;
    ArmorCollisionHistory collisions;
    float hitpoints=0,maxHitpoints=0,deathRemaining=0;
    bool destroyed=false,critical=false,removed=false;
    bool sendingMessage=false;
    bool collisionWithWater=false;
    int lastHitMaterial=-1;
    int lastHitPlayer=-1;
    bool lastHitCanTeamKill=true;
    bool lastHitWeaponKnown=false;
    std::string lastHitWeaponTemplate;
    void rememberPlayerHit(int player,bool canTeamKill,bool weaponKnown=false,const std::string& weaponTemplate={});
    std::function<void(bool)> selectDestroyedLod;
    std::function<void(unsigned)> message;
    // status invokes the blast after all message-21 handlers return, while
    // sendingMessage is still true and hitpoints still holds its old value.
    std::function<void()> explosion;
    // Internal deterioration uses GameServer giveDamage with world place 0.
    // The owner supplies its root transform; direct contacts set place first.
    simd::float3 lastHitPlace{0,0,0};
    std::function<void()> beforePeriodicDamage;
    std::function<void(float,simd::float3)> giveEnvironmentalDamage;
    void environmentalDamage(float amount,simd::float3 place);
    std::function<bool(const CollisionDamage&)> giveCollisionDamage;
    void collisionDamage(const CollisionDamage&);
    // GameServer::_giveDamage's occupied-PCO continuation precedes Armor.
    std::function<void(float)> beforeDamage;
    // Optional damage conversion for an imported player controller, after the
    // input observer and before the native health/lifetime notification.
    std::function<float(float)> filterDamage;
    // Owning BFSoldier::handleDamage continuation, after Armor stores HP.
    std::function<void(float)> afterDamage;
    // Armor::playEffect phase, after periodic damage and before contact expiry.
    std::function<void()> updateEffects;
    uint8_t opacity=255;
    size_t destructionCount=0;
    explicit ArmorState(ArmorParameters={});
    // Returns true on the single alive→destroyed transition. Effects, seat
    // destruction and explosion callbacks must follow that transition.
    bool damage(float amount,bool fromCollision=false,const std::function<void()>& onDestroyed={});
    // Armor::heal 0x534028, local authoritative-server branch.
    void heal(float amount);
    void setHitpoints(float value);
    // Armor update and owning SimpleObject's lifetime branch, in that order.
    void update(float dt,ArmorUpdateInputs={});
};
}
