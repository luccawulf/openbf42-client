// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include "tree_sway_inputs.hpp"
#include "ai_startup.hpp"
#include "ai_cover_runtime.hpp"
#include "console_arguments.hpp"
namespace bf {
enum class SceneryGeometryClass {StandardMesh,AnimatedMesh,SkeletonCollisionMesh,TreeMesh,PatchTerrain};
struct SceneryPatchTerrainTemplate {
    std::string materialMap="materialmap",texBaseName="bf",detailTexName="detailmap.tga";
    int32_t materialSize=256,texOffsetX=4,texOffsetY=4,targetTriCount=5000;
    float worldSize=4096,yScale=.6f,waterLevel=70,seaFloorLevel=5,detailTexScale=.5f;
};
struct SoldierGeometry151;
// Ordered declaration state. Raw file/name spelling is preserved; name lookup
// and complete class-name comparison are case-insensitive. This is not the
// renderer or the global geometry loader.
struct SceneryGeometryTemplate {
    std::string name,file;
    // AnimatedMesh uses the same serialized .sm geometry, then the authored
    // skin at each original loadLod boundary until a skin load succeeds.
    // Neither file nor skin assignment initiates resource loading.
    SceneryGeometryClass geometryClass=SceneryGeometryClass::StandardMesh;
    std::string skin;
    AiStartupSource source;
    std::map<std::string,AiStartupSource> propertySources;
    simd::float3 scale={1,1,1};
    // Admitted authored setter state; absent means the declaration did not
    // override this field. Renderer defaults/LOD selection are separate.
    std::map<unsigned,float> authoredLodDistances;
    std::optional<float> authoredTextureFadeMaxDistance;
    std::optional<float> authoredTextureFadeInverseSquared;
    bool billboard=false;
    TreeSwaySettings treeSway;
    std::optional<float> billboardDistance;
    bool used=false;
    std::shared_ptr<SceneryPatchTerrainTemplate> patchTerrain;
    simd::float3 treeColor={1,1,1};
};
class SceneryGeometryRegistry {
    mutable std::map<std::string,std::shared_ptr<SceneryGeometryTemplate>> templates_;
    mutable std::shared_ptr<SceneryGeometryTemplate> active_;
    // Native admission boundary, not an original engine field. After an
    // unsupported create/active branch, setters cannot mutate a previous object.
    mutable bool unadmittedSelection_=false;
    OriginalConsoleBoolArgument treeBillboardArgument_,treeSwayArgument_;
public:
    // Lazy class:file creation reads the original console's current source.
    std::function<AiStartupSource()> workingSource;
    std::function<float()> treeRandom;
    std::function<void(const std::shared_ptr<const SceneryGeometryTemplate>&)> changedTreeBillboard;
    AiStartupCommandResult dispatch(const AiStartupCommand&);
    std::shared_ptr<const SceneryGeometryTemplate> find(const std::string&) const;
    std::shared_ptr<const SceneryGeometryTemplate> active() const;
    size_t size()const{return templates_.size();}
};
// Original StandardMesh instance bounds/scale state only. Construction receives
// actual loaded template bounds. GeometryTemplate.scale is copied before the
// original same-scale setter call; it is not multiplied into bounds afresh.
// Object.geometry.scale must invoke setScale at its separately established phase.
class SkinnedMesh;
class StandardMeshInstance {
    std::shared_ptr<const SceneryGeometryTemplate> declaration_;
    GeometryBounds bounds_;
    simd::float3 scale_;
    float radius_=0,largestScale_=0;
    bool scaled_=false;
    inline static const simd::float4x4 identityTransformation_=matrix_identity_float4x4;
    const simd::float4x4* transformation_=&identityTransformation_;
    simd::float4x4 scaledTransformation_=matrix_identity_float4x4;
public:
    StandardMeshInstance(std::shared_ptr<const SceneryGeometryTemplate>,GeometryBounds);
    StandardMeshInstance(const StandardMeshInstance&)=delete;
    StandardMeshInstance& operator=(const StandardMeshInstance&)=delete;
    GeometryBinding geometry;
    std::weak_ptr<const SkeletalPose> boundSkeleton;
    std::shared_ptr<SkinnedMesh> skinnedMesh;
    bool hasChildBonePose=false;
    bool hasSampledAnimationPose=false;
    simd::float2 animatedTextureOffset={0,0};
    std::shared_ptr<SoldierGeometry151> soldierCollision;
    struct CollisionSource {std::vector<CollisionMeshData> lods;uint32_t selected=0;};
    void bindStandardCollision(std::shared_ptr<CollisionSource>);
    struct TreeInstance {
        std::array<uint8_t,3> color{255,255,255};
        GeometryBounds billboardBounds;
        simd::float3 swayPhasesAndSpeed;
        std::shared_ptr<CollisionSource> source;
        std::shared_ptr<MeshCollisionBinding> collision;
    };
    std::optional<TreeInstance> tree;
private:
    std::shared_ptr<CollisionSource> collisionSource_;
    std::unique_ptr<MeshCollisionBinding> standardCollision_;
public:
    AiGeometryOperations aiOperations() const;
    void setScale(simd::float3);
    void setTransformation(const simd::float4x4&);
    const simd::float4x4& sourceTransformation()const{return *transformation_;}
    const simd::float4x4& transformation()const{return scaled_?scaledTransformation_:*transformation_;}
    const GeometryBounds& localBounds()const{return bounds_;}
    simd::float3 scale()const{return scale_;}
    float radius()const{return radius_;}
    float largestScale()const{return largestScale_;}
    bool isScaled()const{return scaled_;}
    const SceneryGeometryTemplate& declaration()const{return *declaration_;}
    const std::shared_ptr<const SceneryGeometryTemplate>& sharedDeclaration()const{return declaration_;}
};
}
