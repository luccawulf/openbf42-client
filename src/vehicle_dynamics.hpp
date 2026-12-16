// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_graph.hpp"
#include "vehicle_physics.hpp"
#include "vehicle_damage.hpp"
#include "vehicle_static_contacts.hpp"
#include "soldier_object.hpp"
#include "terrain.hpp"
#include "vehicle_engine_visuals.hpp"
#include "vehicle_seat.hpp"
#include "submarine_systems.hpp"
#include "spring_effects140.hpp"
namespace bf {
struct PassiveVehicleFloater;
struct VehicleEngineState {bool running=false;float rpm=0;};
struct VehicleTrackEngineState {float differentialRPM=0,ratio=0;};
// Shared original body/response state. Specialized providers supply their own
// force and input phases; the collision dispatcher never freezes a mobile body.
class VehicleDynamics {
public:
    VehicleCollisionGraph graph;
    VehicleEngineVisuals engineVisuals;
    VehicleRootPhysics body;
    VehicleRootPhysics::Parameters parameters;
    std::map<size_t,VehicleSpring> springs;
    std::map<size_t,SpringEffectContacts> springEffectContacts;
    std::function<void(size_t,int,int,bool)> springEffectTransition;
    void updateSpringEffects(size_t node){
        auto found=springEffectContacts.find(node);
        if(found!=springEffectContacts.end()&&springEffectTransition)
            found->second.update([&](int previous,int material,bool absent){springEffectTransition(node,previous,material,absent);});
    }
    std::map<size_t,VehicleResponse> responses;
    std::map<size_t,ArmorState> armor;
    // One original Camera component per graph object, shared by local/hosted
    // occupants and the ordinary remainder; construction is not entry-driven.
    std::map<size_t,VehicleSeatCamera> cameraStates;
    // init PCO ID map, before soldiers and carried vehicles attach to the graph.
    std::vector<std::pair<int,size_t>> controlObjectIds;
    size_t contactCount=0,collisionNotifications=0;
    uint32_t frames=0;
    VehicleStaticContacts* sharedScenery=nullptr;
    std::function<void(size_t,float)> soldierContacts;
    std::function<void(const ObjectContact&)> collisionSound;
    std::function<void(size_t)> destruction;
    std::function<void(size_t)> criticalDamage;
    std::function<void(size_t)> armorExpired;
    // Projectile objects override SimpleObject's Armor notification before
    // normal contact response. Ordinary vehicles leave this empty.
    std::function<bool(size_t,const ObjectContact&,uint64_t)> collisionOverride;
    uint32_t collisionGroups=0;
    VehicleDynamics(const VehicleModel&,const std::map<std::string,Mesh>&,const Terrain&);
    virtual ~VehicleDynamics()=default;
    virtual void input(bool,float,float)=0;
    // Optional hosted mod contribution, sampled at the ordinary root integrator.
    std::function<void(VehicleDynamics&,float)> beforeRootStep;
    // A complete external terrain solver owns ground support; ordinary object
    // contacts, collision notifications, armor and seat attachment still run.
    bool handlesOwnTerrainContacts=false;
    // ForceChangeVehicle uses a vertical offset for occupied, active CE bodies.
    void configureEagleMobileExit(){eagleMobileExit=true;}
    std::optional<M4> eagleExitPose(size_t owner) const;
    void integrateRoot(float seconds);
    virtual void integrate(bool)=0;
    virtual void integratePlayer(size_t owner){
        if(owner==0)integrate(true);
        else demand(graph.playerPhysicsOrder(owner).empty(),"Provider lacks selected nested player physics");
    }
    virtual void gatherWorld()=0;
    virtual void solveWorld()=0;
    // World managers retain nested PCO nodes when an owner is handled by the
    // player path. Providers with such nodes override these disjoint remainders.
    virtual void integrateWorldRemainder(size_t owner){if(owner!=0){demand(graph.playerPhysicsOrder(owner).empty(),"Provider lacks nested physics partition");integrate(false);}}
    virtual void gatherWorldRemainder(size_t owner){if(owner!=0){demand(graph.playerCollisionOrder(owner).empty(),"Provider lacks nested collision partition");gatherWorld();}}
    virtual void solveWorldRemainder(size_t owner){if(owner!=0){demand(graph.playerCollisionOrder(owner).empty(),"Provider lacks nested collision partition");solveWorld();}}
    virtual void collidePlayer()=0;
    virtual void collidePlayerOwner(size_t owner){
        if(owner==0)collidePlayer();
        else demand(graph.playerCollisionOrder(owner).empty(),"Provider lacks selected nested player collision");
    }
    virtual void finishFrame()=0;
    // Component-indexed engine state for shared audio/presentation consumers.
    virtual bool retainingAirborneWreck() const{return false;}
    virtual bool braking() const{return false;}
    virtual VehicleEngineState engineState(size_t node) const=0;
    virtual std::optional<float> rotationSoundModifier(size_t) const{return {};}
    // AnimatedBundle visual update queries its immediate parent Engine with
    // the track's current relative X, independently of wheel-contact feedback.
    virtual VehicleTrackEngineState trackEngineState(size_t) const{return {};}
    virtual PassiveVehicleFloater* componentFloater(size_t){return nullptr;}
    const VehicleSubmarine* submarineState(size_t owner) const;
    float submarineDepth(size_t owner) const;
    float submarineWantedDepth(size_t owner) const;
    void submarineFrame(float seconds,bool server,
        const std::function<void(size_t,float)>& hullDamage,
        const std::function<void(size_t,float)>& attachedSoldierDamage,
        const std::function<void(float)>& unusedRootFrame={});
    bool allowSubmarineExit(size_t owner) const;
    void resetSubmarineFloaters(size_t owner);
    void configureDamage(const DamageMaterials* value){damageMaterials=value;}
    ArmorState* armorFor(size_t);
    const ArmorState* armorFor(size_t) const;
    bool inItemInventory=false; // Withdrawn from the world while its hand item holds this exact instance.
    bool removed() const;
    bool destroyed(size_t index=0) const;
    void updateArmor(float seconds);
    void updateArmorNode(size_t,float seconds);
    void sampleCameraNode(size_t,const VehicleTurretInput&,bool freeLook,bool use=false,bool action=false);
    void updateCameraNode(size_t,float seconds);
    virtual bool collision(size_t index,const ObjectContact&,uint64_t other,const ArmorParameters* attacker=nullptr,CollisionDamageSource source={},bool ownFace=false);
protected:
    const Terrain& damageTerrain;
    bool eagleMobileExit=false;
    struct ArmorContactState {bool collision=false,water=false;float lastHeight=-1;};
    std::map<size_t,ArmorContactState> armorContacts;
    const DamageMaterials* damageMaterials=nullptr;
    std::vector<int> nodeSleepiness;
    std::map<size_t,VehicleSubmarine> submarines;
    std::map<size_t,float> childImmersion;
    void gatherNode(size_t,int sleepiness,const Terrain&,const ContactMaterials&,VehicleStaticContacts* localScenery=nullptr);
    // Resolve optional differential after springCorrection has moved the node.
    void solveNode(size_t,const ContactMaterials&,CarEngine*,const std::function<float(float)>& differentialRPM={});

};
}
