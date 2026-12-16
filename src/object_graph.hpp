// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "collision_transform.hpp"
#include <functional>
namespace bf {
struct ResponseLink;
struct ObjectLod;
struct GeometryBinding;
struct GeometryComponentBinding;
struct CollisionGeometryCache;
struct ObjectNode;
struct RenderLodFrame {
    std::function<simd::float3(ObjectNode&)> position;
    const ObjectLod* cameraExterior=nullptr;
    const ObjectLod* stationExterior=nullptr;
};
struct CollisionTraversalContext {
    bool forceHighestLod=false;
    int comparisonLodValue=0; // Shared by all DistCompareSelector2 instances in this world.
    float distanceLodFactor=1;
    const RenderLodFrame* renderFrame=nullptr;
};
struct ObjectNode;
// Original ObjectManager virtual boundaries. A missing operation is rejected
// only when that branch executes; no update/name registry behavior is invented.
struct ObjectFlagCalls {
    std::function<void(ObjectNode&)> addGrid,removeGrid;
    std::function<void(ObjectNode&)> addUpdate,removeUpdate;
    std::function<void(ObjectNode&)> addName,removeName;
};
struct ObjectTemplateFlags {
    std::function<uint32_t()> read;
    std::function<void(uint32_t set,uint32_t clear)> update;
};
// Already-created composite objects with caller-owned, stable lifetimes. This
// models the recovered flag/init/pose/cache operations, not original construction,
// reparenting, destruction, template execution or the world spatial grid.
struct ObjectNode {
    static constexpr uint32_t rootFlag=0x02000000,poseDirty=0x00100000;
    static constexpr uint32_t absoluteMode=0x00010000,gridDirty=0x00400000;
    static constexpr uint32_t boundsDirty=0x00080000,gridRadiusDirty=0x00200000,quadMember=0x08000000;
    uint32_t flags=0;
    // Local presentation switch. A fresh vehicle has never been entered.
    std::optional<bool> vehicleLamps;
    bool shoulderTorch=false,nightGoggles=false;
    void firstVehicleEntry(){if(!vehicleLamps.has_value())vehicleLamps=true;}
    simd::float4x4 world=matrix_identity_float4x4,relative=matrix_identity_float4x4;
    ObjectNode* parent=nullptr;
    ObjectNode* firstChild=nullptr;
    ObjectNode* sibling=nullptr;
    ObjectNode* cachedRoot=nullptr;
    ResponseLink* response=nullptr;
    CollisionGeometryCache* collisionCache=nullptr;
    // Other original response classes expose the same virtual invalidation
    // without an ordinary mesh cache (PointResponse owns two dirty bytes).
    std::function<void()> markResponseGeometryDirty;
    uint32_t updateFrequencyType=0; // BObject constructor +0xd4.
    uint32_t templateClass=0; // Supplied by the original template runtime, not inferred from mesh names.
    ObjectLod* lod=nullptr;
    GeometryBinding* geometry=nullptr; // Direct IObject geometry field.
    GeometryComponentBinding* registeredGeometry=nullptr; // IGeometry component-map entry, if present.
    ObjectFlagCalls flagCalls;
    // BFSpawnPoint overrides both updateFlags and setAbsolutePosition.
    std::function<void()> dirtySpawnGroup;
    ObjectTemplateFlags* objectTemplate=nullptr; // Live +0x4c binding, independent of templateClass.
    bool destroyed=false; // +0xd8, reset by base/composite init; destruction is not implemented.
    // Retail +0xb4. Base constructor writes 0.01f; fixtures supply their stage's
    // state explicitly until the entire creation path is connected.
    std::optional<float> cachedBoundingRadius;
    // Required for root grid dirtiness and eligible disabled-bit transitions.
    // Called before the pending flags are stored. Callbacks may read poses.
    std::function<void(ObjectNode&)> refreshGrid;
    // Explicit override for other object types. LodObject uses its array and
    // forced-highest rule; ordinary composites return firstChild. Pose
    // invalidation uses raw links or every LodObject array entry and siblings.
    std::function<ObjectNode*(bool forceHighestLod)> selectChild;
    // SpriteParticleNew derives directly from BObject<IObject>; its flags do
    // not pass through the composite hierarchy/pose override.
    bool compositeFlagDispatch=true;
    ObjectNode* child(const CollisionTraversalContext& context) const;
    ObjectNode& root();
    // Recovered stable-object hierarchy/pose/cache portion of add/removeChild.
    // Native manager adapters own response-list registration. Normal soldier
    // PhysicsNode::setParent is a no-op; LOD attachment is not admitted here.
    void appendChild(ObjectNode&);
    void removeChild(ObjectNode&);
    void resetCachedRoots();
    const simd::float4x4& worldTransform();
    const simd::float4x4& relativeTransform();
    simd::float3 worldPosition();
    // BCompositeObject<IPlayerObject>::setAbsoluteTransformation, root branch.
    void setRootAbsoluteTransformation(const simd::float4x4&);
    // PhysicsNode's finite gate followed by the composite position setter.
    // False ignores the WHOLE write, including notifications and flags.
    bool setPhysicsPosition(simd::float3);
    // Full BComposite<IPlayerObject>::updateFlags, including base dispatch.
    // Derived overrides and the implementations behind external hooks are not
    // supplied here. Base/composite init performs three LIVE template reads.
    void updateFlags(uint32_t set,uint32_t clear=0);
    void initFromTemplate();
    // Restricted entry points retain their earlier caller contracts.
    void updatePoseFlags(uint32_t set,uint32_t clear=0);
    void updateCollisionFlags(uint32_t set,uint32_t clear=0);
    float boundingRadius(const CollisionTraversalContext&);
private:
    ObjectNode& root(unsigned depth);
    const simd::float4x4& worldTransform(unsigned depth);
    void updateBaseFlags(uint32_t set,uint32_t clear);
    void updateFlags(uint32_t set,uint32_t clear,unsigned depth);
    void applyCompositeFlags(uint32_t set,uint32_t clear,unsigned depth);
    float boundingRadius(const CollisionTraversalContext&,unsigned depth);
};
struct CollisionEligibilityCalls {
    // A nonempty result is the resolved vertex interface. Count remains lazy.
    std::function<std::function<uint32_t()>(uint8_t)> selectVertices;
    std::function<bool(uint8_t)> selectFaces;
};
// ResponsePhysics/StaticResponsePhysics::shouldCheckCollision. Face selection
// must itself perform the original vertex-selection prelude (see recovery notes).
bool shouldCheckObjectCollision(uint32_t flags,bool hasDirectGeometry,const CollisionEligibilityCalls&);

// Normal/StaticResponse state, with concrete interface overrides for response
// classes whose original traversal operations differ (notably PointResponse).
void originalInvalidateLodResponse(ObjectNode&);
struct ResponseLink {
    ObjectNode* owner=nullptr;
    bool dirty=true;
    ResponseLink* next=nullptr;
    std::function<bool(CollisionTraversalContext&)> shouldCheck;
    std::function<ResponseLink*(CollisionTraversalContext&)> getNextOverride;
    std::function<void()> markDirtyOverride,resetOverride;
    std::function<void(ResponseLink*)> setNextOverride;
    ResponseLink* getNext(CollisionTraversalContext&);
    void markDirty();
    void reset(){if(resetOverride){resetOverride();return;}dirty=true;next=nullptr;}
    void setNext(ResponseLink* value){if(setNextOverride){setNextOverride(value);return;}dirty=false;next=value;}
};
}
