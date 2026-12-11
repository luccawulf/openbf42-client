// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vfs.hpp"
#include "collision_mesh.hpp"
#include "geometry_bounds.hpp"
#include "tree_sway_inputs.hpp"
#include "supply_depot_definition.hpp"
#include <simd/simd.h>
#include <map>
namespace bf {
struct Terrain;
using V3=simd::float3;using V2=simd::float2;using M4=simd::float4x4;
struct MeshVertex {V3 position,normal;V2 uv;V2 spriteOffset={0,0};V2 lightmapUv={0,0};};
struct MeshPart {
    std::string material,texture;std::vector<MeshVertex> vertices;std::vector<uint32_t> indices;
    // Authored StandardMesh/Default states. Existing scenery keeps its prior
    // defaults; vehicle RS loading fills these without a vehicle-name branch.
    bool transparent=false,twoSided=false,depthWrite=true,lighting=true,environmentMap=false;
    // TreeMesh group 1 is solid even when its texture contains zero alpha.
    // Other scenery retains the existing cutout path pending full RS recovery.
    // Typed StandardMesh material parameters, before fixed-function lighting.
    bool standardMaterial=false,lightingSpecular=false;
    simd::float3 materialDiffuse={1,1,1},materialSpecular={1,1,1};
    float materialSpecularPower=20;
    bool alphaTest=true;
    float alphaTestRef=.45f; // Tree preview default; StandardMesh RS retains its original reference.
    simd::float3 materialAmbient={0,0,0},selfIllum={0,0,0};
    // ShaderManager::load fallback for an absent subshader, not a substituted
    // texture. The renderer uses its authored DefaultShader solid color.
    bool defaultShader=false;
    // Battlefield Vietnam's opacity (0 to 1), the minimum a see-through part keeps where its texture is clear
    // (RefractorForge's RsShader notes). Read here; only the hidden case below acts on it so far.
    float opacity=1;
};
// A see-through, untextured part with opacity 0 shows nothing in the game (the user saw Hastings' bridge helper
// o_bigbridge01_xtra90 that way); OpenBFV 0.2.9 drew it lit, solid and white.
inline bool hiddenMaterialPart(const MeshPart& part){return part.transparent&&part.opacity<=0&&part.texture.empty();}
struct Triangle {V3 a,b,c;uint16_t material=0;};
struct Mesh {
    GeometryBounds bounds; // Serialized geometry bounds; no instance scale applied.
    std::vector<MeshPart> parts;
    std::vector<Triangle> collision; // LOD zero, used by the provisional viewer.
    std::vector<CollisionMeshData> collisionLods; // Serialized order, no LOD selection implied.
    size_t omittedInvalidUvTriangles=0; // Optional partial rendering projection only.
    bool objectLightmap=false; // Placements of this mesh may have baked light.
};
enum class NonfiniteMeshUv { Reject,PreserveOriginal };
Mesh decodeStandardMesh(const Bytes& bytes,bool omitInvalidUvTriangles=false,
                        NonfiniteMeshUv nonfiniteUv=NonfiniteMeshUv::Reject);
Mesh decodeTreeMesh(const Bytes& bytes);
struct Placement {
    std::string name;V3 position={0,0,0},rotation={0,0,0},scale={1,1,1};
    bool hasGeometryScale=false; // An explicit unit scale also replaces the mesh template's scale.
};
std::vector<Placement> parsePlacements(const std::string& text);
M4 transform(V3 position,V3 rotation,V3 scale={1,1,1});
M4 placementTransform(V3 position,V3 rotation,V3 scale={1,1,1});
struct BfvForestSettings {
    float viewDistance=0,closeDistPercentage=0,closeDistFade=0,closeDistLodFactor=0,patchSize=0;
};
struct BfvForestInstance {
    std::string farMesh;
    float radius=0;
    int patchX=0,patchZ=0;
};
struct Instance {
    std::string mesh;M4 matrix;std::string object={};bool ladder=false;
    // Original object-template identity/type survive the flattened render list.
    // IDs are local to this Scene; nested children have their own object ID.
    std::string type={};uint64_t objectId=0,rootId=0;
    float obstacleDamage=5; // ObstacleTemplate constructor, 0x153688.
    // Rendering/collision projection of a retained scenery object. A moving
    // instance is kept out of the renderer's immutable, world-space batches.
    size_t sceneObject=SIZE_MAX;
    V3 meshScale={1,1,1};
    bool moving=false;
    uint64_t poseRevision=0;
    uint32_t collisionGroups=0;
    V3 meshTemplateScale={1,1,1}; // Scale associated with the mesh's file bounds before placement.
    std::string geometry={}; // The geometry template, which names this placement's lightmap.
    std::optional<SceneTreeSway> treeSway;
    std::optional<BfvForestInstance> bfvForest;
};
struct Collider {V3 low,high;std::vector<Triangle> triangles;size_t sceneInstance=SIZE_MAX;};
struct SceneObject {
    std::string name,type,source;
    uint64_t objectId=0,rootId=0;
    int parent=-1;
    M4 relative=matrix_identity_float4x4,world=matrix_identity_float4x4;
    std::map<std::string,std::string> properties;
    std::vector<std::string> soundScripts;
    // These template setters have order-dependent bounds, so a final scalar
    // property map cannot represent the original AreaObject declaration.
    std::vector<std::pair<std::string,std::string>> areaCommands;
};
struct SupplyDepotPlacement {
    std::string name,source;
    SupplyDepotDefinition definition;
    M4 world=matrix_identity_float4x4;
    uint64_t objectId=0,rootId=0;
    bool ancestorHasArmor=false;
};
struct SceneAiHierarchy {
    std::string aiTemplate;
    std::vector<std::string> children; // all authored LODs, including invisible children
    std::string type;
};
using SceneAiHierarchies=std::map<std::string,SceneAiHierarchy>;
struct Scene {
    std::optional<BfvForestSettings> bfvForest;
    std::map<std::string,Mesh> meshes;
    std::vector<Instance> instances;
    std::vector<Collider> colliders;
    std::map<std::string,size_t> skipped;
    size_t placementCount=0;
    bool treeSwayEnabled=true; // Setup::loadWorld enables it before executing the world scripts.
    std::vector<SupplyDepotPlacement> supplies;
    SceneAiHierarchies aiHierarchy;
    std::map<std::string,uint32_t> lodSelectorClasses;
    std::map<std::string,std::string> authoredMeshFiles;
    std::vector<SceneObject> objects; // Parent-first order; geometryless nodes included.
    uint64_t poseSerial=0;
    std::vector<std::string> environmentSoundScripts; // Executed loads; last replaces earlier.
    std::vector<std::string> scriptDiagnostics;
    const M4& objectWorld(uint64_t objectId) const;
    // joinScript: a level mode script whose join branch also places objects (an
    // online client's Ctf.con creates the FlagPole bases, 0.20.1). Empty: none.
    static Scene load(Vfs& assets,const std::string& prefix,const Terrain* terrain=nullptr,const std::string& joinScript={});
    // Conservative upright capsule against static collision triangles; no full game physics.
    V3 moveCapsule(V3 feet,V3 delta,float radius=0.35f,float height=1.8f) const;
    bool canOccupy(V3 feet,float radius,float height) const;
    float floorAt(V3 feet,float fallback) const;
};
}
