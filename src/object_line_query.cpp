// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_line_query.hpp"
#include <unordered_set>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
using V=simd::float3;
float dot(V a,V b){return std::fma(a.z,b.z,std::fma(a.x,b.x,a.y*b.y));}
float magnitude(V v){return float(std::sqrt(double(dot(v,v))));}
void finite(V v){demand(std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z),"Nonfinite exit line");}
bool blocked(ObjectNode& object,ObjectNode* excluded,V start,V direction,float length,CollisionTraversalContext& context) {
    // PCOPredicator 0x15a2ec: root exclusion, BFSoldier template exclusion,
    // then required flag mask. There is no separate disabled-bit test here.
    if(&object.root()==excluded||object.templateClass==0x9493||(object.flags&0x200)!=0x200)return false;
    auto geometry=objectQueryGeometry(object,context);
    if(!geometry||!geometry->faces)return false;
    auto relative=start-object.worldPosition();float radius=object.boundingRadius(context);
    // ObjectManager 0x1a5f44..0x1a605c. Keep fused operations and the strict
    // discriminant/end-point branches; a tangent sphere does not qualify.
    float c=-std::fma(radius,radius,-dot(relative,relative));
    float b=2.f*dot(relative,direction),fourC=4.f*c;
    float discriminant=std::fma(b,b,-fourC);
    if(discriminant<=0)return false;
    float radical=float(std::sqrt(double(discriminant)));
    float far=float(.5*double(float(-b+radical)));
    if(far<=0)return false;
    float near=float(.5*double(float(-b-radical)));
    if(near>=length||far<=0)return false;
    near=std::max(near,0.f);far=std::min(far,length);
    if(near==far)return false;
    auto position=near>0?start+direction*near:start;
    auto delta=(start+direction*far)-position;
    float distance=magnitude(delta);
    demand(std::isfinite(distance)&&distance<2147483648.f,"Exit line subdivision overflow");
    uint32_t pieces=(uint32_t(std::floor(double(distance)))>>1)+1;
    auto step=delta*(1.f/float(pieces)); // Vec3 division uses reciprocal multiply.
    for(uint32_t i=0;i<pieces;++i) {
        // r4=0 is the boolean face-query mode already implemented by this
        // collider, NOT a LOD/material filter. The final int* is NULL, so
        // 0x2f717c..0x2f719c does NOT exclude material 90. Our nonzero filter
        // represents that all-material branch. Shared collision LOD survives.
        if(geometry->faces->query(object.worldTransform(),position,step,1))return true;
        position+=step;
    }
    return false;
}
}
bool originalExplosionObjectBlocked(V start,V delta,const std::vector<ObjectNode*>& roots,
    ObjectNode* excluded,CollisionTraversalContext& context) {
    finite(start);finite(delta);float length=magnitude(delta);
    demand(std::isfinite(length),"Exit line magnitude overflow");if(length==0)return false;
    auto direction=delta*(1.f/length);
    std::vector<ObjectNode*> candidates;
    candidates.reserve(roots.size());
    // _getChilds 0x832a98: append a matching node, recurse through its
    // siblings, then its selected child. Nonmatching parents do not prune.
    // Build the list before geometry lookups, as the original manager does.
    for(auto* root:roots) {
        demand(root!=nullptr,"Null exit query root");
        // Plain scenery meshes have no child selector or siblings to visit.
        // Keep their insertion order without allocating a traversal set.
        if(!root->sibling&&!root->firstChild&&!root->lod&&!root->selectChild){
            candidates.push_back(root);
            continue;
        }
        std::unordered_set<ObjectNode*> seen;
        std::function<void(ObjectNode*,unsigned)> visit=[&](ObjectNode* node,unsigned depth){
            if(!node)return;
            demand(depth<256&&seen.insert(node).second,"Invalid exit query hierarchy");
            if(node==root||(node->flags&0x200)==0x200)candidates.push_back(node);
            visit(node->sibling,depth+1);visit(node->child(context),depth+1);
        };
        visit(root,0);
    }
    for(auto* object:candidates)if(blocked(*object,excluded,start,direction,length,context))return true;
    return false;
}
bool restrictedExitLineBlocked(V start,V end,const std::vector<ObjectNode*>& roots,
    ObjectNode* excluded,CollisionTraversalContext& context) {
    finite(end);return originalExplosionObjectBlocked(start,end-start,roots,excluded,context);
}
}
