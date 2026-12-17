// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_dynamics.hpp"
#include "vehicle_physics.hpp"
#include "materials.hpp"
#include "terrain.hpp"
#include "vehicle_static_contacts.hpp"
#include "vehicle_turret.hpp"
#include "ship_vehicle_engine.hpp"
#include "aircraft_controls.hpp"
namespace bf {
// Recovered car assemblies with independently owned car/water engines and spring/response
// counts and selected-PCO physics partitions. The historical
// class name is retained for API compatibility; admission uses components.
// The live controller supplies ownership, input,
// world/player phase boundaries and collision partners. Shared VehicleDynamics
// owns terrain/water notifications, Armor and destruction state.
class WillyGroundPhysics : public VehicleDynamics {
    // The authored graph is immutable. Resolve ownership once, rather than
    // rebuilding its index for every engine audio/state query.
    const size_t engineNode_;
    std::map<size_t,CarEngine> carEngines;
    std::map<size_t,ShipVehicleEngine> waterEngines;
    std::map<size_t,AircraftEngine> airEngines;
    std::map<size_t,PassiveVehicleWing> wings;
    std::map<size_t,PassiveVehicleFloater> floaters;
    std::map<size_t,float> floaterWater; // the water each last had, on a moving sea (0.24.0)
    std::map<size_t,float> wingInputs;
public:
    static bool hasCarEngine(const VehicleModel&);
    size_t engineNode() const;
    // Compatibility view of the first authored car Engine. Routing and audio
    // use the actual node, never this representative for sibling engines.
    CarEngine& engine;
    CarEngine* componentEngine(size_t node);
    PassiveVehicleFloater* componentFloater(size_t node) override {
        auto found=floaters.find(node);return found==floaters.end()?nullptr:&found->second;
    }
    void clearEngineInput(size_t node);
    void criticalMessage(size_t armorIndex);
    std::unique_ptr<VehicleStaticContacts> scenery;
    WillyGroundPhysics(const VehicleModel&,const std::map<std::string,Mesh>&,const Terrain&,const ContactMaterials&);
    void step();
    // Caller supplies the already occupied-driver state. This does not stand
    // in for entering a seat, soldier attachment or original input sampling.
    void stepOccupied(float throttle,float yaw);
    void attachFixedScenery(const Scene&);
    void input(bool driver,float throttle,float yaw) override;
    void input(bool driver,const VehicleTurretInput&);
    void updateStationNode(size_t node,bool driver,float throttle,float yaw);
    void updateStationNode(size_t node,bool driver,const VehicleTurretInput&);
    void controlRotations(std::optional<size_t> owner,const VehicleTurretInput&);
    void inputStationRotations(size_t owner,const VehicleTurretInput&);
    void leaveStationRotation(size_t node);
    std::optional<float> rotationSoundModifier(size_t node) const override;
    void integrate(bool driver) override;
    void integratePlayer(size_t owner) override;
    void integrateWorldRemainder(size_t owner) override;
    void gatherWorldRemainder(size_t owner) override;
    void solveWorldRemainder(size_t owner) override;
    void gatherWorld() override;
    void solveWorld() override;
    void collidePlayer() override;
    void collidePlayerOwner(size_t owner) override;
    void finishFrame() override;
    bool braking() const override;
    VehicleEngineState engineState(size_t node) const override;
private:
    const Terrain& terrain;
    const ContactMaterials& materials;
    std::map<size_t,ResettingVehicleAxis> steering;
    std::map<size_t,VehicleTurret> stationRotations;
    std::optional<size_t> rotationalOwner;
    void integrateNode(size_t);
    void gather(size_t);
    void solve(size_t);
    CarEngine* wheelEngine(size_t);
};
}
