// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_grid.hpp"
#include <unordered_set>
#include "binary.hpp"
#include <array>
#include <cmath>
#include <list>
#include <unordered_map>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
float squared(simd::float3 d){float y=d.y*d.y;return std::fma(d.z,d.z,std::fma(d.x,d.x,y));}
float projection(simd::float3 a,simd::float3 b){float y=a.y*b.y;return std::fma(a.z,b.z,std::fma(a.x,b.x,y));}
float originalLength(simd::float3 d){return static_cast<float>(std::sqrt(static_cast<double>(squared(d))));}
float planeDistance(simd::float4 p,simd::float3 v){
    float y=p.y*v.y;
    float xyz=std::fma(float(p.z),float(v.z),std::fma(float(p.x),float(v.x),y));
    return p.w+xyz; // BasePlane::distanceToPoint0x82c46c: final add is separate.
}
enum class FrustumClass {Outside,Partial,Full};
FrustumClass classifyFrustum(const GridFrustumPlanes& planes,simd::float3 center,float radius,bool quad){
    constexpr unsigned order[]={4,5,0,1,2,3};
    bool full=true;
    for(unsigned j=0;j<(quad?4u:6u);++j){
        float distance=planeDistance(planes[order[j]],center);
        if(distance>radius)return FrustumClass::Outside; // PPC ble also admits unordered.
        full=std::signbit(distance+radius)&&full; // Original AND of float sign bits.
    }
    return full?FrustumClass::Full:FrustumClass::Partial;
}
void binFrustum(const BinSphereNode* node,const GridFrustumPlanes& planes,
    GridResults& full,GridResults& partial,const GridPredicate& predicate,bool all,unsigned depth){
    if(!node)return;
    demand(depth<256,"Malformed binary frustum grid depth/cycle");
    auto classification=all?FrustumClass::Full:classifyFrustum(planes,node->center,node->radius,false);
    if(classification==FrustumClass::Outside)return;
    if(!node->children[0]){
        demand(node->object&&node->object->owner&&!node->children[1],"Malformed binary frustum grid leaf");
        if(predicate(*node->object))(classification==FrustumClass::Full?full:partial).push_back(node->object);
    }else{
        demand(node->children[1],"Malformed binary frustum grid branch");
        binFrustum(node->children[0],planes,full,partial,predicate,classification==FrustumClass::Full,depth+1);
        binFrustum(node->children[1],planes,full,partial,predicate,classification==FrustumClass::Full,depth+1);
    }
}
struct BinSegment {
    simd::float3 start,end,direction,inverse,midpoint;
    float halfLength;
};
void binSegment(const BinSphereNode* node,const BinSegment& q,GridSegmentResults& out,unsigned depth) {
    if(!node)return;
    demand(depth<256,"Malformed binary segment grid depth/cycle");
    float expanded=node->radius+q.halfLength;
    if(squared(q.midpoint-node->center)>expanded*expanded)return;
    float radiusSquared=node->radius*node->radius;
    auto delta=node->center-q.start;
    // Both endpoint tests are strict; the final line-distance test is inclusive.
    if(!(squared(delta)<radiusSquared)&&!(squared(node->center-q.end)<radiusSquared)) {
        float along=projection(q.direction,delta);
        if(along<0)return;
        auto projected=q.inverse*along+q.start; // separate multiply and add
        if(squared(projected-node->center)>radiusSquared)return;
    }
    if(!node->children[0]) {
        demand(node->object&&node->object->owner&&!node->children[1],"Malformed binary segment grid leaf");
        out.push_back({projection(q.direction,delta),node->object});
    } else {
        demand(node->children[1],"Malformed binary segment grid branch");
        binSegment(node->children[0],q,out,depth+1);
        binSegment(node->children[1],q,out,depth+1);
    }
}
struct QuadSegment {
    simd::float3 start,end,direction;
    float horizontalX,horizontalZ,midpointX,midpointZ,halfHorizontal;
    bool testCellFootprint=true;
};
std::optional<QuadSegment> quadSegment(simd::float3 start,simd::float3 direction,VerticalSegmentCells mode=VerticalSegmentCells::StartFootprint) {
    float length=originalLength(direction);
    if(length<.001f)return {};
    float zSquared=direction.z*direction.z;
    float horizontalLength=static_cast<float>(std::sqrt(static_cast<double>(std::fma(direction.x,direction.x,zSquared))));
    float halfHorizontal=.5f*horizontalLength;
    // BFV 6a0d4c..6a0da6 / 6a0890..6a09d0. Exact vertical casts visit
    // occupied cells, then apply the ordinary object sphere and triangle tests.
    if(mode==VerticalSegmentCells::All&&halfHorizontal==0)
        return QuadSegment{start,start+direction,direction*(1.f/length),0,0,start.x,start.z,0,false};
    float inverseHorizontal=1.f/horizontalLength;
    float x=direction.x*inverseHorizontal,z=direction.z*inverseHorizontal;
    // A vertical segment deliberately retains the original 0*infinity NaNs.
    // The cell endpoint branches below determine whether such cells survive.
    float halfX=x*halfHorizontal,halfZ=z*halfHorizontal;
    return QuadSegment{start,start+direction,direction*(1.f/length),x,z,
        start.x+halfX,start.z+halfZ,halfHorizontal};
}
bool horizontalOverlap(simd::float3 center,float radius,simd::float3 position,float otherRadius,bool inserting) {
    float z=center.z-position.z,x=center.x-position.x,r=otherRadius+radius;
    float zz=z*z;
    float distance=std::fma(x,x,zz),limit=r*r;
    return inserting?distance<=limit:!(distance>limit); // Different unordered branches in retail.
}
void binQuery(const BinSphereNode* node,simd::float3 position,float radius,
    GridResults& out,const GridPredicate& predicate,unsigned depth) {
    if(!node)return;
    demand(depth<256,"Malformed binary grid depth/cycle");
    float sum=node->radius+radius;
    if(squared(position-node->center)>sum*sum)return;
    if(!node->children[0]) {
        demand(node->object&&node->object->owner&&!node->children[1],"Malformed binary grid leaf");
        if(!predicate||predicate(*node->object))out.push_back(node->object);
    } else {
        demand(node->children[1],"Malformed binary grid branch");
        binQuery(node->children[0],position,radius,out,predicate,depth+1);
        binQuery(node->children[1],position,radius,out,predicate,depth+1);
    }
}
}
void queryBinSphere(const BinSphereNode* node,simd::float3 position,float radius,
    GridResults& out,const GridPredicate& predicate){binQuery(node,position,radius,out,predicate,0);}
bool originalGridFrustumContainsSphere(const GridFrustumPlanes& planes,simd::float3 center,float radius){
    constexpr unsigned order[]={4,5,0,1,2,3};
    for(auto index:order)if(planeDistance(planes[index],center)>radius)return false;
    return true;
}
void queryBinFrustum(const BinSphereNode* node,const GridFrustumPlanes& planes,
    GridResults& full,GridResults& partial,const GridPredicate& predicate){
    demand(bool(predicate),"Frustum visible-bit branch is not admitted");
    binFrustum(node,planes,full,partial,predicate,false,0);
}
void queryBinSegment(const BinSphereNode* node,simd::float3 start,simd::float3 direction,GridSegmentResults& out) {
    if(!node)return;
    auto half=direction*.5f;
    float halfLength=originalLength(half);
    if(halfLength<.001f)return;
    binSegment(node,{start,start+direction,direction,direction*(1.f/squared(direction)),start+half,halfLength},out,0);
}
namespace {
// Metrowerks sort<pair<float,IObject*>>, 0x833330/0x833bc0/0x833cb0.
// Using the host std::sort changes the order of equal keys.
void sort132(GridSegmentResult& a,GridSegmentResult& b,GridSegmentResult& c) {
    bool first=!(c.distance<a.distance),second=!(b.distance<c.distance);
    if(first&&second)return;
    if(!first&&!second){std::swap(a,b);return;}
    if(!(b.distance>=a.distance))std::swap(a,b);
    if(first)std::swap(b,c);else std::swap(a,c);
}
void segmentSort(GridSegmentResults& values,ptrdiff_t first,ptrdiff_t last,GridSegmentSortState& state) {
    for(;;) {
        ptrdiff_t count=last-first;
        if(count<=1)return;
        if(count<=20) {
            for(auto i=first;i<last-1;++i) {
                auto minimum=i;
                for(auto j=i+1;j<last;++j)if(!(values[j].distance>=values[minimum].distance))minimum=j;
                if(minimum!=i)std::swap(values[i],values[minimum]);
            }
            return;
        }
        auto nextOffset=[&](){int32_t offset=state.shuffle%5;if(++state.shuffle>=5)state.shuffle=-4;return offset;};
        auto a=first+count/4+nextOffset();
        auto b=first+3*count/4+nextOffset();
        auto pivot=last-1;
        sort132(values[a],values[b],values[pivot]);
        auto i=first,j=pivot;
        while(values[i].distance<values[pivot].distance)++i;
        do {--j;if(i==j)break;} while(!(values[j].distance<values[pivot].distance));
        if(i<j) {
            std::swap(values[i],values[j]);++i;
            for(;;) {
                while(values[i].distance<values[pivot].distance)++i;
                do {--j;}while(!(values[j].distance<values[pivot].distance));
                if(!(i<j))break;
                std::swap(values[i],values[j]);++i;
            }
        }
        if(i==first) {
            std::swap(values[i],values[pivot]);++i;j=pivot;
            if(!(values[first].distance<values[pivot].distance)) {
                while(i!=last&&values[first].distance>=values[i].distance)++i;
                if(i<j)std::swap(values[i],values[j]);
            }
            if(i<j)for(;;) {
                while(!(values[first].distance<values[i].distance))++i;
                do {--j;}while(values[first].distance<values[j].distance);
                if(!(i<j))break;
                std::swap(values[i],values[j]);++i;
            }
            first=i;
        } else if(i-first<last-i) {
            segmentSort(values,first,i,state);first=i;
        } else {
            segmentSort(values,i,last,state);last=i;
        }
    }
}
}
void sortGridSegmentResults(GridSegmentResults& values,GridSegmentSortState& state) {
    demand(state.shuffle>=-4&&state.shuffle<=4,"Invalid segment grid sort state");
    // Retail assumes finite world positions/radii. Its unbounded partition
    // scans are unsafe for malformed NaN keys; refuse those at this boundary.
    for(const auto& value:values)demand(std::isfinite(value.distance),"Non-finite segment candidate sort key");
    segmentSort(values,0,static_cast<ptrdiff_t>(values.size()),state);
}

struct QuadCell {
    QuadCell* parent=nullptr;
    std::array<std::unique_ptr<QuadCell>,4> children;
    simd::float3 center={0,0,0};
    float radius=0,offset=0;
    uint32_t count=0; // Memberships in this subtree, not unique object count.
    std::list<QuadSphereGrid::Entry*> objects;
};
struct QuadSphereGrid::Entry {
    simd::float3 position;
    GridObject* object;
    uint32_t stamp=0;
    struct Membership {QuadCell* cell;std::list<Entry*>::iterator iterator;};
    std::vector<Membership> memberships;
};
struct QuadSphereGrid::Impl {
    std::unique_ptr<QuadCell> root;
    uint32_t stamp=0;
    std::unordered_map<Handle,std::unique_ptr<Entry>> entries; // Ownership only; never query order.
    float minimumRadius=0;
    static std::unique_ptr<QuadCell> cellAt(QuadCell* parent,simd::float3 center,float offset,float radius) {
        auto cell=std::make_unique<QuadCell>();
        cell->parent=parent;cell->center=center;cell->offset=offset;cell->radius=radius;
        return cell;
    }
    static void subdivide(QuadCell& cell) {
        const auto center=cell.center;
        const float offset=cell.offset;
        const simd::float3 centers[4]={{center.x-offset,0,center.z-offset},
            {offset+center.x,0,center.z-offset},{offset+center.x,0,offset+center.z},
            {center.x-offset,0,offset+center.z}};
        decltype(cell.children) children;
        for(unsigned i=0;i<4;++i)children[i]=cellAt(&cell,centers[i],.5f*offset,.5f*cell.radius);
        cell.children=std::move(children);
    }
    Entry& checked(Handle h) const {
        auto found=entries.find(h);demand(found!=entries.end(),"Invalid quad grid handle");return *found->second;
    }
    uint32_t insert(QuadCell& cell,Entry& entry,float radius) {
        if(!horizontalOverlap(cell.center,cell.radius,entry.position,radius,true))return 0;
        if(cell.radius<=minimumRadius||radius>=cell.radius) {
            cell.objects.push_front(&entry);
            entry.memberships.push_back({&cell,cell.objects.begin()});
            ++cell.count;return 1;
        }
        // Empty quadrants have no query results. Allocate their original centres
        // in traversal order when an insertion first needs this subdivision.
        if(!cell.children[0])subdivide(cell);
        uint32_t count=0;
        for(auto& child:cell.children)count+=insert(*child,entry,radius);
        cell.count+=count;return count;
    }
    void query(QuadCell& cell,simd::float3 position,float radius,GridResults& out,const GridPredicate& predicate) {
        if(!horizontalOverlap(cell.center,cell.radius,position,radius,false))return;
        for(auto* entry:cell.objects) {
            if(entry->stamp==stamp)continue;
            entry->stamp=stamp; // Deliberately BEFORE predicate and live bound reads.
            auto& object=*entry->object;
            if(predicate&&!predicate(object))continue;
            auto delta=object.owner->worldPosition()-position;
            float distanceSquared=squared(delta);
            float sum=radius+object.radius();
            if(!(distanceSquared>=sum*sum))out.push_back(&object); // Strict for ordered floats, unlike BinTree.
        }
        if(cell.children[0])for(auto& child:cell.children)if(child->count)query(*child,position,radius,out,predicate);
    }
    static bool intersectsCell(const QuadCell& cell,const QuadSegment& q) {
        float x=cell.center.x-q.midpointX,z=cell.center.z-q.midpointZ;
        float sum=cell.radius+q.halfHorizontal,zz=z*z;
        if(std::fma(x,x,zz)>sum*sum)return false;
        x=cell.center.x-q.start.x;z=cell.center.z-q.start.z;
        float along=std::fma(q.horizontalX,x,q.horizontalZ*z);
        simd::float3 projected={std::fma(along,q.horizontalX,q.start.x),0,
            std::fma(along,q.horizontalZ,q.start.z)};
        float radiusSquared=cell.radius*cell.radius;
        if(squared(projected-cell.center)>radiusSquared)return false;
        if(!(along>=0)) { // bge, with the original unordered fallthrough.
            float startZ=z*z;
            if(!(std::fma(x,x,startZ)<=radiusSquared))return false;
        } else if(!(along<=2.f*q.halfHorizontal)) {
            x=cell.center.x-q.end.x;z=cell.center.z-q.end.z;
            float endZ=z*z;
            if(std::fma(x,x,endZ)>radiusSquared)return false;
        }
        return true;
    }
    void segment(QuadCell& cell,const QuadSegment& q,GridSegmentResults& out) {
        if(q.testCellFootprint&&!intersectsCell(cell,q))return;
        for(auto* entry:cell.objects) {
            if(entry->stamp==stamp)continue;
            entry->stamp=stamp;
            auto& object=*entry->object;
            float radius=object.radius(); // virtual radius BEFORE world-matrix read
            float objectRadiusSquared=radius*radius;
            auto position=object.owner->worldPosition(),delta=position-q.start;
            float key=projection(q.direction,delta);
            if(!(squared(delta)>=objectRadiusSquared)||!(squared(position-q.end)>=objectRadiusSquared)) {
                out.push_back({key,&object});continue;
            }
            if(key<0)continue;
            auto closest=q.direction*key+q.start; // not fused in retail
            if(!(squared(closest-position)>=objectRadiusSquared))out.push_back({key,&object});
        }
        if(cell.children[0])for(auto& child:cell.children)if(child->count)segment(*child,q,out);
    }
    void frustumAll(QuadCell& cell,const QuadCell& selected,GridResults& full,
        GridResults& partial,const GridPredicate& predicate){
        for(auto* entry:cell.objects){
            if(entry->stamp==stamp)continue;
            entry->stamp=stamp;
            auto& object=*entry->object;
            if(!predicate(object))continue;
            if(entry->memberships.size()==1){full.push_back(&object);continue;}
            auto position=object.owner->worldPosition(); // transform getter before radius
            float x=selected.center.x-position.x,z=selected.center.z-position.z;
            float radius=selected.radius+object.radius(),zz=z*z;
            // Original bge selects partial on unordered too. The selected
            // ancestor's sphere is retained throughout the all-visible walk.
            if(!(std::fma(x,x,zz)<radius*radius))partial.push_back(&object);
            else full.push_back(&object);
        }
        if(cell.children[0])for(auto& child:cell.children)if(child->count)frustumAll(*child,selected,full,partial,predicate);
    }
    void frustum(QuadCell& cell,const GridQuadFrustum& q,GridResults& full,
        GridResults& partial,const GridPredicate& predicate){
        auto classification=classifyFrustum(q.planes,simd::float3{cell.center.x,q.cameraY,cell.center.z},cell.radius,true);
        if(classification==FrustumClass::Outside)return;
        if(classification==FrustumClass::Full){frustumAll(cell,cell,full,partial,predicate);return;}
        for(auto* entry:cell.objects){
            if(entry->stamp==stamp)continue;
            entry->stamp=stamp;
            if(predicate(*entry->object))partial.push_back(entry->object);
        }
        if(cell.children[0])for(auto& child:cell.children)if(child->count)frustum(*child,q,full,partial,predicate);
    }
};
QuadSphereGrid::QuadSphereGrid(simd::float3 center,float minimum,float extent):impl(std::make_unique<Impl>()) {
    // Native safety envelope; no replacement geometry or clamped parameters.
    demand(std::isfinite(center.x)&&std::isfinite(center.z)&&std::isfinite(minimum)&&minimum>0&&
        std::isfinite(extent)&&extent>=0,"Invalid quad grid initialization");
    float radius=extent+2.0f,square=radius*radius,halfSquare=.5f*square;
    demand(std::isfinite(halfSquare),"Quad grid radius overflow");
    float root=static_cast<float>(std::sqrt(static_cast<double>(halfSquare)));
    impl->minimumRadius=minimum;
    impl->root=impl->cellAt(nullptr,{center.x,0,center.z},.5f*root,radius);
}
QuadSphereGrid::~QuadSphereGrid()=default;
QuadSphereGrid::Handle QuadSphereGrid::create(GridObject& object,simd::float3 position,float radius) {
    if(position.y==0)return nullptr; // Retail explicit early-out, including -0.
    demand(object.owner&&bool(object.radius),"Quad grid needs live object bounds");
    auto entry=std::make_unique<Entry>();entry->position=position;entry->object=&object;
    if(!impl->insert(*impl->root,*entry,radius))return nullptr;
    auto h=entry.get();impl->entries.emplace(h,std::move(entry));return h;
}
void QuadSphereGrid::destroy(Handle h) {
    auto& entry=impl->checked(h);
    for(auto& membership:entry.memberships) {
        membership.cell->objects.erase(membership.iterator);
        for(auto* cell=membership.cell;cell;cell=cell->parent){
            if(--cell->count==0)cell->children={};
        }
    }
    impl->entries.erase(h);
}
QuadSphereGrid::UpdateResult QuadSphereGrid::update(Handle h,simd::float3 position,float radius) {
    auto& entry=impl->checked(h);auto& object=*entry.object;
    // Threshold uses the LIVE object pose, not the supplied replacement pose.
    if(squared(entry.position-object.owner->worldPosition())<1.0f)return {h,true};
    if(!(radius>=0))radius=object.radius();
    destroy(h);
    return {create(object,position,radius),false};
}
void QuadSphereGrid::query(simd::float3 position,float radius,GridResults& out,const GridPredicate& predicate) {
    clearQuery();appendQuery(position,radius,out,predicate);
}
void QuadSphereGrid::clearQuery(){++impl->stamp;}
void QuadSphereGrid::appendQuery(simd::float3 position,float radius,GridResults& out,const GridPredicate& predicate) {
    impl->query(*impl->root,position,radius,out,predicate);
}
void QuadSphereGrid::querySegment(simd::float3 start,simd::float3 direction,GridSegmentResults& out,VerticalSegmentCells mode) {
    auto q=quadSegment(start,direction,mode);if(!q)return;
    clearQuery();impl->segment(*impl->root,*q,out);
}
void QuadSphereGrid::appendSegment(simd::float3 start,simd::float3 direction,GridSegmentResults& out) {
    auto q=quadSegment(start,direction);if(q)impl->segment(*impl->root,*q,out);
}
void QuadSphereGrid::queryFrustum(const GridQuadFrustum& q,GridResults& full,GridResults& partial,const GridPredicate& predicate){
    demand(bool(predicate),"Frustum visible-bit branch is not admitted");
    clearQuery();impl->frustum(*impl->root,q,full,partial,predicate);
}
size_t QuadSphereGrid::membershipCount(Handle h) const{return impl->checked(h).memberships.size();}
uint32_t QuadSphereGrid::totalMemberships() const{return impl->root->count;}
std::vector<ObjectNode*> originalFlag400SphereObjects(simd::float3 position,float radius,
    const BinSphereNode* binary,QuadSphereGrid& quad,CollisionTraversalContext& context) {
    GridResults roots;auto predicate=[](GridObject& entry){return entry.owner&&(entry.owner->flags&0x400)==0x400;};
    queryBinSphere(binary,position,radius,roots,predicate);quad.query(position,radius,roots,predicate);
    std::vector<ObjectNode*> candidates;for(auto* root:roots){demand(root&&root->owner,"Null object sphere candidate");candidates.push_back(root->owner);}
    const size_t rootCount=candidates.size();
    // ObjectManager0x1a47c4 snapshots the root count, then appends descendants.
    // addChildObjects visits child subtree before the next sibling, skips a
    // disabled child's entire subtree, but recurses past a failed predicate.
    for(size_t i=0;i<rootCount;++i)if(candidates[i]->flags&0x01000000) {
        std::unordered_set<ObjectNode*> seen;
        std::function<void(ObjectNode*,unsigned)> append=[&](ObjectNode* node,unsigned depth) {
            for(;node;node=node->sibling) {
                demand(depth<256&&seen.insert(node).second,"Invalid object sphere child hierarchy");
                if(node->flags&1)continue;
                if(node->flags&0x400)candidates.push_back(node);
                append(node->child(context),depth+1);
            }
        };
        append(candidates[i]->child(context),1);
    }
    return candidates;
}
void queryCollisionSphereGrid(const BinSphereNode* binary,QuadSphereGrid& quad,
    const CollisionCandidateRequest& request,GridResults& out) {
    demand(request.kind==CollisionCandidateRequest::Kind::Sphere,"Segment grid query is not recovered");
    demand(request.requiredFlags&ObjectNode::rootFlag,"Grid descendant expansion is not recovered");
    GridPredicate predicate=[&](GridObject& object){return (object.owner->flags&request.requiredFlags)==request.requiredFlags;};
    out.clear();queryBinSphere(binary,request.origin,request.radius,out,predicate);
    quad.query(request.origin,request.radius,out,predicate);
}
void queryCollisionSegmentGrid(const BinSphereNode* binary,QuadSphereGrid& quad,
    const CollisionCandidateRequest& request,GridResults& out,GridSegmentSortState& state,const GridPredicate& hasGeometry) {
    demand(request.kind==CollisionCandidateRequest::Kind::Segment,"Expected segment grid query");
    demand(bool(hasGeometry),"Missing segment grid geometry lookup");
    GridSegmentResults pairs;
    quad.querySegment(request.origin,request.direction,pairs);
    queryBinSegment(binary,request.origin,request.direction,pairs);
    sortGridSegmentResults(pairs,state);
    out.clear();out.reserve(pairs.size());
    for(const auto& pair:pairs) {
        auto& object=*pair.object;
        if((object.owner->flags&request.requiredFlags)==request.requiredFlags&&hasGeometry(object))out.push_back(&object);
    }
}
}
