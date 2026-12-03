// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_physical_runtime.hpp"
#include "ai_cover_runtime.hpp"
namespace bf {
// Borrowed actual IPhysicsNode operations. Component-map lookup for mass and
// IObject's direct node field for sleep/wake are separate original queries.
struct AiObjectPhysicsNode {
    std::function<float()> mass;
    std::function<bool()> sleeping;
    std::function<void()> wake;
    std::function<void(int)> setSleepiness;
};
// StaticPhysicsNode's actual fixed virtuals. The empty wake/sleep setters are
// original blr functions; these do not stand in for missing dynamic physics.
AiObjectPhysicsNode originalAiStaticPhysicsNode();
struct AiObjectPhysicalServices {
    const AiGeometryBindings* geometry=nullptr;
    CollisionTraversalContext* traversal=nullptr;
    std::function<const ArmorState*(ObjectNode&)> armor;
    std::function<const AiObjectPhysicsNode*(ObjectNode&)> componentPhysicsNode,directPhysicsNode;
};
using AiPhysicalWorldBox=std::array<simd::float3,8>;
// AIObjectPhysical + IPIPhysicalReal for an already-constructed native object.
// Shared template cache, actual components, geometry/hierarchy and Information
// world must outlive this owner. No Soldier special case or scene-name branch.
// This does not implement non-common-knowledge IPIPhysicalKnown or construct
// missing Armor/PhysicsNode components from rendering/collision flags.
class AiObjectPhysical {
    struct Impl;std::shared_ptr<Impl> impl;
public:
    AiObjectPhysical(ObjectNode&,std::shared_ptr<AiPhysicalTemplateState>,AiObjectPhysicalServices);
    void initialize();
    AiLiveObjectPlugin livePlugin(AiLiveInformationWorld&,std::function<double()> aiTime);
    ObjectNode& owner()const;
    bool initialized()const;
    std::optional<float> healthAtObjectInit()const;
    size_t informationCount()const;
    bool hasInformation(const AiLiveInformation&)const;
    // AIObjectPhysical queries used by Known factories before an own-side Real exists.
    float objectHealth()const;
    float objectMaximumHealth()const;
    float objectRadius()const;
    float objectMass()const;
    int objectStrengthType()const;
    GeometryBounds objectLocalBounds()const;
    bool objectPhysicsEnabled()const;
    bool enableObjectPhysics(const AiLiveInformationWorld&,int side);
    float health(uint32_t)const;
    float maximumHealth(uint32_t)const;
    int strengthType(uint32_t)const;
    float mass(uint32_t)const;float volume(uint32_t)const;float radius(uint32_t)const;
    GeometryBounds localBounds(uint32_t)const;
    simd::float3 sphereLocalOffset(uint32_t)const;
    float smallestRadius(uint32_t)const;
    // Newly owned corners, in original z/y/x order; uses the AI OWNER's world
    // matrix with first geometry's LOCAL bounds, not that child's world pose.
    AiPhysicalWorldBox currentBoundingBox(uint32_t)const;
    float modifier(uint32_t);
    void refresh(uint32_t); // no-argument setTime: clock then float overload
    bool hasPhysicsEnabled(uint32_t)const;
    bool enablePhysics(uint32_t,int side);
    bool disablePhysics(uint32_t,int side);
};
}
