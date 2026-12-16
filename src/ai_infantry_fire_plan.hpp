// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_infantry_fire.hpp"
#include "ai_plan_conditions.hpp"
#include "ai_goto_waypoint.hpp"
namespace bf {
// Original BBPFireInfantery per-bot FiringState, separate from the selected
// BBFire target/weapon and BotMain's firing-target timestamp. The constructor
// does not write pose+10; reading it requires the original producer.
struct AiInfantryFiringState {
    uint32_t target=0xffffffffu;
    int weapon=-1,count=-1;
    bool poseEnabled=false;
    std::optional<int> pose;
    std::array<bool,4> flags14{};
    V3 movementPoint{0,0,0};
    std::array<bool,2> flags24{};
    bool aimAtPoint=false;
    V3 aimPoint{0,0,0};
    float value34=0;
};
struct AiInfantryFireGeneratorState {
    bool initiated=false;
    uint32_t requestedTarget=0xffffffffu;
    int requestedWeapon=-1;
    AiInfantryFiringState firing;
    // Only the history fields written by init are represented here. Other
    // history fields and cover/movement state selection remain unadmitted.
    std::optional<uint32_t> history04,history14;
    std::optional<float> history18,history1c;
};
void originalAiInfantryFireInitialize(AiInfantryFireGeneratorState&,uint32_t target,int weapon);
float originalAiFirePrecisionRadius(uint32_t targetTypes,V3 minimum,V3 maximum);
int32_t originalAiFireAimControls(const AiControlProperty&);
int32_t originalAiFireLookControls(const AiControlProperty&);
// These factories must return the actual AimAtObject and LookAtObject paths;
// no successful replacement is supplied by this component. The aim request
// always uses zero local offset, false stop, and the three original false flags.
struct AiFirePlanAim {
    std::shared_ptr<AiPlanStatement> statement;
    std::function<AiPlanCondition(float radius,bool singleShot)> precision;
};
struct AiAimServices;
AiFirePlanAim originalAiFirePlanAim(const AiAimServices&,uint32_t target,uint64_t controls,int behavior,std::optional<V3> point);
struct AiInfantryFirePlanServices {
    AiInfantryFireServices fire;
    AiSoldierControl* control=nullptr;
    const AiTemplateDefinition* ownTemplate=nullptr;
    AiConditionObjects objects;
    std::function<uint32_t(uint32_t)> targetTypes;
    std::function<std::pair<V3,V3>(uint32_t)> targetBounds;
    std::function<AiFirePlanAim(uint32_t,uint64_t,int,std::optional<V3>)> createAim;
    std::function<std::shared_ptr<AiPlanStatement>(uint32_t,uint64_t,int)> createLook;
    // NotifyBot(type0): find original Spotted target, add1 to +2c if present.
    // Missing records are the original no-op, not permission to create one.
    std::function<void(uint32_t,int)> notifyTarget;
    std::function<std::shared_ptr<AiPlanStatement>(uint32_t,float,uint64_t,int)> createTurnTo;
    AiWaypointPoseServices pose;
    std::function<float()> sharedUniform;
};
std::shared_ptr<AiPlanStatement> originalAiWeaponMagazineSnapshot(
    std::shared_ptr<AiFireWeapon>,std::shared_ptr<int>,int behavior);
std::shared_ptr<AiPlanStatement> originalAiFiringNotification(
    uint32_t target,std::function<void(uint32_t,int)>,int behavior);
// Original createFirePlan0x69c918 tree for ordinary on-foot, nonheated primary
// firearms, including the optional SoldierPose child and object or fixed-point aim. Does not admit the outer
// cover/history/state-selection createPlan or invent its FiringState inputs.
std::shared_ptr<AiPlanStatement> originalAiInfantryCreateFirePlan(
    const AiInfantryFiringState&,int behavior,const AiInfantryFirePlanServices&);
}
