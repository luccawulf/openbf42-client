// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_infantry_fire_internal.hpp"
#include "ai_infantry_avoid.hpp"
#include "ai_aimer.hpp"
namespace bf {
// BBMedicAssist reads actual Real or observer-side Known Information. The
// inherited Physical/Mobile getters and these template/radius getters must
// belong to that same published generation, not the current live enemy.
struct AiMedicInformation:AiFireTargetInformation {
    std::function<float()> radius;
    std::function<const AiUnitProperty&()> unitProperty;
    // AIObjectReal::update virtual+0x30, required on failed weapon selection.
    std::function<void()> updateObject;
};
struct AiMedicGeneratorState {
    bool initiated=false;
    std::optional<uint32_t> target;
    std::optional<int> weapon;
};
struct AiMedicAssistState {
    float urgency=0;
    std::optional<bool> changed=true;
    // The retail constructor allocates, but does not initialize, this array.
    // Full evaluation still establishes the next target/generator; its first
    // comparison is reported unknown rather than inventing an allocation byte.
    std::optional<uint32_t> target;
    AiMedicGeneratorState generator;
};
struct AiMedicAssistServices {
    std::function<const AiMedicInformation*()> current;
    std::function<const AiMedicInformation*(uint32_t)> resolve;
    std::function<int()> side;
    std::function<AiInformationGrid&(int,bool)> grid;
    std::function<const AiMedicInformation&(void*)> gridInformation;
    AiSoldierArmament* armament=nullptr;
    AiSoldierMobile* mobile=nullptr;
    std::function<int()> strengthClasses;
    std::function<float(float,float)> waterHeight,terrainHeight;
    std::function<V3(float,float)> terrainNormal;
    // IAPathfinding virtual+0x78 with actual Mobile search type.
    std::function<bool(int,AiMapPoint)> pointIsValid;
    std::function<bool(int,AiMapPoint,AiMapPoint,AiMapPoint&)> traceValidPoint;
    std::function<bool(uint8_t)> isOrderedBehavior;
    std::function<bool()> isTakingOrders;
    std::function<const std::vector<uint32_t>&(uint8_t)> orderList;
    std::function<float()> orderedMemoryFactor;
    std::function<float(unsigned)> radioValue;
    std::function<void(uint32_t)> setFiringTarget;
};
// getFriendlyUnits0x671140: clear, validate current, read side twice, radius40,
// neutral primary then own-side primary, side+Unit predicate; duplicates stay.
void originalAiMedicFriendlyUnits(V3,std::vector<uint32_t>&,const AiMedicAssistServices&);
bool originalAiMedicApplicable(const AiLiveInformation&,const AiSoldierArmament&);
void originalAiMedicInitialize(AiMedicGeneratorState&,uint32_t,int);
void originalAiMedicReset(AiMedicAssistState&);
float originalAiMedicAssistUrgency(AiMedicAssistState&,uint8_t,bool reevaluate,float weight,
    const AiMedicAssistServices&);
// ObjectMoved retains its initially-zero remembered point and updates it only
// on a strict distance-square increase; it reads position a second time then.
AiPlanCondition originalAiObjectMovedCondition(uint32_t,float,AiConditionObjects);
struct AiMedicPlanServices {
    AiMedicAssistServices objects;
    AiSoldierControl* control=nullptr;
    AiAimServices aim;
    AiConditionObjects conditions;
    std::function<uint32_t()> currentHandle;
    std::function<void()> clearContext,clearDebugger;
    std::function<std::shared_ptr<AiMoveToFindingPlan>(AiMoveToFindingArguments)> createMovement;
    std::function<std::shared_ptr<AiMoveToObjectFindingPlan>(AiMoveToObjectFindingArguments)> createMoveToObject;
    AiPlayerInput* input=nullptr;
    std::function<bool()> isDead;
    std::function<bool(uint32_t)> targetUsesVirtualFire;
    std::function<bool(const AiFireWeapon&)> supportsVirtualWeapon;
};
// Full self/ordinary Unit-target tree, including real MoveToObjectFinding,
// LookAtObject and single fire pulses. Special vehicle approach is guarded;
// a missing path/aim/input provider is never replaced with a successful stub.
std::shared_ptr<AiPlanStatement> originalAiMedicAssistPlan(AiMedicGeneratorState&,int behavior,
    bool hasPlan,std::shared_ptr<AiPlanStatement>& current,const AiMedicPlanServices&);
std::shared_ptr<AiDecisionBehavior> originalAiInfantryMedicBehavior(const AiBehaviorDeclaration&,
    AiMedicAssistServices,AiMedicPlanServices,AiMedicAssistState initialState={});
}
