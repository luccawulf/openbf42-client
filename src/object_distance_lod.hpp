// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "object_template_registry.hpp"
namespace bf {
// CompareSelector squares its authored comparisons. Distance selectors square distances.
// Both preserve the template order when copying into the runtime instance.
std::vector<float> originalDistanceLodThresholds(const LodSelectorDeclaration&);
void originalSelectArmorDestroyedLod(ObjectNode& owner,const CollisionTraversalContext&,bool destroyed);
ObjectLod* originalCameraLod(ObjectNode& station,const CollisionTraversalContext&);
void originalSelectCameraLod(ObjectNode& station,const CollisionTraversalContext&,bool inside);
struct ObjectDistanceLodServices {
    std::function<simd::float3()> cameraPosition; // Actual ObjectManager camera.
    std::function<float()> distanceFactor; // Live LodObject global float.
    // Capture actual renderView before reading distanceFactor. An empty getter
    // means established absence; a present view's FieldOfView getter runs only
    // after the factor multiplication. Missing provider is not headless mode.
    std::function<std::function<float()>()> renderView;
    const RenderLodFrame* frame=nullptr;
};
// PathLodSelector parses the authored path once and follows it on each query.
struct ObjectLodPathStep {
    enum Kind { Parent,Child,Sibling,NamedChild } kind;
    std::string name;
};
std::vector<ObjectLodPathStep> originalLodPath(const std::string&);
ObjectNode& originalLodPathTarget(ObjectNode&,const std::vector<ObjectLodPathStep>&,
    const CollisionTraversalContext&,const std::function<std::shared_ptr<const ObjectTemplateDeclaration>(ObjectNode&)>&);
// Actual DistLodSelector relative selection7cd7c, not forced-highest traversal.
// A clean object queries its radius; a dirty object uses zero to avoid recursion.
uint32_t originalDistCompare2LodLevel(ObjectNode&,const std::vector<float>& squaredThresholds,
    const ObjectDistanceLodServices&,const CollisionTraversalContext&,bool hasDestroyedLod,bool useDestroyedLod);
uint32_t originalCompareLodLevel(const std::vector<float>& squaredThresholds,float comparisonValue);
uint32_t originalDistCompareLodLevel(ObjectNode&,const std::vector<float>& comparisons,float distance,
    float comparisonValue,const ObjectDistanceLodServices&);
uint32_t originalDistanceLodLevel(ObjectNode&,const std::vector<float>& squaredThresholds,
    const ObjectDistanceLodServices&,const CollisionTraversalContext&);
}
