// SPDX-License-Identifier: GPL-3.0-or-later
#include "explosion_queries.hpp"
#include "mesh_landscape.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#pragma STDC FP_CONTRACT OFF
namespace bf {
using V3=simd::float3;
namespace {
float dot(V3 a,V3 b){return std::fma(a.z,b.z,std::fma(a.x,b.x,a.y*b.y));}
V3 cross(V3 a,V3 b){return {std::fma(a.y,b.z,-(a.z*b.y)),std::fma(a.z,b.x,-(a.x*b.z)),std::fma(a.x,b.y,-(a.y*b.x))};}
V3 normalized(V3 v) {
    float square=dot(v,v);constexpr float epsilon=std::numeric_limits<float>::epsilon();
    if(std::fabs(square-1)<epsilon)return v;
    if(std::fabs(square)<epsilon)return {0,0,0};
    return v*(1.f/float(std::sqrt(double(square))));
}
void validate(const Terrain& t,V3 p,V3 e,V3 d) {
    demand(t.side>=2&&t.side<=4096&&!(t.side&(t.side-1))&&t.heightSamples.size()==size_t(t.side)*t.side,
        "Unsupported original blast heightmap");
    for(auto v:{p,e,d})for(unsigned i=0;i<3;++i)demand(std::isfinite(v[i]),"Nonfinite blast terrain ray");
    for(unsigned i:{0u,2u})demand(double(p[i])>-2147480000.0&&double(p[i])<2147480000.0,
        "Blast terrain ray coordinate overflow");
}
float height(const Terrain& t,int x,int z) {
    return float(t.heightSamples[(uint32_t(z)&(t.side-1))*t.side+(uint32_t(x)&(t.side-1))]);
}
std::optional<V3> plane(V3 start,V3 direction,V3 a,V3 b,V3 c) {
    // 0x307d94: the exact fused cross/dot, one-sided plane and strict t>0.
    auto normal=normalized(cross(b-a,c-a));float denominator=dot(normal,direction);
    if(denominator==0||double(denominator)>0)return {};
    float offset=-dot(normal,a),distance=-float(offset+dot(normal,start))/denominator;
    if(double(distance)<=0)return {};
    return V3{std::fma(distance,direction.x,start.x),std::fma(distance,direction.y,start.y),std::fma(distance,direction.z,start.z)};
}
std::optional<V3> cell(const Terrain& t,int x,int z,V3 start,V3 direction) {
    const V3 a{float(x),height(t,x,z),float(z)},c{float(x),height(t,x,z+1),float(z+1)};
    const V3 b{float(x+1),height(t,x+1,z),float(z)},d{float(x+1),height(t,x+1,z+1),float(z+1)};
    auto inside=[&](const std::optional<V3>& hit,bool first,bool odd) {
        if(!hit)return false;
        double u=float(hit->x-float(x)),v=float(hit->z-float(z));
        if(u<0||u>1||v<0||v>1)return false;
        return odd?(first?u<=1.0-v:u>=1.0-v):(first?u<=v:u>=v);
    };
    bool odd=(uint32_t(x)^uint32_t(z))&1;
    auto hit=odd?plane(start,direction,a,c,b):plane(start,direction,a,c,d);
    if(inside(hit,true,odd))return hit;
    hit=odd?plane(start,direction,b,c,d):plane(start,direction,a,d,b);
    return inside(hit,false,odd)?hit:std::optional<V3>{};
}
}
std::optional<V3> originalHeightMapRay(const Terrain& t,V3 start,V3 end,V3 direction) {
    validate(t,start,end,direction);
    const float endY=start.y+direction.y;
    const float low=std::max(std::min(start.y,endY),0.f),high=std::min(std::max(start.y,endY),65535.f);
    float dx=end.x-start.x,dz=end.z-start.z,ax=std::fabs(dx),az=std::fabs(dz);
    int x=int(std::floor(double(start.x))),z=int(std::floor(double(start.z)));
    float ux=start.x-float(x),uz=start.z-float(z);
    if(ax==0&&az==0)return cell(t,x,z,start,direction);
    const bool xMajor=ax>az;
    const float major=xMajor?dx:dz,minor=xMajor?dz:dx;
    const float u=xMajor?ux:uz,v=xMajor?uz:ux;
    const float ratio=std::fabs(minor/major);
    float error;
    if(major>=0) {
        if(minor>=0)error=std::fma(ratio,1.f-u,v)-1.f;
        else error=-std::fma(-ratio,1.f-u,v);
    }else {
        if(minor>=0) {
            float sum=std::fma(ratio,u,v);
            // X-major negative branch subtracts the double constant one.
            error=xMajor?float(double(sum)-1.0):sum-1.f;
        }else error=-std::fma(-ratio,u,v);
    }
    float rise=(end.y-start.y)/(xMajor?ax:az);
    float y=std::fma(-(major>=0?u:1.f-u),rise,start.y),nextY=y+rise;
    int stepX=dx>=0?1:-1,stepZ=dz>=0?1:-1;
    auto inBounds=[&](int n){return n>=0&&n<=int(t.side)-1;};
    auto possible=[&](float minimum)->std::optional<V3>{
        if(minimum<=height(t,x,z)||minimum<=height(t,x+1,z)||minimum<=height(t,x,z+1)||minimum<=height(t,x+1,z+1))
            return cell(t,x,z,start,direction);
        return {};
    };
    constexpr float epsilon=std::numeric_limits<float>::epsilon();
    for(;;) {
        float minimum=std::min(y,nextY);
        if(auto hit=possible(minimum))return hit;
        if(error>epsilon) {
            if(xMajor)z+=stepZ;else x+=stepX;
            if(!inBounds(xMajor?z:x))return {};
            if(auto hit=possible(minimum))return hit;
            error-=1.f;
        }else if(error>-epsilon) {
            // Corner crossings skip the second-cell test, exactly as retail.
            if(xMajor)z+=stepZ;else x+=stepX;
            error-=1.f;
        }
        if(xMajor)x+=stepX;else z+=stepZ;
        error+=ratio;y=nextY;nextY+=rise;
        if(y<low||y>high||!inBounds(x)||!inBounds(z))return {};
    }
}
bool originalExplosionTerrainBlocked(const Terrain& t,V3 explosion,V3 start,V3 direction) {
    if(t.landscape)return bool(t.landscape->intersect(start,direction));
    demand(t.side>=2&&t.side<=4096&&std::isfinite(t.worldSize)&&t.worldSize>=t.side&&t.worldSize<=100000&&t.worldSize==std::floor(t.worldSize)&&
        std::isfinite(t.yScale)&&t.yScale>0&&t.yScale<=1000,"Unsupported original blast terrain scale");
    // PatchTerrain 0x2e88a0 takes world start/end and divides by its actual
    // init scales. It does not substitute the configured sea-floor height.
    float horizontal=float(uint32_t(t.worldSize)/t.side),inverse=1.f/horizontal,vertical=t.yScale*.00390625f;
    auto end=start+direction;
    V3 rawStart{start.x*inverse,start.y/vertical,start.z*inverse};
    V3 rawEnd{end.x*inverse,end.y/vertical,end.z*inverse};
    V3 rawDirection{direction.x*inverse,direction.y/vertical,direction.z*inverse};
    auto hit=originalHeightMapRay(t,rawStart,rawEnd,rawDirection);if(!hit)return false;
    V3 point{hit->x*horizontal,hit->y*vertical,hit->z*horizontal};
    auto normal=t.collisionNormalAt(point.x,point.z);
    // Preserve the original matrix translation term (0x2e8a20..0x2e8adc),
    // including when the caller reverses the sample ray. No t<=1 is inserted.
    float distance=dot(normal,(end-point)-explosion);
    float speed=dot(direction,normal);
    return double(speed)<-1e-5&&distance<=0;
}
}
