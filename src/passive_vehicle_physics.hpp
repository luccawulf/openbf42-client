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
    std::optional<ce::VehicleSoundSample> importedAircraftSound() const;
    void configureImportedFighter(const VehicleModels::ImportedFighterRig&);
    void configureImportedTruck(const std::array<std::string,4>& wheelNames,const ce::WheelSettings&);
    std::optional<ce::VehicleSoundSample> importedWheelSound() const;
    void configureImportedHelicopter(const VehicleModels::ImportedHelicopterRig&);
    std::optional<ce::VehicleSoundSample> importedHelicopterSound() const;
    V3 importedBombAngularInput() const;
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
    bool aircraft() const{return importedHelicopter||importedFighter||!aircraftEngines.empty()||(!rocketEngines.empty()&&graph.model.nodes.front().type=="playercontrolobject");}
    // A local mod may replace propeller thrust for a particular vehicle while
    // retaining the installed engine sounds, model animation, wheels and armor.
    using PropellerStep=std::function<std::optional<std::vector<PassiveVehicleForce>>(
        const PassiveVehiclePhysics&,const VehicleTurretInput&,bool,float,float)>;
    using PropellerFactory=std::function<PropellerStep(const VehicleModel&,VehicleEngineVisuals&)>;
    void setPropellerFactory(const PropellerFactory& factory){
        for(auto& visual:engineVisuals.engines)visual.modDriven=false;
        propellerStep=(factory&&!aircraftEngines.empty())?factory(graph.model,engineVisuals):PropellerStep{};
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
    friend bool handleVehicleEquipmentControlMessage(VehicleCollisionGraph&,VehicleDynamics*,size_t,
        int,const std::function<void(ObjectNode&)>&);
    const Terrain& terrain;
    const ContactMaterials& materials;
    struct ImportedFighter;
    std::shared_ptr<ImportedFighter> importedFighter;
    void stepImportedFighter(float seconds);
    struct ImportedHelicopter;
    std::shared_ptr<ImportedHelicopter> importedHelicopter;
    void stepImportedHelicopter(float seconds);
    struct ImportedTruck;
    std::shared_ptr<ImportedTruck> importedTruck;
    void stepImportedTruck(float seconds);
    std::map<size_t,PassiveVehicleWing> wings;
    std::map<size_t,PassiveVehicleFloater> floaters;
    std::map<size_t,ShipVehicleEngine> shipEngines;
    // Autonomous projectile engines must not make their root a player ship.
    std::map<size_t,ShipVehicleEngine> torpedoEngines;
    std::map<size_t,float> shipWingInputs;
    std::map<size_t,CarEngine> groundEngines;
    std::map<size_t,TrackedVehicleEngine> trackedEngines;
    std::map<size_t,AircraftEngine> aircraftEngines;
    std::map<size_t,AircraftEngine> rocketEngines;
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
