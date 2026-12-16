// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_physics.hpp"
#include "object_identity_registry.hpp"
#include <memory>
namespace bf {
class PassiveVehiclePhysics;
class VehicleDynamics;
class VehicleStaticContacts;
class SoldierVehicleContacts;
class Terrain;
class ContactMaterials;
class ArmorState;
// Emitter's ordinary-object branch. These are independent SimpleObject roots,
// not Particle templates: no randomized Particle lifetime/size/gravity clocks.
struct EmittedObjectDefinition {
    std::string name,mesh;
    V3 scale={1,1,1};
    VehicleRootPhysics::Parameters physics;
    float lifetime=10,fadeStart=8;
    bool fade=true;
    // All authored nodes are retained. Only collision assemblies need to own
    // the original mesh data after the effect catalogue has been loaded.
    bool collision=false;
    VehicleModel model;
    std::map<std::string,Mesh> meshes;
    static EmittedObjectDefinition load(const VehicleModel&,const Mesh&);
    static EmittedObjectDefinition load(const VehicleModel&,const std::map<std::string,Mesh>&);
};
struct EmittedObjectVisual {std::string mesh;M4 world;V3 scale;uint8_t alpha;};
struct EmittedObjectMotion {M4 world;V3 linear,angular;};
class EmittedObjectWorld {
    struct Object {
        const EmittedObjectDefinition* definition;
        M4 world;
        VehicleRootPhysics body;
        float remaining;
        uint8_t alpha=255;
        bool deathObserved=false,removed=false;
        VehicleModel model;
        std::unique_ptr<PassiveVehiclePhysics> collisionBody;
        std::unique_ptr<ArmorState> independentArmor;
        ObjectIdentityRegistry* registry=nullptr;
        ObjectIdentityEntry rootIdentity;
        ~Object();
        EmittedObjectMotion motion() const;
    };
    std::map<uint64_t,std::unique_ptr<Object>> objects;
    uint64_t nextId=1;
    const Terrain* terrain=nullptr;
    const ContactMaterials* materials=nullptr;
    VehicleStaticContacts* scenery=nullptr;
    SoldierVehicleContacts* vehicles=nullptr;
    ObjectIdentityRegistry* identities=nullptr;
    void remove(Object&);
public:
    EmittedObjectWorld();
    ~EmittedObjectWorld();
    // Configure before spawning. Disconnect clears registrations before the
    // owning world releases its terrain/cullers; scenes may outlive that world.
    void configureWorld(const Terrain&,const ContactMaterials&,VehicleStaticContacts* =nullptr,SoldierVehicleContacts* =nullptr);
    // The client may construct its shared object manager after the scene.
    void bindIdentities(ObjectIdentityRegistry*);
    void disconnectWorld();
    // Definitions remain owned by ParticleScene's retained shared catalogue.
    uint64_t spawn(const EmittedObjectDefinition&,M4,V3 positionalSpeed,V3 rotationalSpeed);
    std::optional<EmittedObjectMotion> findMotion(uint64_t) const;
    bool contains(uint64_t id)const{return objects.count(id)!=0;}
    void updateNormal(float seconds);
    // PhysicsNodeManager mobile list is newest first, after all normal updates.
    void integrate(float seconds,float gravity,V3 wind={0,0,0});
    // Standalone provider phases. Live clients merge responseBodies with
    // other roots in the shared manager's actual registration order.
    std::vector<VehicleDynamics*> responseBodies() const;
    void gatherWorld();
    void solveWorld();
    void finishFrame();
    std::vector<EmittedObjectVisual> visuals() const;
    void clear();
    size_t size()const{return objects.size();}
};
}
