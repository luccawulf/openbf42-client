// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_aimer.hpp"
namespace bf {
class AiServerVehiclePositions;
struct AiSpottedObject;
int originalAiLargeBoreWeapon(AiServerVehiclePositions&,uint32_t handle,int targetClass,
    float distance,const AiSpottedObject* personalSighting);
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
}
