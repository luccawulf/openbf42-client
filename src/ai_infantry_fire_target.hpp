// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_bot_sensing.hpp"
#include "ai_known_information.hpp"
#include "ai_soldier_armament_runtime.hpp"
namespace bf {
class AiServerVehiclePositions;
struct AiStrategicAreaSpatial;
// Original virtual interfaces, over one actual Real or observed Known
// generation. Missing callbacks are NOT successful/no-op original services.
struct AiFireTargetMobile {
    std::function<V3()> velocity,positionEstimate;
    std::function<float()> speedMagnitude,maximumSpeed;
};
struct AiFireTargetInformation {
    const AiLiveInformation* real=nullptr;
    const AiKnownInformation* known=nullptr;uint32_t knownHandle=UINT32_MAX;
    std::function<float()> health;
    std::function<int()> strengthType;
    std::optional<AiFireTargetMobile> mobile;
    std::function<const AiInformationUnitState&()> unit;
    // vehicleOccupied, getOccupiedObject, AIObject first/next child. The
    // occupied replacement affects Unit strength, not temperature/identity.
    std::function<bool(int)> occupied;
    std::function<uint32_t(int)> occupiedObject;
    std::function<uint32_t()> childrenCursor;
    std::function<uint32_t(uint32_t&,int)> nextChild;
};
float originalAiFireWeaponStrength(int strength,int ammunition,float unconfirmed);
struct AiFireTargetState {
    bool changed=true;float urgency=0;
    uint32_t target=UINT32_MAX;int weapon=-1;
};
// BBFire owns this map once, alongside arrays of per-bot state. Failed-fire
// feedback must not be duplicated into a separate cache for each bot.
struct AiFireTargetShared {
    float feedbackSweep=0;
    std::map<uint32_t,float> feedback;
    float& feedbackFor(uint32_t); // original default -10000
};
struct AiFireTargetServices {
    std::function<const AiFireTargetInformation*()> current;
    std::function<const AiFireTargetInformation*(uint32_t)> resolve;
    std::function<const std::vector<const AiSpottedObject*>&()> enemies;
    // Actual own-side Armament; ammo and authored weapon data are never
    // guessed from the currently displayed gun or synthesized inventory.
    AiSoldierArmament* armament=nullptr;
    AiServerVehiclePositions* station=nullptr;
    std::function<V3()> cameraPosition;
    std::function<bool(V3,V3,std::array<ObjectNode*,3>,bool,float,bool)> blockedFireLine;
    std::function<int()> botLod,exposedSoldierStrengthType;
    AiFireTargetShared* shared=nullptr;
    std::function<const AiUnitProperty&()> currentUnitProperty;
    std::function<double()> time;
    std::function<const std::array<float,6>&()> armourClassValues;
    std::function<float(float,float)> waterHeight,terrainHeight;
    // BBFire resolves the assigned area once and retains it through the target scan.
    std::function<const AiStrategicAreaSpatial*()> assignedArea;
    std::function<std::optional<float>(uint32_t)> attackingSince;
    std::function<void(float)> setHadPrecisionTime;
    std::function<bool(uint8_t)> isOrderedBehavior;
    std::function<bool()> isTakingOrders;
    std::function<const std::vector<uint32_t>&(uint8_t)> orderList;
    std::function<float()> orderedMemoryFactor;
    std::function<float(unsigned)> radioValue;
    std::function<int()> harmlessThreshold;
    // Actual BBPFire state/consumers. No default implementations. The full
    // Fire factory still needs its Aimer/conditions before it may be admitted.
    std::function<bool()> generatorInitiated;
    std::function<void()> resetGenerator;
    std::function<void(uint32_t)> setFiringTarget;
    std::function<void(uint32_t,int)> initializeGenerator;
    std::function<void(float)> addFireInclination;
};
// BBFire's ordinary infantry and fixed-turret branches, including target ranking,
// feedback/recent attacker/lost sight/region/range factors, target retention,
// radio/order modifiers and original quantized urgency curve.
float originalAiInfantryFireTargetUrgency(AiFireTargetState&,uint8_t behavior,
    bool reevaluate,float weight,const AiFireTargetServices&);
// BBFireUnarmed stores inclination separately from its always-zero plan urgency.
void originalAiUnarmedFireTarget(AiFireTargetState&,uint8_t behavior,
    bool reevaluate,float weight,const AiFireTargetServices&);
float originalAiFireDecliningCurve(float);
// The original initializer data, shared with Main; no separately fitted curve.
const std::array<float,101>& originalAiFireDecliningCurveValues();
float originalAiFirePairVariation(uint32_t own,uint32_t terminalTarget);
}
