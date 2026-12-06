// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "spawn_menu.hpp"
#include "crosshair.hpp"
#include "vehicle_hud_state.hpp"
#include "soldier_recovery.hpp"
#include <array>
#include <simd/simd.h>
namespace bf {
class JeepLiveWorld;
class SoldierPlayerOwner;
struct KitClassParticipant {int playerId=0,team=0,kitClass=0;bool hasPrimarySoldier=false;};
std::array<int,5> originalKitClassCounts(int localId,int team,const std::vector<KitClassParticipant>&);
std::array<int,5> originalKitClassCounts(const SoldierPlayerOwner&,const std::vector<const SoldierPlayerOwner*>&);
struct MenuKit {
    std::string objectTemplate,icon,name,activeName,healthEmpty,healthFull;
};
struct MenuSoldierIcons {
    std::string teamFlag;
    std::array<std::string,3> pose; // standing, crouching, prone
};
// Original level game.setKit + BFSoldier/Kit template menu properties. This
// selects presentation metadata only; it does not spawn/equip any weapons.
struct KitMenuProfile {
    std::map<int,std::map<int,MenuKit>> teams; // Original team/index kit bindings; no fixed class count.
    std::map<int,MenuSoldierIcons> soldiers;
    static KitMenuProfile load(Vfs&,const std::string& levelPrefix);
    bool hasKit(int team,int index) const;
    void bind(SpawnMenuView&,int selectedKit,const std::array<int,5>& liveClassCounts={}) const;
    std::vector<std::string> textures() const;
};
struct KitMenuInteraction {
    int selectedKit=1,pointerKit=-1,hoverKit=-1;
    // Original row enter/leave is event driven. A selection clears its hover
    // flag even if the pointer stays inside that same row.
    void move(const SpawnMenuFrame&,float x,float y);
    bool select(const SpawnMenuButton&);
    void bind(SpawnMenuView&) const;
};
// Vehicle::enterVehicle selects metadata from the occupied PCO, including
// passenger/gunner seats. Coordinates describe that PCO on the vehicle icon.
struct VehicleHudDefinition {
    std::string icon,primaryAmmoIcon,secondaryAmmoIcon;
    float positionX=0,positionY=0;
    int weaponIcons=0,primaryAmmoBar=0,secondaryAmmoBar=0;
    bool hasTurretIcon=false;
    static VehicleHudDefinition fromProperties(const std::map<std::string,std::string>&);
};
struct VehicleTurretHud {bool visible=false;float rotation=0;};
// BfMenu updateHud: occupied PCO world basis versus RenderView forward;
// visible only in original camera mode3 with template setHasTurretIcon.
VehicleTurretHud vehicleTurretHud(const VehicleHudDefinition&,int cameraMode,
    simd::float4x4 controlledWorld,simd::float3 renderViewForward);
struct SoldierAmmoHudDefinition {
    int type=0,barSize=0,x=5,y=-11,textX=6,textY=4;
    bool hasMag=true;
    std::string bar,fill,icon;
    static SoldierAmmoHudDefinition fromProperties(const std::map<std::string,std::string>&);
};
void bindSoldierAmmoHud(SpawnMenuView&,const SoldierAmmoHudDefinition&,const VehicleWeaponHudSample&);
void bindWeaponSelectionHud(SpawnMenuView&,bool visible,int highlighted,int active,
    const std::vector<std::string>& authoredIcons);
struct ScopeHudView {
    bool showCrossHair=false,showPeriscope=false,sniperSight=false;
    int scopeIndex=0;
    std::string scopeIcon,sightIcon;
    std::vector<std::string> textures() const;
};
void bindScopeHud(SpawnMenuView&,const ScopeHudView&);
struct HudView {
    bool alive=false,occupied=false,spawnMenu=false,spawnPanelReady=true;
    int team=2,kit=1;
    unsigned pose=0;
    float soldierHitPoints=0,soldierMaxHitPoints=0;
    float vehicleHitPoints=0,vehicleMaxHitPoints=0,vehicleCriticalDamage=0;
    std::string vehicleIcon;
    VehicleHudDefinition vehicle;
    std::vector<VehicleWeaponHudSample> weapons;
    std::vector<VehicleHudSeat> seats;
    bool vehiclePlayersVisible=false;
    bool hasSoldierWeapon=false;
    SoldierAmmoHudDefinition soldierWeapon;
    VehicleWeaponHudSample soldierAmmo;
    bool selectingWeapon=false;
    int highlightedWeapon=1,activeWeapon=2;
    std::vector<std::string> weaponIcons;
    ScopeHudView scope;
    RecoveryHudView recovery;
    bool nearHealing=false,nearAmmunition=false,nearRepair=false;
    bool nearCapturableFlag=false;
    int carriedFlagTeam=0; // Online CTF: the team whose flag the local player carries (0.20.0)
    VehicleTurretHud turret;
    MountedCrosshairDefinition crosshair;
    std::optional<float> crosshairDeviation;
    int crosshairCameraMode=-1;
    // Actual held Kit metadata after pickup; spawn selection is independent.
    const MenuKit* heldKit=nullptr;
};
// Original Vehicle::update/setAmmo/updateVehicleOccupiedStatus bindings.
// Weapon samples retain collection order; seats are ordered by PCO map key.
void bindVehicleHud(SpawnMenuView&,const VehicleHudDefinition&,
    const std::vector<VehicleWeaponHudSample>&,std::vector<VehicleHudSeat>);
// Exact currently occupied PCO records and authored positions; no roster or
// vehicle-name inference. Name provider supplies the presentation encoding.
std::vector<VehicleHudSeat> vehicleHudSeatSnapshot(const JeepLiveWorld&,
    const std::function<std::string(int playerId)>& playerName);
class HudProfile {
    SpawnMenuProfile health_,selection_,scope_,recovery_,supply_,flag_,turret_,crew_;
public:
    void updateCrew(VehicleHudCrewState&,float seconds,bool vehicleHudShown) const;
    static HudProfile fromMenu(const Bytes&);
    static HudProfile load(Vfs&);
    SpawnMenuFrame paintScope(const ScopeHudView&) const;
    SpawnMenuFrame paint(const HudView&,const KitMenuProfile&,bool includeScope=true,float edgeGutter=0) const;
    std::vector<std::string> textures() const;
    std::vector<std::string> fonts() const;
};
}
