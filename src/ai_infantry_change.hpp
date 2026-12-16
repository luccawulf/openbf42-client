// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_infantry_fire_target.hpp"
#include "ai_plane_control.hpp"
#include "ai_move_to_object.hpp"
#include "ai_bot_runtime.hpp"
#include "ai_control_runtime.hpp"
#include "ai_mobile_runtime.hpp"
namespace bf {
struct AiBehaviorDeclaration;
class AiDecisionBehavior;
// These are the original object/Unit getters, not estimates from map icons or
// vehicle template names. Exactly one actual Real/Known generation is required.
struct AiChangeInformation:AiFireTargetInformation {
    std::function<bool()> isPrimary,unitIsOccupied;
    std::function<uint32_t(int)> primaryInformation;
    std::function<float()> radius;
    std::function<V3(float)> mobilePositionAt;
    std::function<int()> mobileSearchType; // Controlled vehicle Mobile template.
    std::function<const AiUnitProperty&()> unitProperty;
};
using AiChangeObjects=std::function<const AiChangeInformation*(uint32_t)>;
// vehicleOccupied0x60aed0 checks the primary and then its actual AI secondary
// list. ObjectOccupied checks only the selected Unit's actual PCO ancestry.
bool originalAiChangeVehicleOccupied(uint32_t,int,AiChangeObjects);
AiPlanCondition originalAiChangeObjectOccupied(uint32_t,AiChangeObjects);
AiPlanCondition originalAiChangeObjectEnemyOccupied(uint32_t,AiChangeObjects,
    std::function<int()> side);
float originalAiChangeDriverFactor(const AiChangeInformation&,bool sameDriver);
float originalAiChangeRadioFactor(const AiChangeInformation&,std::function<float(unsigned)>);
bool originalAiChangeUpsideDown(const AiChangeInformation&,float threshold,
    std::function<V3(float,float)> terrainNormal);

struct AiChangeGeneratorState {
    bool initiated=false;
    // BBPChange allocates these arrays without initial values; force-init is
    // not permission to fabricate a target or a same-primary flag.
    std::optional<uint32_t> target;
    std::optional<bool> samePrimary;
};
void originalAiChangeInitialize(AiChangeGeneratorState&,uint32_t,bool samePrimary);
class AiChangeVehicleRequestPlan final:public AiPlanStatement {
    AiBotPlanState& bot_;
public:
    AiChangeVehicleRequestPlan(uint32_t,AiBotPlanState&);
    const uint32_t target;
    unsigned id()const override{return 25;}
    bool executeDefault(AiPlanContext&,AiPlanFlow&)override;
};
class AiUpdateVehiclePlan final:public AiPlanStatement {
    bool& updateCurrentEquipment_;
public:
    // Reference the caller's actual BotMain+58 flag (constructor value false).
    // The decision dispatcher consumes it later; this leaf does not refresh.
    AiUpdateVehiclePlan(bool& updateCurrentEquipment,int behavior);
    unsigned id()const override{return 23;}
    bool executeDefault(AiPlanContext&,AiPlanFlow&)override;
};
class AiChangeInfoPlan final:public AiPlanStatement {
public:
    AiChangeInfoPlan(uint32_t,std::shared_ptr<AiPlanStatement>,int behavior);
    const uint32_t target;
    const std::shared_ptr<AiPlanStatement> child;
    unsigned id()const override{return 14;}
    unsigned infoType()const override{return 7;}
    uint64_t controls()const override{return child->controls();}
    bool executeDefault(AiPlanContext&,AiPlanFlow&)override;
};
struct AiInfantryChangePlanServices {
    std::function<const AiChangeInformation*()> current;
    AiChangeObjects resolve;
    std::function<uint32_t()> currentHandle;
    std::function<int()> side;
    AiSoldierControl* control=nullptr;
    std::function<const AiControlProperty&(uint32_t)> vehicleControls;
    std::optional<AiPlaneMotionServices> flight;
    AiSoldierMobile* mobile=nullptr;
    AiPlayerInput* input=nullptr;
    std::function<bool()> isDead;
    std::function<void()> clearContext,clearDebugger;
    AiConditionObjects conditions;
    const AiPathfindingSetup* navigation=nullptr;
    std::function<std::shared_ptr<AiMoveToFindingPlan>(AiMoveToFindingArguments)> createMovement;
    std::function<std::shared_ptr<AiMoveToObjectFindingPlan>(AiMoveToObjectFindingArguments)> createMoveToObject;
};
// BBPChange on foot uses MoveToObjectFinding or the authored rear approach
// through MoveToFinding. Both use the normal input Trigger and entry checks.
// BBChange's full urgency/vehicle selection and actual AI vehicle factories
// remain separate admission requirements; this is not a complete BBChange.
std::shared_ptr<AiPlanStatement> originalAiInfantryChangePlan(AiChangeGeneratorState&,
    int behavior,AiBotPlanState&,bool* updateCurrentEquipment,
    const AiInfantryChangePlanServices&);
std::shared_ptr<AiPlanStatement> originalAiInfantryChangePlan(AiChangeGeneratorState&,
    int behavior,AiBotPlanState&,bool& updateCurrentEquipment,const AiInfantryChangePlanServices&);
class AiSoldierKnowledge;
class AiEnvironmentGrids;
std::pair<float,float> originalAiChangeWeights(float fire,float move);
struct AiOnFootHardwareServices {
    std::function<float(uint32_t,bool)> score; // Shared equipment scorer; true evaluates an alternative.
    std::function<int()> soldierPathType;
    bool alwaysCheckSoldierApproach=false;
    std::function<bool(const AiChangeInformation&,int)> runwayClear;
    std::function<int(const AiChangeInformation&)> equipmentPathType;
    std::function<V3(float,float)> terrainNormal;
    std::function<bool(int,V3)> validPosition;
    std::function<float(unsigned)> radioStrength;
    std::function<bool(int,std::array<float,2>,std::array<float,2>)> traceValidPoint;
};
struct AiHardwareRanking {uint32_t handle;float score;};
// Compare a grid primary and the registered child generations in original order.
void originalAiRankOnFootHardware(const AiChangeInformation&,V3 origin,int side,
    int soldierPathType,float hardwareRadius,const AiOnFootHardwareServices&,const AiChangeObjects&,AiHardwareRanking&);
struct AiOnFootHardwareChoice {
    uint32_t current;float ownScore;AiHardwareRanking best;
    bool choseSoldier=false;
    const char* unavailable=nullptr;
};
using AiMountedHardwareSearch=std::function<void(const AiChangeInformation&,int equipmentPath,int soldierPath,AiHardwareRanking&)>;
AiOnFootHardwareChoice originalAiRankMountedHardware(uint32_t current,uint32_t soldier,int side,bool full,
    const AiChangeObjects&,const AiOnFootHardwareServices&,const AiMountedHardwareSearch&);
AiOnFootHardwareChoice originalAiCheckMountedHardware(AiLiveInformationWorld&,AiSoldierKnowledge&,AiEnvironmentGrids&,
    uint32_t current,uint32_t soldier,int side,bool full,const AiChangeObjects&,const AiOnFootHardwareServices&);
AiOnFootHardwareChoice originalAiCheckOnFootHardware(AiLiveInformationWorld&,AiSoldierKnowledge&,AiEnvironmentGrids&,
    uint32_t current,int side,const AiChangeObjects&,const AiOnFootHardwareServices* services);
AiOnFootHardwareChoice originalAiCheckOnFootHardware(AiLiveInformationWorld&,AiSoldierKnowledge&,AiEnvironmentGrids&,
    uint32_t current,int side,const AiChangeObjects&);
struct AiOnFootChangeServices {
    std::function<AiOnFootHardwareChoice()> search,cheapPassengerSearch;
    std::function<float()> equipmentAge,orderFactor;
    std::function<bool()> bailAllowed;
    std::function<const char*(uint32_t target)> missingEntryProvider;
};
std::shared_ptr<AiDecisionBehavior> originalAiOnFootCurrentEquipmentChange(const AiBehaviorDeclaration&,
    AiOnFootChangeServices,AiInfantryChangePlanServices,bool* requestUpdate);
// Inputs to BBChangeLandingCraft. The resolver owns stable views over the
// bot's side-specific Information generations for one evaluation.
struct AiLandingCraftChangeServices {
    AiChangeObjects resolve;
    std::function<uint32_t()> currentHandle,soldierHandle,requestedPco;
    std::function<int()> side;
    std::function<float()> moveInclination,fireInclination,orderFactor;
    std::function<const std::array<float,6>&()> enemyTypes,enemyStrengths;
    using CandidateScore=std::function<float(uint32_t candidate,uint32_t current,bool alternative,float fireWeight,float moveWeight)>;
    std::function<CandidateScore(const std::array<float,6>& strengths,const std::array<float,6>& types)> vehicleScorer;
    std::function<float(unsigned)> radioValue;
    std::function<bool(V3)> inLandingZone;
    std::function<bool(uint32_t)> landContact;
    std::function<float(uint32_t)> speed;
    std::function<bool(uint32_t,V3)> validSoldierPosition;
    std::function<float(float,float)> terrainHeight,waterHeight;
    std::function<V3(float,float)> terrainNormal;
    std::function<void(uint32_t primary,bool currentIsPrimary)> onDisembark;
    std::function<const char*(uint32_t station)> missingSeatSwitch;
    std::function<int()> lod;
    std::function<void()> teleport;
    std::function<double()> time;
    std::function<void()> clearContext,clearDebugger;
};
std::shared_ptr<AiDecisionBehavior> originalAiLandingCraftChange(const AiBehaviorDeclaration&,
    AiLandingCraftChangeServices={});
}
