// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ce_vehicle_sound_state.hpp"
#include "vehicle_dynamics.hpp"
#include "passive_vehicle_forces.hpp"
#include "aircraft_controls.hpp"
#include "vehicle_turret.hpp"
#include "tracked_vehicle_engine.hpp"
#include "ship_vehicle_engine.hpp"
#include "vehicle_control_messages.hpp"
namespace bf {
// Original body, suspension, wing and flotation phases for assemblies;
// occupied providers share recovered aircraft and tracked-engine components.
// Vehicle weapons, visual animation and passenger ownership remain separate.
class PassiveVehiclePhysics : public VehicleDynamics {
public:
    PassiveVehiclePhysics(const VehicleModel&,const std::map<std::string,Mesh>&,const Terrain&,const ContactMaterials&);
    std::function<void(unsigned)> eagleHullImpactSound;
    std::optional<float> eagleWaterDamageDepth;
    bool sankInEagleWater()const{return importedSank;}

    std::optional<ce::VehicleSoundSample> importedAircraftSound() const;
    bool collision(size_t,const ObjectContact&,uint64_t other,const ArmorParameters* attacker=nullptr,CollisionDamageSource source={},bool ownFace=false) override;
    void configureImportedFighter(const VehicleModels::ImportedFighterRig&,const ce::CampaignRoute* route=nullptr);
    void configureImportedTruck(const std::vector<std::string>& wheelNames,const ce::WheelSettings&,const ce::CampaignRoute* route=nullptr);
    std::optional<ce::VehicleSoundSample> importedWheelSound() const;
    void recoilImportedCannon(V3 direction);
    void configureImportedHelicopter(const VehicleModels::ImportedHelicopterRig&);
    void configureImportedAirship(const ce::CampaignRoute*);
    std::optional<ce::VehicleSoundSample> importedHelicopterSound() const;
    V3 importedBombAngularInput() const;
    std::optional<float> importedFuel() const;
    bool addImportedFuel(float amount);
    void input(bool,float,float) override;
    void integrate(bool) override;
    void integratePlayer(size_t owner) override;
    void gatherWorld() override;
    void solveWorld() override;
    void integrateWorldRemainder(size_t owner) override;
    void gatherWorldRemainder(size_t owner) override;
    void solveWorldRemainder(size_t owner) override;
    void collidePlayer() override;
    void collidePlayerOwner(size_t owner) override;
    void finishFrame() override;
    bool braking() const override;
    VehicleEngineState engineState(size_t node) const override;
    PassiveVehicleFloater* componentFloater(size_t node) override {
        auto found=floaters.find(node);return found==floaters.end()?nullptr:&found->second;
    }
    std::optional<float> rotationSoundModifier(size_t node) const override;
    VehicleTrackEngineState trackEngineState(size_t node) const override;
    void criticalMessage(size_t armorIndex);
    // Only the selected root PCO drives engines in these occupied providers;
    // nested gunner physics traversal remains a separate integration step.
    bool aircraft() const{return importedAirship||importedHelicopter||importedFighter||!aircraftEngines.empty()||(!rocketEngines.empty()&&graph.model.nodes.front().type=="playercontrolobject");}
    // A local mod may replace propeller thrust for a particular vehicle while
    // retaining the installed engine sounds, model animation, wheels and armor.
    using PropellerStep=std::function<std::optional<std::vector<PassiveVehicleForce>>(
        const PassiveVehiclePhysics&,const VehicleTurretInput&,bool,float,float)>;
    struct PilotSystems {
        bool ejectionSeat=false;
        float warningHeight=0,wreckDescent=0,wreckTurnRate=0;
        std::string exhaustEffect;
        std::optional<size_t> cruiseEngine;
    } pilotSystems;
    std::function<bool()> wreckStartsAirborne;
    bool retainingAirborneWreck() const override{return wreckPhase==WreckPhase::Flying;}
    bool hoverMode=false;
    uint64_t hoverGeneration=0;
    void toggleHoverMode(){if(pilotSystems.cruiseEngine){hoverMode=!hoverMode;++hoverGeneration;}}
    using PropellerFactory=std::function<PropellerStep(PassiveVehiclePhysics&)>;
    void setPropellerFactory(const PropellerFactory& factory){
        for(auto& visual:engineVisuals.engines)visual.modDriven=false;
        pilotSystems={};hoverMode=false;
        propellerStep=(factory&&!aircraftEngines.empty())?factory(*this):PropellerStep{};
    }
    // Empty result means the model has fixed gear. A local pilot override
    // drives the same articulated gear components until the pilot leaves.
    std::optional<bool> toggleManualLandingGear();
    void releaseManualLandingGear(){manualGearRetract.reset();}
    bool gearStowed(size_t node)const{
        auto gear=landingGear.find(node);return gear!=landingGear.end()&&gear->second.retract;
    }
    bool tracked() const{return !trackedEngines.empty();}
    bool ship() const{return !shipEngines.empty();}
    void aircraftInput(bool occupied,float throttle,float yaw,float pitch,float roll);
    void trackedInput(bool occupied,const VehicleTurretInput&);
    void shipInput(bool occupied,const VehicleTurretInput&);
    // Explicit server player subtree and ordinary object-manager remainder share this provider.
    void updateStationNode(size_t node,bool driver,const VehicleTurretInput&);
    void inputStationRotations(size_t,const VehicleTurretInput&);
    void controlRotations(std::optional<size_t> owner,const VehicleTurretInput&);
    // Control ownership is a PCO property, independent of an Engine child.
    // An unpowered mobile PCO still uses ordinary root physics and authored
    // RotationalBundle/camera/weapon input (PCO::handlePlayerInput0x1581bc).
    bool engineLessPlayerObject() const {
        return graph.model.nodes.front().type=="playercontrolobject"&&groundEngines.empty()&&
            trackedEngines.empty()&&aircraftEngines.empty()&&rocketEngines.empty()&&
            shipEngines.empty()&&torpedoEngines.empty();
    }
    bool stationary() const{return !graph.nodes.front()->mobile;}
    bool pointRoot() const {const auto& p=graph.model.nodes.front().properties;auto i=p.find("haspointphysics");return !stationary()&&i!=p.end()&&graph.model.nodes.front().scalar("haspointphysics")!=0;}
    float aircraftRPM() const;
    float aircraftThrottle() const;
private:
    // The original calls the root once for each terrain pass and object pair.
    std::vector<uint64_t> importedSolidContacts;
    bool importedSolidDamage=false,importedControllerActive=false,importedSank=false;
    void checkImportedWater(V3 rootPosition,bool active);
    V3 importedAngularPerTick{};
    int importedImpactDamage(float speedSquared) const;
    void importedTerrainImpact(float speedSquared,V3 point,V3 velocity,V3 angular);
    friend bool handleVehicleEquipmentControlMessage(VehicleCollisionGraph&,VehicleDynamics*,size_t,
        int,const std::function<void(ObjectNode&)>&);
    const Terrain& terrain;
    const ContactMaterials& materials;
    struct ImportedFighter;
    std::shared_ptr<ImportedFighter> importedFighter;
    void stepImportedFighter(float seconds);
    struct ImportedHelicopter;
    struct ImportedAirship;
    std::shared_ptr<ImportedAirship> importedAirship;
    void stepImportedAirship(float seconds);
    std::shared_ptr<ImportedHelicopter> importedHelicopter;
    void stepImportedHelicopter(float seconds);
    struct ImportedTruck;
    std::shared_ptr<ImportedTruck> importedTruck;
    float* importedFuelStore() const;
    void stepImportedTruck(float seconds);
    std::map<size_t,PassiveVehicleWing> wings;
    std::map<size_t,PassiveVehicleFloater> floaters;
    // A moving sea (0.24.0): the water each floater last had, and this hull's share of the swell.
    std::map<size_t,float> floaterWater;float swellShare=-1;
    float waterFor(V3 point);
    std::map<size_t,ShipVehicleEngine> shipEngines;
    // Autonomous projectile engines must not make their root a player ship.
    std::map<size_t,ShipVehicleEngine> torpedoEngines;
    std::map<size_t,float> shipWingInputs;
    std::map<size_t,CarEngine> groundEngines;
    std::map<size_t,TrackedVehicleEngine> trackedEngines;
    std::map<size_t,AircraftEngine> aircraftEngines;
    std::map<size_t,AircraftEngine> rocketEngines;
    enum class WreckPhase {Ready,Flying,Impacted};
    WreckPhase wreckPhase=WreckPhase::Ready;
    size_t wreckContacts=0;
    float wreckSpeed=0,wreckRoll=0;
    bool glideDamagedRoot(float seconds);
    PropellerStep propellerStep;
    VehicleTurretInput sampledPropellerInput{};
    std::map<size_t,AircraftLandingGear> landingGear;
    std::optional<bool> manualGearRetract;
    std::map<size_t,AircraftRotation> aircraftRotations;
    std::map<size_t,VehicleTurret> turrets;
    std::optional<size_t> rotationalOwner;
    void updateInput(bool occupied,const AircraftInput&,const VehicleTurretInput& trackedInput={});
    void updateInputNode(size_t,bool occupied,const AircraftInput&,const VehicleTurretInput&);
    CarEngine* wheelEngine(size_t);
    TrackedVehicleEngine* trackedWheelEngine(size_t);
    void solve(size_t);
    void integrateNode(size_t);
};
}
