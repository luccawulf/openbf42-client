// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_graph.hpp"
#include "vehicle_physics.hpp"
#include "materials.hpp"
#include "object_routing.hpp"
#include "soldier_object.hpp"
#include "projectile_contacts.hpp"
namespace bf {
struct ObjectWorldGridParameters;
// Vehicle contacts against the viewer's scenery projection, including
// collision notifications and the original obstacle response veto. Destructible
// scenery construction is separate. Scene storage must outlive this adapter.
class VehicleStaticContacts {
    friend class AiInfantryEncounterSight;
    struct Shape {
        ObjectNode object;
        std::unique_ptr<MeshCollisionBinding> binding;
        CollisionGeometryCache cache;
        GridObject grid;
        GridUpdateEntry entry;
        float radius;
        bool obstacle=false;uint64_t objectId=0;
        uint32_t collisionGroups=0;
        const Instance* sceneInstance=nullptr;
        V3 scale={1,1,1};uint64_t poseRevision=0;
        bool tree=false;
    };
    std::vector<std::unique_ptr<Shape>> shapes;
    std::vector<Shape*> movingShapes;
    void synchronizeScene();
    std::map<std::string,uint32_t> selections;
    BinSphereGrid binary,otherBinary;
    QuadSphereGrid quad,otherQuad;
    GridUpdateSchedule schedule{false};
    ObjectGridRouting routing;
    CandidateScratch candidates;
    CandidateReuse reuse{candidates,true};
    uint32_t stamp=0;
    uint32_t nextGridId=1;
public:
    size_t notifications=0,contacts=0,obstacleMessages=0;
    std::function<void(uint64_t,M4)> obstacleSound;
    VehicleStaticContacts(const Scene&,float worldSize);
    VehicleStaticContacts(const Scene&,const ObjectWorldGridParameters&);
    static ObjectWorldGridParameters projectedGrid(float worldSize);
    // Stable world roots for dynamically created, immobile authored meshes.
    // Mesh data must outlive the registered root. Changes become spatially
    // visible in the existing grid phase; removal also clears queued refreshes.
    ObjectNode& addMeshRoot(uint64_t identity,const std::string& mesh,const Mesh&,V3 scale,
        uint32_t flags,uint32_t templateClass);
    void removeMeshRoot(ObjectNode&);
    const BinSphereNode* collisionBinaryRoot() const{return binary.root();}
    QuadSphereGrid& collisionQuadGrid(){return quad;}
    void beginFrame();
    void beginVehicle(){reuse.reset();}
    GridResults nearbyMeshes(V3 center,float radius);
    bool intersectsLine(V3 start,V3 end);
    bool explosionBlocked(V3 start,V3 direction);
    void pointSegmentQuad(V3 start,V3 direction,GridSegmentResults&);
    void pointSegmentBinary(V3 start,V3 direction,GridSegmentResults&);
    bool considerPointCandidate(GridObject&,const PointProjectileFrame&,ObjectNode& source,uint32_t groups,PointProjectileContacts&);
    void gather(VehicleCollisionGraph&,size_t,const VehicleRootPhysics&,VehicleResponse&,VehicleResponse& root,
        const ContactMaterials&,float dt,
        const std::function<bool(const ObjectContact&,uint64_t)>& notify={},uint32_t extraGroups=0);
};
}
