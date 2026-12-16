// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_distance_lod.hpp"
#include "collision_geometry.hpp"
#include "rfa.hpp"
#include <cmath>
#include <strings.h>
#pragma STDC FP_CONTRACT OFF
namespace bf {
// Armor::status uses findFirstChildOfCID. An enabled PlayerControl template
// ends its branch, and siblings are considered before an object's children.
static ObjectNode* firstLod(ObjectNode* node,const CollisionTraversalContext& traversal) {
    if(!node)return nullptr;
    if(!(node->flags&1)) {
        if(node->templateClass==playerControlTemplateClass)return nullptr;
        if(node->templateClass==lodObjectTemplateClass)return node;
    }
    if(auto* found=firstLod(node->sibling,traversal))return found;
    return node->flags&1?nullptr:firstLod(node->child(traversal),traversal);
}
void originalSelectArmorDestroyedLod(ObjectNode& owner,const CollisionTraversalContext& traversal,bool destroyed) {
    const auto* first=firstLod(owner.child(traversal),traversal);
    if(first&&first->lod&&first->lod->selectorClass==distanceCompare2LodSelectorClass)
        first->lod->useDestroyedLod=destroyed;
}
ObjectLod* originalCameraLod(ObjectNode& station,const CollisionTraversalContext& traversal){
    for(auto* current=firstLod(station.child(traversal),traversal);current&&current->lod;
            current=firstLod(current->child(traversal),traversal)){
        if(current->lod->selectorClass==distanceCompareLodSelectorClass)return current->lod;
    }
    return nullptr;
}
void originalSelectCameraLod(ObjectNode& station,const CollisionTraversalContext& traversal,bool inside){
    if(auto* lod=originalCameraLod(station,traversal))lod->comparisonValue=inside?1.f:0.f;
}
std::vector<ObjectLodPathStep> originalLodPath(const std::string& path){
    std::vector<ObjectLodPathStep> result;
    size_t cursor=0;
    while(cursor<path.size()){
        if(path[cursor]=='/')++cursor;
        const auto slash=path.find('/',cursor);
        const auto part=path.substr(cursor,slash==std::string::npos?slash:slash-cursor);
        auto kind=ObjectLodPathStep::NamedChild;
        if(part=="..")kind=ObjectLodPathStep::Parent;
        else if(part=="sibling")kind=ObjectLodPathStep::Sibling;
        else if(part=="child")kind=ObjectLodPathStep::Child;
        result.push_back({kind,part});
        if(slash==std::string::npos)break;
        cursor=slash;
    }
    return result;
}
ObjectNode& originalLodPathTarget(ObjectNode& origin,const std::vector<ObjectLodPathStep>& path,
    const CollisionTraversalContext& traversal,const std::function<std::shared_ptr<const ObjectTemplateDeclaration>(ObjectNode&)>& definition){
    auto* target=&origin;
    for(const auto& step:path){
        demand(target,"LOD selector path reached an absent object");
        switch(step.kind){
            case ObjectLodPathStep::Parent:target=target->parent;break;
            case ObjectLodPathStep::Sibling:target=target->sibling;break;
            case ObjectLodPathStep::Child:target=target->child(traversal);break;
            case ObjectLodPathStep::NamedChild:
                demand(bool(definition),"Named LOD selector path requires the actual child templates");
                for(target=target->child(traversal);target;target=target->sibling){
                    const auto object=definition(*target);demand(bool(object),"LOD path child lacks its template");
                    if(strcasecmp(object->name.c_str(),step.name.c_str())==0)break;
                }
                break;
        }
    }
    demand(target,"LOD selector path did not resolve its relative object");
    return *target;
}
std::vector<float> originalDistanceLodThresholds(const LodSelectorDeclaration& declaration) {
    std::vector<float> result;
    const auto& source=originalLodSelectorClass(canonical(declaration.type))==compareLodSelectorClass
        ?declaration.comparisons:declaration.distances;
    for(float distance:source) {
        result.push_back(distance*distance); // No re-sort after squaring.
    }
    return result;
}
static uint32_t thresholdIndex(const std::vector<float>& thresholds,float value){
    // Preserve the original lower_bound loop even for unordered inputs. Unlike
    // std::lower_bound this does not impose a native sorted-range precondition.
    size_t first=0,count=thresholds.size();
    while(count) {
        const auto half=count/2,middle=first+half;
        // Retail40800014 is bge (CR0.LT==0), including unordered. Therefore
        // only an ordered less-than advances right; NaN takes the left half.
        if(thresholds[middle]<value){first=middle+1;count-=half+1;}
        else count=half;
    }
    demand(first<=UINT32_MAX,"Native LOD result exceeds original uint32");
    return uint32_t(first);
}
uint32_t originalCompareLodLevel(const std::vector<float>& thresholds,float comparisonValue){
    return thresholdIndex(thresholds,comparisonValue);
}
static float scaledDistance(float squared,const ObjectDistanceLodServices& services){
    demand(bool(services.renderView)&&bool(services.distanceFactor),"Missing original LOD view/factor service");
    const auto view=services.renderView();
    float value=services.distanceFactor()*squared;
    if(view){const float fieldOfView=view();value*=fieldOfView*fieldOfView;}
    return value;
}
static float comparisonLodDistance(ObjectNode& object,const ObjectDistanceLodServices& services){
    const auto position=services.frame?services.frame->position(object):object.worldPosition();
    demand(bool(services.cameraPosition),"Missing actual ObjectManager LOD camera");
    const auto delta=services.cameraPosition()-position;
    const float squared=std::fma(delta.z,delta.z,std::fma(delta.x,delta.x,delta.y*delta.y));
    return scaledDistance(squared,services);
}
uint32_t originalDistCompareLodLevel(ObjectNode& object,const std::vector<float>& comparisons,float distance,
    float comparisonValue,const ObjectDistanceLodServices& services){
    if(comparisons.size()==1&&comparisons.front()==.5f)return !(comparisonValue<.5f);
    if(distance>0&&comparisonLodDistance(object,services)>distance)return 0;
    return thresholdIndex(comparisons,comparisonValue);
}
uint32_t originalDistCompare2LodLevel(ObjectNode& object,const std::vector<float>& thresholds,
    const ObjectDistanceLodServices& services,const CollisionTraversalContext& traversal,bool hasDestroyed,bool useDestroyed){
    const float value=comparisonLodDistance(object,services);
    if(traversal.comparisonLodValue==0)return 0;
    if(useDestroyed&&hasDestroyed)return static_cast<uint32_t>(thresholds.size())+1;
    return thresholdIndex(thresholds,value);
}
uint32_t originalDistanceLodLevel(ObjectNode& object,const std::vector<float>& thresholds,
    const ObjectDistanceLodServices& services,const CollisionTraversalContext& traversal) {
    const auto position=services.frame?services.frame->position(object):object.worldPosition();
    demand(bool(services.cameraPosition),"Missing actual ObjectManager LOD camera");
    const auto camera=services.cameraPosition();
    float radius=0;
    if(!(object.flags&ObjectNode::boundsDirty))radius=object.boundingRadius(traversal);
    const float y=camera.y-position.y,x=camera.x-position.x,z=camera.z-position.z;
    const float radiusSquared=radius*radius,ySquared=y*y;
    const float squared=std::fma(z,z,std::fma(x,x,ySquared));
    const float adjusted=squared-radiusSquared;
    return thresholdIndex(thresholds,scaledDistance(adjusted,services));
}
}
