// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_real_positions.hpp"
#include "ai_plane_control.hpp"
#include "ai_cover_information.hpp"
#include "ai_vehicle_cover.hpp"
#include "ai_sound_dispatch.hpp"
#include "ai_vehicle_unit.hpp"
#include "ai_vehicle_control.hpp"
#include "ai_vehicle_mobile.hpp"
#include "ai_soldier_armament_runtime.hpp"
namespace bf {
struct AiServerSoldierWorldSources;
struct AiMountedAimWeapon {
    VehicleWeaponState& firearm;
    const AiWeaponTemplate& definition;
    M4 transformation;
    unsigned slot;
};
struct AiCoverSelectionInformation;
class AiKnownInformationWorld;
struct AiVehicleTemplateCaches {
    AiVehiclePortalCache portalMeshes;
    std::map<const AiTemplatePlugin*,std::shared_ptr<AiCoverTemplateState>> cover;
    std::map<const AiTemplatePlugin*,std::shared_ptr<AiPhysicalTemplateState>> physical;
    std::map<const AiTemplatePlugin*,std::shared_ptr<AiUnitTemplateState>> unit;
    std::map<const AiTemplatePlugin*,std::shared_ptr<AiControlTemplateState>> control;
    std::map<const AiTemplatePlugin*,std::shared_ptr<AiArmamentTemplateState>> armament;
};
// One placed, mobile primary with linked PCOs, backed by the placement world's
// graph, armor and body. All owners and declarations outlive this binding.
class AiServerVehiclePositions {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    AiServerVehiclePositions(Vfs&,AiServerPlacedSpawnWorld&,AiRealPositions&,AiLiveInformationWorld&,
        AiVehicleTemplateCaches&,const AiPathfindingSetup&,const AiServerSoldierWorldSources&,
        const AiWeaponTemplateRegistry&,const VehicleWeaponCatalog&,AiHandWeaponWorld::ProjectileInitializer);
    AiServerVehiclePositions(AiServerPlacedSpawnWorld&,AiRealPositions&,AiLiveInformationWorld&);
    void initialize(Vfs&,AiVehicleTemplateCaches&,const AiPathfindingSetup&,const AiServerSoldierWorldSources&,
        const AiWeaponTemplateRegistry&,const VehicleWeaponCatalog&,AiHandWeaponWorld::ProjectileInitializer);
    ~AiServerVehiclePositions();
    bool owns(ObjectNode&)const;
    const VehicleCollisionGraph& graph()const;
    AiPilotRouteHandler botPilotRoute()const;
    AiRealPositions::Position& position(ObjectNode&)const;
    const AiCoverSelectionInformation* coverSelection(uint32_t,ObjectNode&);
    AiCoverInformation* coverInformation(ObjectNode&);
    int activeFireSlot(uint32_t handle) const;
    std::optional<AiMountedAimWeapon> activeFirearm(uint32_t handle) const;
    V3 fireWeaponPosition(uint32_t,int slot) const;
    std::shared_ptr<AiFireWeapon> fireWeapon(uint32_t,int slot) const;
    bool hasOrdinaryMountedFire(ObjectNode& station) const;
    static bool supportsOrdinaryMountedFire(const AiFireWeapon&);
    void rearm(uint32_t handle,float amount,int side);
    void selectFireWeapon(uint32_t,int slot,int side);
    V3 aimVelocity(const AiLiveInformation&);
    AiVehicleUnit& unit(ObjectNode&);
    AiVehicleControl& control(ObjectNode&);
    AiObjectPhysical& physical();
    AiObjectPhysical& physical(ObjectNode&);
    AiObjectMobile& mobile();
    bool touchingLand(uint32_t handle,V3& contact)const;
    void bindKnowledge(AiKnownInformationWorld&);
    uint32_t informationForSide(ObjectNode&,int side);
    float longestWeaponRange(uint32_t)const;
    const AiWeaponTemplate* lastFiredWeapon(uint32_t)const;
    uint32_t sector(uint32_t)const;
    bool isAntiAircraft(uint32_t)const;
    float knownHealth(uint32_t)const;
    float knownMaximumHealth(uint32_t)const;
    int physicalMaterial(ObjectNode&);
    int knownStrengthType(uint32_t)const;
    float knownRadius(uint32_t)const;
    float knownMass(uint32_t)const;
    GeometryBounds knownLocalBounds(uint32_t)const;
    V3 knownVelocity(uint32_t)const;
    V3 knownPositionEstimate(uint32_t)const;
    V3 knownPositionEstimateAt(uint32_t,double targetTime)const;
    bool knownValidPosition(uint32_t,V3&)const;
    void releaseFromSpawner(const AiLiveInformation&);
    void setTransformation(const AiLiveInformation&,const M4&,int side);
    bool spawnerHolding(ObjectNode&)const;
    ObjectNode* spawnerPco(ObjectNode&)const;
    const AiInformationUnitState& knownUnit(uint32_t)const;
    const AiSoundEmitter& sound(ObjectNode& root);
};
}
