// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_graph.hpp"
#include "collision_geometry.hpp"
#include <unordered_set>
#include <algorithm>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {void flagCall(const std::function<void(ObjectNode&)>&,ObjectNode&,const char*);}
ObjectNode* ObjectNode::child(const CollisionTraversalContext& context) const {
    if(selectChild)return selectChild(context.forceHighestLod);
    return lod?lod->child(*this,context):firstChild;
}
void ObjectNode::resetCachedRoots() {
    if(sibling)sibling->resetCachedRoots();
    if(cachedRoot) {
        cachedRoot=nullptr;
        // LodObject::resetRootObjectCache0x7dfcc visits its alternatives, not
        // the ordinary composite firstChild link, only when its own cache was set.
        if(lod)for(auto* child:lod->children){demand(child,"Null LOD cache-reset child");child->resetCachedRoots();}
        else if(firstChild)firstChild->resetCachedRoots();
    }
}
namespace {
void dirtyAttachmentResponse(ObjectNode& root,ObjectNode& child) {
    // addChild0x7fe3cc and removeChild0x7fdec8 invalidate root geometry
    // before its response chain, then the child's geometry cache.
    if(root.markResponseGeometryDirty)root.markResponseGeometryDirty();
    else if(root.collisionCache)root.collisionCache->markDirty();
    if(root.response)root.response->markDirty();
    if(child.markResponseGeometryDirty)child.markResponseGeometryDirty();
    else if(child.collisionCache)child.collisionCache->markDirty();
}
}
void ObjectNode::appendChild(ObjectNode& child) {
    demand(&child!=this&&!child.parent&&!child.sibling&&!lod&&!selectChild,
        "Unsupported composite child attachment");
    for(auto* p=this;p;p=p->parent)demand(p!=&child,"Object attachment cycle");
    child.parent=this;child.sibling=nullptr;child.flags&=~rootFlag;child.resetCachedRoots();
    if(!firstChild){firstChild=&child;flags|=0x01000000;}
    else {auto* tail=firstChild;while(tail->sibling)tail=tail->sibling;tail->sibling=&child;}
    if(flags&8)child.updateFlags(0x10);
    if(child.flags&0x800)flagCall(child.flagCalls.removeGrid,child,"Missing attached-object grid removal");
    child.updateFlags(0,absoluteMode);
    child.relative=matrix_identity_float4x4;child.updatePoseFlags(0x00500020);
    updateCollisionFlags(0x00280020);
    dirtyAttachmentResponse(root(),child);
}
void originalInvalidateLodResponse(ObjectNode& object){
    if(object.markResponseGeometryDirty)object.markResponseGeometryDirty();
    else if(object.collisionCache)object.collisionCache->markDirty();
    if(object.response)object.response->markDirty();
}
void ObjectNode::removeChild(ObjectNode& child) {
    if(lod){
        demand(child.parent==this&&!selectChild,"LOD detachment requires its direct child");
        auto& entries=lod->children;const auto entry=std::find(entries.begin(),entries.end(),&child);
        demand(entry!=entries.end(),"Detached LOD child is missing from the array");
        child.updateFlags(absoluteMode,0x10);
        child.relative=matrix_identity_float4x4;child.parent=nullptr;child.sibling=nullptr;child.flags|=rootFlag;child.resetCachedRoots();
        if(child.flags&0x800)flagCall(child.flagCalls.addGrid,child,"Missing detached LOD child grid registration");
        updateCollisionFlags(0x00280020);
        entries.erase(entry);
        if(entries.empty())flags&=~0x01000000u;
        originalInvalidateLodResponse(*this);originalInvalidateLodResponse(child);
        return;
    }
    demand(child.parent==this&&!lod&&!selectChild,"Unsupported composite child detachment");
    dirtyAttachmentResponse(root(),child);
    ObjectNode* previous=nullptr;auto* found=firstChild;
    while(found&&found!=&child){previous=found;found=found->sibling;}
    demand(found==&child,"Detached object is absent from its parent");
    if(previous)previous->sibling=child.sibling;else firstChild=child.sibling;
    child.updateFlags(absoluteMode,0x10); // Materialize world pose before severing parent.
    child.parent=nullptr;child.sibling=nullptr;child.flags|=rootFlag;child.resetCachedRoots();
    if(child.flags&0x800)flagCall(child.flagCalls.addGrid,child,"Missing detached-object grid registration");
    // removeSibling dirties the preceding sibling; bounds dirtiness propagates
    // to its parent. The first-child branch dirties the parent directly.
    (previous?previous:this)->updateCollisionFlags(0x00280020);
    if(!firstChild)flags&=~0x01000000u;
}
ObjectNode& ObjectNode::root(){return root(0);}
ObjectNode& ObjectNode::root(unsigned depth) {
    demand(depth<256,"Object root cycle/depth limit");
    if(flags&rootFlag)cachedRoot=this;
    else if(!cachedRoot){demand(parent!=nullptr,"Object has neither root flag nor parent");cachedRoot=&parent->root(depth+1);}
    return *cachedRoot;
}
const simd::float4x4& ObjectNode::worldTransform(){return worldTransform(0);}
const simd::float4x4& ObjectNode::worldTransform(unsigned depth) {
    demand(depth<256,"Object pose cycle/depth limit");
    if((flags&(poseDirty|absoluteMode))==poseDirty) {
        demand(parent!=nullptr,"Dirty relative pose has no parent");
        world=originalMatrixMultiply(relative,parent->worldTransform(depth+1));
        flags&=~poseDirty;
    }
    return world;
}
const simd::float4x4& ObjectNode::relativeTransform() {
    if(parent&&(flags&(poseDirty|absoluteMode))==(poseDirty|absoluteMode)) {
        relative=originalMatrixMultiply(world,originalRigidInverse(parent->worldTransform()));
        flags&=~poseDirty;
    }
    return relative;
}
simd::float3 ObjectNode::worldPosition(){return worldTransform().columns[3].xyz;}
void ObjectNode::setRootAbsoluteTransformation(const simd::float4x4& transformation) {
    demand(!parent,"Composite root transformation requires an unattached object");
    world=transformation;
    updatePoseFlags(0x00500020);
}
namespace {
void flagCall(const std::function<void(ObjectNode&)>& call,ObjectNode& node,const char* missing) {
    demand(bool(call),missing);call(node);
}
}
void ObjectNode::initFromTemplate() {
    destroyed=false;vehicleLamps.reset();shoulderTorch=nightGoggles=false;
    if(!objectTemplate)return;
    auto read=[&] {
        demand(objectTemplate&&bool(objectTemplate->read),"Missing original template flag read");
        return objectTemplate->read();
    };
    if(!(read()&4))updateFlags(2);
    if(!(read()&2))updateFlags(0x800);
    if(!(read()&8))updateFlags(0x40);
    demand(objectTemplate&&bool(objectTemplate->update),"Missing original template flag update");
    objectTemplate->update(0x20,0);
}
void ObjectNode::updateBaseFlags(uint32_t set,uint32_t clear) {
    const uint32_t initial=flags;
    set&=~initial;clear&=initial;
    if(!(set|clear))return;
    clear&=~absoluteMode;
    if(set&8)set|=0x20&~initial;
    if(clear&8)clear|=0x20&initial;
    if(((set|clear)&1)&&(initial&rootFlag)&&!(initial&8))
        flagCall(refreshGrid,*this,"Missing original grid refresh operation");
    if(set&0x800)flagCall(flagCalls.addGrid,*this,"Missing original grid registration operation");
    else if(clear&0x800)flagCall(flagCalls.removeGrid,*this,"Missing original grid removal operation");
    if(set&0x1000)flagCall(flagCalls.addUpdate,*this,"Missing original update registration operation");
    else if(clear&0x1000)flagCall(flagCalls.removeUpdate,*this,"Missing original update removal operation");
    if(set&0x8000)flagCall(flagCalls.addName,*this,"Missing original name registration operation");
    else if(clear&0x8000)flagCall(flagCalls.removeName,*this,"Missing original name removal operation");
    // Earlier callbacks may have changed flags. This gate and both stores use
    // live state; the pending set/clear masks still come from the entry snapshot.
    const bool readd=((set|clear)&0x200)&&(flags&0x800)&&(flags&rootFlag);
    if(readd)flagCall(flagCalls.removeGrid,*this,"Missing original grid removal operation");
    flags=(flags|set)&~clear;
    if(readd)flagCall(flagCalls.addGrid,*this,"Missing original grid registration operation");
}
void ObjectNode::updateFlags(uint32_t set,uint32_t clear){updateFlags(set,clear,0);}
void ObjectNode::updatePoseFlags(uint32_t set,uint32_t clear) {
    demand(((set|clear)&~0x00500020u)==0,"Unsupported composite pose flag operation");
    updateFlags(set,clear,0);
}
void ObjectNode::updateCollisionFlags(uint32_t set,uint32_t clear) {
    demand(((set|clear)&~0x08780020u)==0,"Unsupported composite collision flag operation");
    updateFlags(set,clear,0);
}
void ObjectNode::updateFlags(uint32_t set,uint32_t clear,unsigned depth) {
    demand(depth<256,"Object flag cycle/depth limit");
    if(compositeFlagDispatch)applyCompositeFlags(set,clear,depth);
    else updateBaseFlags(set,clear);
    if(dirtySpawnGroup)dirtySpawnGroup();
}
void ObjectNode::applyCompositeFlags(uint32_t set,uint32_t clear,unsigned depth) {
    updateBaseFlags(set&0xffa6f7e7u,clear&0xfffef7e7u);
    set&=~flags;clear&=flags;
    if(!(set|clear))return;
    auto descendants=[&](uint32_t added,uint32_t removed) {
        auto chain=[&](ObjectNode* first) {
            std::unordered_set<ObjectNode*> seen;
            for(auto p=first;p;p=p->sibling) {
                demand(seen.insert(p).second,"Cycle in object sibling links");
                p->updateFlags(added,removed,depth+1);
            }
        };
        // LodObject::updateFlagsRecursive visits every LOD array entry and
        // each entry's siblings, independent of the currently drawn level.
        if(lod)for(size_t i=0;i<lod->children.size();++i)chain(lod->children[i]);
        else chain(firstChild);
    };
    if(set&poseDirty) {
        if(!parent)set&=~poseDirty;
        descendants(poseDirty,0);
    }
    if((set&boundsDirty)&&parent)parent->updateFlags(boundsDirty,0,depth+1);
    if(set&gridDirty) {
        descendants(gridDirty,0);
        if(!parent&&!(flags&8)) {
            demand(bool(refreshGrid),"Missing original grid refresh operation");
            refreshGrid(*this);
        }
    }
    if(set&8) {set|=0x20&~flags;descendants(0x10,0);}
    else if(clear&8) {clear|=0x20&flags;descendants(0,0x10);}
    if(set&0x10) {set|=0x20&~flags;descendants(0x10,0);}
    else if((clear&0x10)&&!(flags&8)) {clear|=0x20&flags;descendants(0,0x10);}
    if(!parent) {
        if(set&0x800)flagCall(flagCalls.addGrid,*this,"Missing original grid registration operation");
        else if(clear&0x800)flagCall(flagCalls.removeGrid,*this,"Missing original grid removal operation");
    }
    if(clear&absoluteMode) {
        if(!parent)clear&=~absoluteMode;
        else {flags|=poseDirty;relativeTransform();}
    } else if(set&absoluteMode) {flags|=poseDirty;worldTransform();}
    flags=(flags|set)&~clear;
}
float ObjectNode::boundingRadius(const CollisionTraversalContext& context){return boundingRadius(context,0);}
float ObjectNode::boundingRadius(const CollisionTraversalContext& context,unsigned depth) {
    demand(depth<256,"Object bounding radius cycle/depth limit");
    if(flags&1)return 0; // Does not consume dirtiness or change the cached value.
    demand(cachedBoundingRadius.has_value(),"Original object radius cache is not initialized");
    if(!(flags&boundsDirty))return *cachedBoundingRadius;
    float result=0;
    if(geometry){demand(bool(geometry->radius),"Missing original geometry radius");result=geometry->radius();}
    std::unordered_set<ObjectNode*> seen;
    for(auto* node=child(context);node;node=node->sibling) {
        demand(seen.insert(node).second,"Cycle in bounding radius sibling links");
        auto p=node->relativeTransform().columns[3].xyz;
        float y=p.y*p.y,d2=std::fma(p.z,p.z,std::fma(p.x,p.x,y));
        float distance=static_cast<float>(std::sqrt(static_cast<double>(d2)));
        float candidate=distance+node->boundingRadius(context,depth+1);
        if(!(result>=candidate))result=candidate; // Retain original unordered comparison branch.
    }
    if(result!=*cachedBoundingRadius) {
        cachedBoundingRadius=result; // Visible to the following virtual flag update.
        updateCollisionFlags(0x00280020);
    }
    flags&=~boundsDirty;
    return *cachedBoundingRadius;
}
bool ObjectNode::setPhysicsPosition(simd::float3 point) {
    for(unsigned i=0;i<3;++i)if(!std::isfinite(point[i]))return false;
    if(parent) {
        auto moved=worldTransform();
        moved.columns[3].xyz=point-parent->worldPosition();
        auto rotation=parent->worldTransform();rotation.columns[3].xyz=simd::float3{0,0,0};
        auto converted=originalMatrixMultiply(moved,originalRigidInverse(rotation));
        relative.columns[3].xyz=converted.columns[3].xyz;
    } else world.columns[3].xyz=point;
    updatePoseFlags(0x00500020);
    if(dirtySpawnGroup)dirtySpawnGroup();
    // IPlayerObject's parentBoundingRadiusWasUpdated target is a no-op at
    // 0x7fc0f8. Other derived overrides are outside this recovered subset.
    return true;
}
bool shouldCheckObjectCollision(uint32_t flags,bool geometry,const CollisionEligibilityCalls& calls) {
    if(!(flags&0x200)||!geometry)return false;
    demand(bool(calls.selectVertices)&&bool(calls.selectFaces),"Missing collision eligibility operations");
    if(!calls.selectVertices(1))return false;
    auto vertices=calls.selectVertices(1);
    demand(bool(vertices),"Vertex interface disappeared during eligibility check");
    if(!vertices())return false;
    return calls.selectFaces(1);
}
ResponseLink* ResponseLink::getNext(CollisionTraversalContext& context) {
    if(getNextOverride)return getNextOverride(context);
    demand(owner!=nullptr,"Collision response has no owner");
    if(!dirty||owner->parent)return next;
    dirty=false;context.forceHighestLod=true;
    std::vector<ResponseLink*> list;std::unordered_set<ObjectNode*> seen;
    std::function<void(ObjectNode*,unsigned)> collect=[&](ObjectNode* object,unsigned depth) {
        if(!object)return;
        demand(depth<256&&seen.insert(object).second,"Invalid collision response hierarchy");
        if(auto response=object->response) {
            demand(bool(response->shouldCheck),"Missing collision eligibility provider");
            if(response->shouldCheck(context))list.push_back(response);
        }
        // Deliberately siblings BEFORE children, 0x3a2cc..0x3a2f4.
        collect(object->sibling,depth+1);
        collect(object->child(context),depth+1);
    };
    try {collect(owner->child(context),0);}catch(...){context.forceHighestLod=false;dirty=true;throw;}
    context.forceHighestLod=false;
    ResponseLink* tail=this;
    for(auto entry:list){tail->setNext(entry);tail=entry;}
    tail->setNext(nullptr);
    return next;
}
void ResponseLink::markDirty() {
    if(markDirtyOverride){markDirtyOverride();return;}
    if(dirty)return;
    dirty=true;std::unordered_set<ResponseLink*> seen;
    for(auto link=this;link;) {
        demand(seen.insert(link).second,"Cycle in collision response links");
        auto following=link->next;link->reset();link=following;
    }
}
}
