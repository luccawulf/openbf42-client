// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_model.hpp"
#include "collision_geometry.hpp"
#include <memory>
#include <unordered_map>
namespace bf {
// A highest-detail projection for geometry/order verification, not the full
// ObjectTemplate runtime. It excludes omitted effects, alternate LODs and
// runtime construction/destruction. VehicleModel and mesh storage must outlive it.
// Node/binding identities and the model hierarchy are fixed after construction;
// poses, flags, selectors and collision caches remain mutable.
class VehicleCollisionGraph {
public:
    struct Node {
        ObjectNode object;
        ObjectLod lod;
        ResponseLink link;
        CollisionGeometryCache cache;
        std::unique_ptr<MeshCollisionBinding> binding;
        const Mesh* mesh=nullptr;
        bool mobile=false,hasResponse=false,dynamicResponse=false;
        // ResponsePhysics ctor0x39f50, checkVsTerrain0x3d508, getter0x7faee0.
        // Read only for dynamic response. The most recent real terrain pass owns these outputs.
        V3 terrainIntersectionPoint{};
        bool terrainIntersection=false;
        bool separatePhysicsUpdate=false; // Dynamic PhysicsNode+0x90.
        float trackTextureV=0;
        bool spawnPointActive=true; // BFSpawnPoint runtime+0x144; PCO entry/exit owns changes.
        std::optional<int> assignedUpdateFrequency; // BObject+d4 when assigned by disablePhysics.

    };
    const VehicleModel& model;
    const VehicleModelIndex modelIndex;
    std::map<std::string,uint32_t> selections;
    std::vector<std::unique_ptr<Node>> nodes;
    CollisionTraversalContext context;
    VehicleCollisionGraph(const VehicleModel&,const std::map<std::string,Mesh>&);
    ~VehicleCollisionGraph();
    std::optional<size_t> findIndex(const ObjectNode&) const;
    size_t index(const ObjectNode&) const;
    std::vector<ObjectNode*> responseObjects();
    // ResponseLink performs the recovered eligibility and sibling-first walk.
    std::vector<size_t> responseOrder();
    void visitWorldResponses(std::optional<size_t> controlledOwner,const std::function<void(size_t)>& visit);
    // Registered mobile nodes, for the unoccupied world-manager branch only.
    std::vector<size_t> worldPhysicsOrder() const;
    void visitWorldPhysics(std::optional<size_t> controlledOwner,const std::function<void(size_t)>& visit) const;
    // GameServer::disablePhysics(selected,false). Includes static children
    // for their update-frequency setter, but skips nested PCOs and soldiers.
    void assignControlledPhysics(size_t owner);
    void assignControlledPhysics(size_t owner,bool assigned);
    // PCO::init collects all descendant BFSpawnPoints, including nested PCOs.
    // When configured, enter disables them and both real/fake exits enable them.
    void setStationOccupied(size_t owner,bool occupied,bool exitPlayer=false);
    void setStationSonar(size_t owner,bool occupied);
    // Explicit occupied-player traversals. A nonmobile parent prunes its
    // entire physics subtree; the collision walk does not use that gate.
    // The normal false branch excludes nested PCO/soldier ownership.
    std::vector<size_t> playerPhysicsOrder(size_t owner=0,bool includeNestedPlayers=false);
    std::vector<size_t> playerCollisionOrder(size_t owner=0,bool includeNestedPlayers=false);
    const Mesh* resolvedMesh(size_t,uint32_t request=0);
    const Mesh* geometryMesh(size_t);
    std::optional<GeometryBounds> physicsBounds(size_t);
    const CollisionMeshData* vertices(size_t,uint32_t request=0);
    // A stable object's setGeometry changes bindings, not its identity or
    // children. The owner first updates the retained model node metadata.
    void refreshGeometry(size_t,const std::map<std::string,Mesh>&);
    void alignEquipmentSupport(const std::string& displayPart,const std::map<std::string,Mesh>&);
private:
    std::unique_ptr<Mesh> equipmentSupport;
    void bindGeometry(size_t,const std::map<std::string,Mesh>&);
    // Reverse bindings only. Never cache a resolver result or traversal order:
    // those depend on live flags, selector calls and shared collision LODs.
    std::vector<size_t> physicsRegistrations; // Mobile component identities in construction order.
    std::unordered_map<const ObjectNode*,size_t> objectIndices;
    std::unordered_map<const CollisionVertexInterface*,size_t> vertexIndices;
    std::unordered_map<const GeometryBinding*,size_t> geometryIndices;
};
}
