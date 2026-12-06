// SPDX-License-Identifier: GPL-3.0-or-later
// Explosion flashes and shake (0.18.0): each explosion effect the game starts (ParticleEffects::start)
// is noted here; the renderer lights the surfaces round the four nearest for a third of a second
// (worldFog, by day too) and shakes the view a little for close ones, as close thunder does.
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <mutex>
#include <string>
#include <vector>

namespace bf {
// The game's explosion effects: e_Exp... (e_ExpGrenade, e_ExpTank...) or anything named an explosion.
inline bool isExplosionEffect(const std::string& name){
    std::string n=name;for(auto& c:n)c=char(std::tolower(static_cast<unsigned char>(c)));
    if(n.rfind("e_exp",0)==0&&n.rfind("e_exh",0)!=0)return n.size()>5&&n.rfind("e_exhaust",0)!=0;
    return n.find("explosion")!=std::string::npos;
}
struct ExplosionFlashes {
    static constexpr double flashSeconds=.35,shakeSeconds=.5;static constexpr float shakeReach=60,flashReach=300; // m
    struct Lit {simd::float3 position;float strength;};
    struct Seen {simd::float3 position;double time;};
    std::vector<Seen> seen;std::mutex lock;
    void add(simd::float3 position,double time){
        std::lock_guard<std::mutex> hold(lock);
        seen.erase(std::remove_if(seen.begin(),seen.end(),[&](const Seen& s){return time-s.time>1;}),seen.end());
        if(seen.size()<64)seen.push_back({position,time});
    }
    // The four nearest still flashing within 300 m, nearest first, strength 1 fading to 0.
    std::vector<Lit> lit(double now,simd::float3 eye){
        std::lock_guard<std::mutex> hold(lock);std::vector<Lit> out;
        for(const auto& s:seen){const double age=now-s.time;if(age<0||age>=flashSeconds||simd_distance(s.position,eye)>flashReach)continue;const float t=float(1-age/flashSeconds);out.push_back({s.position,t*t});}
        std::sort(out.begin(),out.end(),[&](const Lit& a,const Lit& b){return simd_distance_squared(a.position,eye)<simd_distance_squared(b.position,eye);});
        if(out.size()>4)out.resize(4);
        return out;
    }
    // The view's shake (0 to 1) from the strongest close one.
    float shake(double now,simd::float3 eye){
        std::lock_guard<std::mutex> hold(lock);float most=0;
        for(const auto& s:seen){
            const double age=now-s.time;const float d=simd_distance(s.position,eye);
            if(age<0||age>=shakeSeconds||d>=shakeReach)continue;
            most=std::max(most,(1-d/shakeReach)*float(1-age/shakeSeconds));
        }
        return most;
    }
};
inline ExplosionFlashes& explosionFlashes(){static ExplosionFlashes f;return f;}
inline double explosionClock(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
}
