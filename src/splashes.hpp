// SPDX-License-Identifier: GPL-3.0-or-later
// Rain splashes and boat wakes (0.18.0). Splashes: little bursts popping on the ground round the eye in
// rain (not on the water, where the rings are), worked out each frame from a fixed set of slots, each
// popping somewhere new every 0.6 s. Wakes: each moving boat's path kept for eight seconds, drawn as foam
// on the water, widening and fading. In the map's space. docs/superpowers/specs/2026-12-06-ios-0180-batch.md
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

namespace bf {
struct SplashLook {static constexpr float reach=14,period=.6f,shown=.35f;};
struct SplashPoint {simd::float3 at;float life;}; // life 0 to 1 through its pop
inline float splashHash(uint32_t a,uint32_t b){
    uint32_t h=a*747796405u+b*2891336453u+12345u;h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;
    return float(h&0xffffff)/16777216.f;
}
inline std::vector<SplashPoint> rainSplashes(simd::float3 eye,double time,float rain,int slots,
                                             const std::function<float(float,float)>& ground,float waterLevel){
    std::vector<SplashPoint> out;
    const int used=int(float(slots)*std::clamp(rain,0.f,1.f));
    for(int i=0;i<used;++i){
        const double t=time/SplashLook::period+splashHash(uint32_t(i),7);
        const auto cycle=uint32_t(int64_t(std::floor(t)));const float phase=float(t-std::floor(t));
        if(phase>=SplashLook::shown)continue;
        const float angle=6.2831853f*splashHash(uint32_t(i),cycle),r=SplashLook::reach*std::sqrt(splashHash(cycle,uint32_t(i)+99));
        const float x=eye.x+r*std::cos(angle),z=eye.z+r*std::sin(angle),y=ground(x,z);
        if(y<=waterLevel)continue;
        out.push_back({simd::float3{x,y,z},phase/SplashLook::shown});
    }
    return out;
}
class BoatWakes {
    struct Trail {uint64_t id;std::vector<std::pair<double,simd::float3>> points;};
    std::vector<Trail> trails;
public:
    static constexpr double keep=8,spacing=.25;static constexpr float startAlpha=.5f,startWidth=2,endWidth=9,moving=2; // m/s
    static constexpr float jump=30; // m: a longer step is a respawn or a jump, and the trail starts again
    struct Piece {simd::float3 a,b;float width,alpha;};
    void add(uint64_t id,simd::float3 at,double time){
        auto it=std::find_if(trails.begin(),trails.end(),[&](const Trail& t){return t.id==id;});
        if(it==trails.end()){trails.push_back({id,{}});it=trails.end()-1;}
        auto& p=it->points;
        if(!p.empty()&&simd_distance(p.back().second,at)>jump)p.clear();
        if(p.size()>=2&&time-p[p.size()-2].first<spacing)p.back()={time,at};else p.push_back({time,at});
        while(!p.empty()&&time-p.front().first>keep)p.erase(p.begin());
    }
    void forget(double time){
        trails.erase(std::remove_if(trails.begin(),trails.end(),[&](const Trail& t){return t.points.empty()||time-t.points.back().first>keep;}),trails.end());
    }
    // Each trail's pieces, oldest first, where the boat was moving.
    std::vector<Piece> pieces(double now) const{
        std::vector<Piece> out;
        for(const auto& t:trails)for(size_t i=0;i+1<t.points.size();++i){
            const auto& [ta,a]=t.points[i];const auto& [tb,b]=t.points[i+1];
            const double age=now-ta;if(age<0||age>keep||tb<=ta)continue;
            const simd::float3 d=b-a;if(std::hypot(d.x,d.z)/float(tb-ta)<moving)continue;
            const float share=float(age/keep);
            out.push_back({a,b,startWidth+(endWidth-startWidth)*share,startAlpha*(1-share)*(1-share)});
        }
        return out;
    }
};
}
