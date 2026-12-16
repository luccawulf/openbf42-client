// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_plan.hpp"
#include "ai_soldier_armament_runtime.hpp"
#include "ai_control_runtime.hpp"
#include "hand_weapon.hpp"
namespace bf {
using AiFireCondition=std::function<bool(AiPlanContext&)>;
// The actual BotMain/Information consumers, not target selection or a stand-in
// visibility test. targetTypes reads the selected (possibly Known) Information;
// nullopt means its original handle no longer resolves.
class AiServerVehiclePositions;
struct AiInfantryFireServices {
    AiLiveInformationWorld* information=nullptr;
    AiSoldierArmament* armament=nullptr;
    std::function<uint32_t()> currentHandle;
    std::function<std::optional<uint32_t>()> targetTypes;
    std::function<float()> botSkill,firingTargetTime;
    // Current owning soldier input/pose, read when setAIDeviation immediately
    // invokes HandFireArms::updateDeviation(false). Jump flag is forced false.
    std::function<HandWeaponDeviationInput()> weaponInput;
    AiServerVehiclePositions* station=nullptr;
    std::function<double()> time;
};
class AiChangeWeaponPlan final:public AiPlanStatement {
    AiInfantryFireServices services_;
    std::shared_ptr<AiFireWeapon> weapon_;
    uint64_t controls_=0;
public:
    AiChangeWeaponPlan(AiInfantryFireServices,int weaponSlot,int behavior);
    const int weaponSlot;
    unsigned id()const override{return 24;}
    uint64_t controls()const override{return controls_;}
    bool executeDefault(AiPlanContext&,AiPlanFlow&)override;
};
class AiFireTriggerPlan final:public AiPlanStatement {
    uint64_t controls_;
public:
    AiFireTriggerPlan(unsigned input,bool continuous,AiFireCondition start,
        AiFireCondition stop,AiFireCondition continuation,uint64_t controls,int behavior);
    const unsigned input;
    const bool continuous;
    AiFireCondition start,stop,continuation;
    bool triggered=false;
    unsigned id()const override{return continuous?11:10;}
    uint64_t controls()const override{return controls_;}
    // Retail default execution fails; the authored interpreter entry is required.
    bool executeDefault(AiPlanContext&,AiPlanFlow&)override;
};
// The shared entry consults firing services only for primary/alternate fire.
// Seat selection and use operate on the invoking bot's input directly.
bool originalAiTriggerEntry(AiPlanStatement&,AiPlanContext&,AiPlanFlow&,const AiInfantryFireServices*);
bool originalAiInfantryTriggerEntry(AiPlanStatement&,AiPlanContext&,AiPlanFlow&,const AiInfantryFireServices&);
void originalAiRegisterInfantryTriggerEntries(AiPlanInterpreter&,unsigned lod,const AiInfantryFireServices&);
// Bounded createFirePlan0x69c918 leaf. Original burst declaration selects
// TriggerContinously; precision and stop conditions must come from the caller's
// real aim/ammo plan. This is NOT the unrecovered full BBPFireInfantery factory.
std::shared_ptr<AiFireTriggerPlan> originalAiOrdinaryFireTrigger(const AiFireWeapon&,
    AiFireCondition precision,AiFireCondition stop,int behavior);
// EntryMouseTurretAimAt's final camera-to-input consumer, after a real Aimer (or
// its recovered direct-target fallback) produced direction. No aim solver,
// visibility, prediction or precision is inferred here; tolerance is retail 0.
template<class Control>
AiMouseLookErrors originalAiTurretAimDirection(const Control& control,uint32_t handle,const AiDirection& direction,AiPlayerInput& input){
    AiMouseLookErrors errors;
    // EntryMouseTurretAimAt reads the camera before the mouse consumer.
    // That consumer (0x631f34..0x631f90) requests relative yaw only when
    // the template restricts yaw; ordinary infantry must not read it eagerly.
    const auto camera=control.cameraBasis(handle);
    const auto properties=control.property(handle).infantry();
    constexpr float pi=0x1.921fb6p+1f;
    const float yaw=properties.cameraMinYaw>-pi||properties.cameraMaxYaw<pi?
        control.cameraRelativeRotation(handle).x:0.f;
    originalAiMouseLookForMovement(direction,camera,yaw,properties,0,errors,input);return errors;
}
}
