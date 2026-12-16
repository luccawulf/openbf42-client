// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "soldier_preview.hpp"
#include "willy_ground_physics.hpp"
#include "explosion.hpp"
#include "soldier_ladder.hpp"
namespace bf {
// Live original collision geometry for the viewer's vehicle assemblies, with
// two-body response for live mobile providers and one-body immobile contacts.
// Sources outlive this adapter. Vehicle damage callbacks are supplied by those
// providers; soldier health and moving-platform attachment are separate paths.
class SoldierVehicleContacts {
    // Each private grid stores only its matching entry type, allocated at a
    // stable address until its handle is removed. Query results already have
    // the original traversal order and point directly to these entries.
    struct Target : GridObject {
        VehicleCollisionGraph* graph;
        VehicleDynamics* live;
        const VehicleRootPhysics* placedBody=nullptr;
        float mass;
        std::vector<size_t> order;
        std::vector<uint32_t> checked;
        std::vector<std::shared_ptr<SoldierLadderGeometry>> ladders;
        ~Target(){
            // A climbing soldier may retain the geometry after this graph is
            // removed. Invalidate before destroying its captured node owners.
            for(auto& ladder:ladders)if(ladder){ladder->valid=false;ladder->queryWorld={};ladder->queryAvailable={};}
        }
        QuadSphereGrid::Handle handle=nullptr;
        BinSphereGrid::Handle binaryHandle=nullptr;
        bool initialStatic=false;
    };
    const ContactMaterials& materials;
    std::vector<std::unique_ptr<Target>> targets;
    QuadSphereGrid vehicles,soldiers;
    BinSphereGrid initialStatic;
    bool optimizeInitialStatic=false;
    void addTarget(VehicleCollisionGraph&,VehicleDynamics*,bool initial,const VehicleRootPhysics* placed=nullptr);
    struct SoldierTarget : GridObject {
        SoldierPreview* preview=nullptr;
        ObjectNode* object=nullptr;
        QuadSphereGrid::Handle handle=nullptr;
        uint32_t checked=0;
        bool projectileOnly=false;
    };
    // Entries keep their grid identity when a life transfers from the local
    // carrier to retained ownership. Only the wrapper pointer is rebound.
    std::vector<std::unique_ptr<SoldierTarget>> soldierTargets;
    SoldierPreview* current=nullptr;
    bool sourceQueried=false;
    GridResults sourceVehicles,sourceSoldiers;
    uint32_t stamp=0;
    bool frameStarted=false;
    size_t vehicleContacts=0,vehicleChecks=0;
    void updateFrameGrids(SoldierPreview* primary,const std::vector<SoldierPreview*>& active);
    CollisionObjectState state(Target&,size_t);
    void pair(Target&,size_t,SoldierPreview&,bool vehicleSource,float dt);
    void vehiclePair(Target&,size_t,Target&,size_t,float dt);
public:
    explicit SoldierVehicleContacts(float worldSize,const ContactMaterials&);
    void add(VehicleCollisionGraph&,VehicleDynamics* live=nullptr);
    // Placement-only bodies have real velocities and sleep state. Reached
    // hull impact callbacks need the missing vehicle response/damage owner.
    void addPlaced(VehicleCollisionGraph&,const VehicleRootPhysics&);
    // Original pre-init, nonmobile roots use BinTreeCuller. Their live graph
    // flags/geometry remain independent of render visibility and team changes.
    void addInitialStatic(VehicleCollisionGraph&);
    void remove(VehicleCollisionGraph&); // Between response passes; never from a contact callback.
    // Optional admitted shared phase: complete actor membership, ordered by
    // explicitly supplied world object IDs. Default callers retain their order.
    void beginFrame(SoldierPreview&,const std::vector<SoldierPreview*>& retained={},
                    const std::vector<SoldierPreview*>* orderedCohort=nullptr);
    // Dedicated server. Root actors arrive in ObjectManager order. Mounted
    // actors retain identity for hull response-chain queries without a handle
    // in the independent soldier culler. An empty world still advances.
    void beginServerFrame(const std::vector<SoldierPreview*>& actors,
        const std::vector<SoldierPreview*>& projectileOnly={});
    // Call before releasing a retained native object, outside contact passes.
    void removeSoldier(SoldierPreview&);
    void beginVehicle(VehicleDynamics&);
    void gatherVehicle(VehicleDynamics&,size_t,float dt);
    std::optional<std::pair<VehicleDynamics*,size_t>> resolve(uint64_t objectIdentity) const;
    void pointSegmentQuad(V3 start,V3 direction,GridSegmentResults&,VerticalSegmentCells=VerticalSegmentCells::StartFootprint);
    void pointSegmentBinary(V3 start,V3 direction,GridSegmentResults&);
    bool considerPointCandidate(GridObject&,const PointProjectileFrame&,ObjectNode& source,ObjectNode* controlledObject,uint32_t groups,PointProjectileContacts&);
    void gatherSoldier(float dt);
    void gatherSoldier(SoldierPreview&,float dt);
    bool explosionBlocked(V3 start,V3 direction,ObjectNode& excludedRoot);
    bool intersectsLine(V3 start,V3 end,ObjectNode& excludedRoot);
    std::vector<SoldierPreview*> soldierRootsInSphere(V3 position,float radius);
    void explosionCandidates(const ExplosionParameters&,const std::function<void(VehicleDynamics&)>&);
    // Original root-only sphere order; visitor decides eligibility. No added
    // active/team/Armor filter or sorting. Stop after the first accepted root.
    bool anyRootCandidate(const CollisionCandidateRequest&,const std::function<bool(VehicleDynamics&)>&);
    size_t assemblies() const{return targets.size();}
    // The response manager appends at registration, independently of its
    // newest-first mobile integration list. Do not sort by template or ID.
    std::vector<VehicleDynamics*> registeredBodies() const;
    uint32_t frameStamp() const{return stamp;}
    size_t vehiclePairContacts() const{return vehicleContacts;}
    size_t vehiclePairChecks() const{return vehicleChecks;}
};
}
