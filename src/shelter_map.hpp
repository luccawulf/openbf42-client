// SPDX-License-Identifier: GPL-3.0-or-later
// Roofs (0.24.0): what stands over each place, seen from above, so no rain or snow falls, splashes or lies
// under a roof, a bridge or a pier. After the cover map of ZaliaS's weather for Battlefield 1943 Reborn
// (D304, MIT), worked out here from the collision shapes of the buildings that never move instead of
// drawn each frame: a square of 384 m round the player, made again on another thread as they move on.
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace bf {
inline constexpr float shelterRange=1023; // metres of height its 16 bits span, from `low` up
inline constexpr float shelterClearance=1.1f; // a roof counts once it is this far over a place (a sloping one isn't its own)
struct ShelterRoofs { // the map's roofs: every triangle of them that isn't a wall, by 64 m squares
    struct Roof {simd::float3 a,b,c;};
    static constexpr float square=64;
    std::vector<Roof> roofs;std::unordered_map<int64_t,std::vector<uint32_t>> squares;
    float low=0; // the lowest height the map keeps
    static int64_t key(int x,int z){return (int64_t(x)<<32)^int64_t(uint32_t(z));}
    void add(simd::float3 a,simd::float3 b,simd::float3 c){
        const simd::float3 u=b-a,v=c-a;const float flat=std::fabs(u.x*v.z-u.z*v.x); // twice its size seen from above
        const simd::float3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
        if(!(flat>.02f)||flat<.2f*std::sqrt(n.x*n.x+n.y*n.y+n.z*n.z))return; // a sliver or a wall
        const auto i=uint32_t(roofs.size());roofs.push_back({a,b,c});
        const int x0=int(std::floor(std::min({a.x,b.x,c.x})/square)),x1=int(std::floor(std::max({a.x,b.x,c.x})/square));
        const int z0=int(std::floor(std::min({a.z,b.z,c.z})/square)),z1=int(std::floor(std::max({a.z,b.z,c.z})/square));
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)squares[key(x,z)].push_back(i);
    }
};
struct ShelterWindow {
    static constexpr int side=512;static constexpr float cell=.75f,size=side*cell,step=96; // made again after this many metres
    simd::float2 corner{0,0};float low=0;
    std::vector<uint16_t> tops; // each cell's highest roof over `low`, 0 where the sky is open
    static uint16_t packed(float top,float low){return uint16_t(std::clamp(std::lround((top-low)/shelterRange*65535.f),1l,65535l));}
    float top(int x,int z) const{const auto v=tops[size_t(z)*side+size_t(x)];return v?low+float(v)/65535.f*shelterRange:-1e9f;}
    bool made() const{return !tops.empty();}
    bool near(float x,float z) const{return made()&&std::fabs(x-corner.x-size/2)<step&&std::fabs(z-corner.y-size/2)<step;}
    // Whether something stands over a place, as the shaders ask it of the nearest cell.
    bool covers(simd::float3 p) const{
        if(!made())return false;
        const int x=int(std::floor((p.x-corner.x)/cell)),z=int(std::floor((p.z-corner.y)/cell));
        return x>=0&&z>=0&&x<side&&z<side&&p.y<top(x,z)-shelterClearance;
    }
    static ShelterWindow round(const ShelterRoofs& r,float x,float z){
        ShelterWindow w;w.low=r.low;w.tops.assign(size_t(side)*side,0);
        w.corner=simd::float2{std::floor(x/cell)*cell-size/2,std::floor(z/cell)*cell-size/2}; // whole cells, so a place keeps its cell
        const int sx0=int(std::floor(w.corner.x/ShelterRoofs::square)),sx1=int(std::floor((w.corner.x+size)/ShelterRoofs::square));
        const int sz0=int(std::floor(w.corner.y/ShelterRoofs::square)),sz1=int(std::floor((w.corner.y+size)/ShelterRoofs::square));
        std::vector<uint32_t> seen;
        for(int sz=sz0;sz<=sz1;++sz)for(int sx=sx0;sx<=sx1;++sx)
            if(const auto found=r.squares.find(ShelterRoofs::key(sx,sz));found!=r.squares.end())seen.insert(seen.end(),found->second.begin(),found->second.end());
        std::sort(seen.begin(),seen.end());seen.erase(std::unique(seen.begin(),seen.end()),seen.end());
        for(auto i:seen)w.lay(r.roofs[i]);
        return w;
    }
    void lay(const ShelterRoofs::Roof& r){ // the cells whose middle lies under it
        auto local=[&](simd::float3 p){return simd::float2{(p.x-corner.x)/cell-.5f,(p.z-corner.y)/cell-.5f};};
        const auto a=local(r.a),b=local(r.b),c=local(r.c);
        const float area=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);if(std::fabs(area)<1e-6f)return;
        const int x0=std::max(0,int(std::ceil(std::min({a.x,b.x,c.x})-.01f))),x1=std::min(side-1,int(std::floor(std::max({a.x,b.x,c.x})+.01f)));
        const int z0=std::max(0,int(std::ceil(std::min({a.y,b.y,c.y})-.01f))),z1=std::min(side-1,int(std::floor(std::max({a.y,b.y,c.y})+.01f)));
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
            const float px=float(x)-a.x,pz=float(z)-a.y;
            const float v=(px*(c.y-a.y)-pz*(c.x-a.x))/area,w=((b.x-a.x)*pz-(b.y-a.y)*px)/area;
            if(v<-.001f||w<-.001f||v+w>1.001f)continue;
            auto& t=tops[size_t(z)*side+size_t(x)];t=std::max(t,packed(r.a.y+(r.b.y-r.a.y)*v+(r.c.y-r.a.y)*w,low));
        }
    }
};
}
