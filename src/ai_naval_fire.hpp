// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_aimer.hpp"
namespace bf {
class AiServerVehiclePositions;
struct AiSpottedObject;
struct AiLargeBoreWeaponChoice {
    int slot=-1;
    float strength=0;
    float maximumRange=0;
};
AiLargeBoreWeaponChoice originalAiLargeBoreWeapon(AiServerVehiclePositions&,uint32_t handle,int targetClass,
    float distance,const AiSpottedObject* personalSighting);
bool originalAiLargeBoreTargetInRange(const AiLargeBoreWeaponChoice&,bool mobileGunner,
    bool groundGunAgainstAircraft,bool antiAircraft,float distance,float targetSpeed);
struct AiLargeBoreScore {
    float value=0;
    bool priority=false;
};
AiLargeBoreScore originalAiFixedLargeBoreScore(float unitStrength,float enemyStrength,int harmlessThreshold,
    const AiLargeBoreWeaponChoice&,float distance,float speed,bool aaAgainstAircraft,
    bool personal,float timeSinceLost,std::optional<float> timeSinceAttack);
// BFEnvironment retains one Aimer for indirect visibility checks across requests.
class AiIndirectFireSight {
    AiAimer aimer_;
public:
    // The caller binds the two excluded AI objects, coarse=false, scale=0
    // and checkCover=true to the level's original collision query.
    bool clear(const AiWeaponTemplate&,float worldGravity,V3 start,V3 target,
        const std::function<double()>& time,const std::function<V3()>& weaponPosition,
        const std::function<bool(V3,V3)>& blocked);
};
// Saved in BAPIWFire+28. Modes 1 and 2 build the firing tree even for
// equipment without Mobile. Mode 3 omits the tree and reports the target.
enum class AiFire2dMode:uint8_t { Approach=0,Spotted=1,Indirect=2,NoShot=3 };
AiFire2dMode originalAiFire2dMode(bool mobile,float distance,float maxRange,
    bool spottedAndVisible,const std::function<bool()>& hasIndirectLineOfFire);
struct AiInfantryFireInternalServices;
float originalAiFire2dPrecisionRadius(V3 minimum,V3 maximum,bool air,float distance,const AiWeaponTemplate&);
// BBPFire2d modes 1 and 2 share this branch after the mounted weapon is selected.
std::shared_ptr<AiPlanStatement> originalAiFixedGunFiringTree(int behavior,uint32_t target,int slot,
    std::shared_ptr<AiFireWeapon>,const AiControlProperty&,const AiInfantryFireInternalServices&,float distance);
}
