// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_cover_selection.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {namespace {
template<class F,class... A> decltype(auto) call(const F& f,A&&... a){
    demand(bool(f),"Missing original cover-selection provider");return f(std::forward<A>(a)...);
}
struct View {
    const AiFireTargetInformation& value;
    explicit View(const AiFireTargetInformation& v):value(v){demand(bool(v.real)!=bool(v.known),"Cover selection requires one actual Information generation");}
    uint32_t handle()const{return value.real?value.real->handle:value.knownHandle;}
    uint32_t types()const{return value.real?value.real->types:value.known->types();}
    uint32_t flags()const{return value.real?value.real->flags:value.known->flags();}
    int side()const{return value.real?value.real->side:value.known->side();}
    ObjectNode* object()const{return value.real?value.real->object:&value.known->object();}
    V3 position()const{const auto p=value.real?value.real->position():value.known->position();return {p[0],p[1],p[2]};}
    const M4& transformation()const{return value.real?value.real->transformation():value.known->transformation();}
};
float dot(V3 a,V3 b){return std::fma(float(a.z),float(b.z),std::fma(float(a.x),float(b.x),float(a.y*b.y)));}
float length(V3 p){return float(std::sqrt(double(dot(p,p))));}
float horizontalWidth(const GeometryBounds& b){const float x=b.maximum.x-b.minimum.x,z=b.maximum.z-b.minimum.z;return x<z?z:x;}
float clamp01(float v){if(v<0)v=0;if(v>1)v=1;return v;}
V3 normalize(V3 v){
    const float squared=dot(v,v);
    if(std::fabs(squared-1.f)<0x1p-23f)return v;
    if(std::fabs(squared)<0x1p-23f)return {};
    return v*(1.f/float(std::sqrt(double(squared))));
}
AiMapPoint horizontalNormal(V3 v){
    const float squared=std::fma(float(v.x),float(v.x),float(v.z*v.z));
    if(std::fabs(squared-1.f)<0x1p-23f)return {v.x,v.z};
    if(std::fabs(squared)<0x1p-46f)return {0,0};
    const float inverse=1.f/float(std::sqrt(double(squared)));return {v.x*inverse,v.z*inverse};
}
std::pair<AiMapPoint,AiMapPoint> worldBox(const GeometryBounds& b,const M4& transform){
    // OBB 264a38 z-fastest corners, 264ac8 forward transform, then the
    // ordered min/max scans 264e28/264db4. No inverse/hull normalization.
    V3 low{},high{};bool first=true;
    for(unsigned x=0;x<2;++x)for(unsigned y=0;y<2;++y)for(unsigned z=0;z<2;++z){
        const V3 p=originalTransformPoint(transform,V3{x?b.maximum.x:b.minimum.x,y?b.maximum.y:b.minimum.y,z?b.maximum.z:b.minimum.z});
        if(first){low=high=p;first=false;continue;}
        for(unsigned n=0;n<3;++n){if(p[n]<low[n])low[n]=p[n];if(p[n]>high[n])high[n]=p[n];}
    }
    return {{low.x,low.z},{high.x,high.z}};
}
}
bool originalAiCoverCandidate(const AiCoverSelectionInformation& candidate,int side){
    const View v(candidate);const uint32_t types=v.types();
    if(!(types&0x2000u)||!candidate.cover)return false;
    if(types&0x80000u)return true;
    const int candidateSide=v.side();if(candidateSide!=side&&candidateSide!=0)return false;
    return !(types&0x10u)&&!(types&0x40u);
}
void originalAiNearbyCover(std::vector<uint32_t>& output,const AiCoverSelectionServices& s){
    const auto* own=call(s.current);demand(own,"Native guard: getCover dereferences missing own Information");
    if(!own->mobile)return;
    const float radius=call(s.actualMobileProperty).coverSearchRadius;
    for(bool primary:{true,false}){
        const int predicateSide=call(s.side);
        auto predicate=[&](void* info){return originalAiCoverCandidate(call(s.gridInformation,info),predicateSide);};
        // getObjectsWithinRadius resolves current again on BOTH calls.
        const auto* actual=call(s.current);if(!actual)continue;
        const int gridSide=call(s.side);const V3 position=View(*actual).position();
        call(s.grid,0,primary).withinCircle({position.x,position.z},radius,output,predicate);
        call(s.grid,gridSide,primary).withinCircle({position.x,position.z},radius,output,predicate);
    }
}
bool originalAiCoverTraceValidPoint(const AiPathfindingSetup& navigation,int type,AiMapPoint start,AiMapPoint end,AiMapPoint& out){
    demand(type>=0,"Native guard: cover trace indexes invalid search type");
    const auto vehicle=navigation.localVehicle(size_t(type));
    return originalAiMapTraceValidPoint(vehicle.map->level(vehicle.minimumLevel),start,end,out);
}
// BBTakeCover 0x6d5320..0x6d599c. Vehicles project behind the obstacle
// even when it owns portals. Portals change its score, never the destination.
AiGroundCoverChoice originalAiGroundVehicleCover(V3 danger,ObjectNode* excluded,
        const std::function<float(uint32_t)>& orderWeight,const AiCoverSelectionServices& s){
    AiGroundCoverChoice result;const auto* own=call(s.current);
    demand(own&&own->physical&&s.navigation,"Ground vehicle cover requires the driver's physical bounds and map");
    const auto bounds=own->physical->localBounds();const auto center=View(*own).position();
    const float ownWidth=horizontalWidth(bounds),ownHeight=bounds.maximum.y-bounds.minimum.y;
    std::vector<uint32_t> handles;originalAiNearbyCover(handles,s);float best=0;
    for(const auto h:handles){
        const auto* candidate=call(s.resolve,h);
        if(!candidate||!candidate->physical||!candidate->cover)continue;
        const View v(*candidate);if((v.flags()&3)!=3||v.object()==excluded)continue;
        const V3 position=v.position(),away=normalize(position-danger);
        const V3 near=position+away*(.75f*candidate->physical->radius());
        const V3 far=position+away*(3.f*candidate->physical->radius());
        AiMapPoint point{};
        if(!originalAiCoverTraceValidPoint(*s.navigation,call(s.actualMobileProperty).vehicleNumber,
                {near.x,near.z},{far.x,far.z},point))continue;
        const auto box=candidate->physical->localBounds();
        const float width=clamp01(.2f*(horizontalWidth(box)/ownWidth));
        const float height=clamp01(.5f*((box.maximum.y-box.minimum.y)/ownHeight));
        float denominator=std::fma(.75f,height,.25f*width)*length(position-center);
        if(candidate->cover->portalCount())denominator*=.1f;
        const float score=(candidate->cover->shared().coverValue()/denominator)*orderWeight(h);
        if(score>best){
            best=score;result.handle=h;result.point={point[0],0,point[1]};result.multiplier*=1.3f;
        }else if(score>0)result.multiplier*=std::fma(.3f,score/best,1.f);
    }
    return result;
}
bool originalAiCoverStrategicIntersection(AiMapPoint a,AiMapPoint b,AiMapPoint c,AiMapPoint d){
    // 6081f4 is not a conventional two-axis rectangle overlap test. When one
    // X interval is strictly inside the other it returns immediately, even
    // for disjoint Z intervals. Branches below preserve unordered CR behavior.
    if(b[0]<d[0]){
        if(b[0]<c[0])return false;
        if(b[0]!=c[0]&&!(a[0]<c[0]))return true;
    }else{
        if(b[0]!=d[0]){
            if(a[0]>d[0])return false;
            if(a[0]!=d[0]&&a[0]<c[0])return true;
        }
    }
    if(b[1]<d[1])return !(b[1]<c[1]);
    return b[1]==d[1]||!(a[1]>d[1]);
}
bool originalAiSelectCoverObject(V3 danger,const AiFireTargetInformation* excluded,
    bool allowTowardDanger,bool useAssignedArea,uint8_t behavior,
    uint32_t& selected,V3& point,float& rawDot,float& multiplier,const AiCoverSelectionServices& s){
    const auto* own=call(s.current);demand(own&&own->physical,"Native guard: cover selection dereferences missing own Physical");
    const View self(*own);const auto bounds=call(own->physical->localBounds);
    const float ownWidth=horizontalWidth(bounds),ownHeight=bounds.maximum.y-bounds.minimum.y;
    const auto* assigned=call(s.assignedArea);
    multiplier=1;selected=UINT32_MAX;float best=0;
    std::vector<uint32_t> candidates;originalAiNearbyCover(candidates,s);
    for(uint32_t handle:candidates){
        const auto* candidate=call(s.resolve,handle);
        // Retail reads AIObject/IObjectTemplate before its null test. Do not
        // turn this undefined stale branch into a successful skip.
        demand(candidate,"Native guard: cover candidate generation disappeared");const View seen(*candidate);
        demand(seen.handle()==handle&&seen.object(),"Cover candidate resolves another generation/object");
        (void)call(candidate->objectTemplateName);
        if(!(seen.flags()&1u)||!(seen.flags()&2u)||!candidate->physical||!candidate->cover)continue;
        if(excluded&&View(*excluded).object()==seen.object())continue;
        demand(&candidate->cover->owner()==seen.object(),"Cover runtime belongs to another AIObject");
        const auto& cover=*candidate->cover;const V3 location=seen.position();
        const V3 dangerDelta=danger-self.position(),coverDelta=location-self.position();
        const float dangerDistance=length(dangerDelta),distance=length(coverDelta),projection=dot(dangerDelta,coverDelta);
        if(!allowTowardDanger&&projection/distance>.5f*dangerDistance)continue;
        bool portalSuccess=false;V3 destination{};
        auto trace=[&](AiMapPoint a,AiMapPoint b){
            demand(own->mobile.has_value(),"Native guard: cover trace dereferences missing own Mobile");
            const int search=call(s.actualMobileProperty).vehicleNumber;
            demand(s.navigation,"Cover selection requires actual loaded navigation");AiMapPoint result{0,0};
            if(!originalAiCoverTraceValidPoint(*s.navigation,search,a,b,result))return false;
            destination={result[0],0,result[1]};return true;
        };
        if(cover.portalCount()!=0){
            const M4& transform=seen.transformation();
            for(uint32_t p=0;p<cover.portalCount();++p){
                const V3 normal=cover.portalNormal(p),center=cover.portalCenter(p);
                const auto direction=horizontalNormal(-originalTransformDirection(transform,normal));
                const V3 world=originalTransformPoint(transform,center);
                AiMapPoint near{world.x+direction[0]*.5f,world.z+direction[1]*.5f};
                AiMapPoint far{world.x+direction[0]*2.f,world.z+direction[1]*2.f};
                if(trace(near,far)){portalSuccess=true;break;}
            }
        }
        float factor=float(cover.portalCount()+uint32_t(1)),areaFactor=1;
        if(!portalSuccess){
            const V3 direction=normalize(location-danger);
            const V3 near=location+direction*(.75f*call(candidate->physical->radius));
            const V3 far=location+direction*(2.f*call(candidate->physical->radius));
            if(!trace({near.x,near.z},{far.x,far.z}))continue;
            const auto box=call(candidate->physical->localBounds);
            const float width=clamp01(.2f*(horizontalWidth(box)/ownWidth));
            const float height=clamp01(.5f*((box.maximum.y-box.minimum.y)/ownHeight));
            factor=std::fma(.75f,height,.25f*width);
            if(useAssignedArea&&assigned){
                const int side=call(s.side);demand(side==1||side==2,"Native guard: strategic cover side array index");
                const auto center=assigned->sidePosition[size_t(side-1)],low=assigned->corner;
                const AiMapPoint high{center[0]+(center[0]-low[0]),center[1]+(center[1]-low[1])};
                const auto objectBox=worldBox(box,seen.transformation());
                if(!originalAiCoverStrategicIntersection(low,high,objectBox.first,objectBox.second))areaFactor=0;
            }
        }
        const float finalDistance=length(seen.position()-self.position());
        float score=areaFactor*((factor*cover.shared().coverValue())/finalDistance);
        if(call(s.isOrderedObject,handle,behavior))score*=call(s.orderedMemoryFactor);
        // ble tests !CR.GT, including unordered: NaN never becomes a winner.
        if(score>best){best=score;selected=handle;point=destination;rawDot=projection;multiplier*=1.3f;}
        else if(score>0)multiplier*=std::fma(.3f,score/best,1.f);
    }
    return selected!=UINT32_MAX;
}
}
