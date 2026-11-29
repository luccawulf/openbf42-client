// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "particle_effects.hpp"
#include "terrain.hpp"
#include <algorithm>
#include <cmath>

namespace bf {
struct SurfaceWashProfile {float ceiling=0,radius=0,aft=0;};

// A presentation-only local mod effect. Its random stream is independent of
// game physics and replay. Detached puffs continue after their source moves.
class AircraftSurfaceWash {
    struct Puff {V3 center,velocity;float age,life,radius,alpha;bool spray;};
    std::vector<Puff> puffs;
    std::map<size_t,float> carry;
    uint32_t randomState=0x37ac516b;
    float random(){
        randomState=randomState*1664525u+1013904223u;
        return float(randomState>>8)*(1.f/16777216.f);
    }
public:
    static constexpr auto textureKey="openbf42/surface-wash";
    static Image texture(){
        constexpr unsigned n=64;Image image{n,n,Bytes(n*n*4,255)};
        for(unsigned y=0;y<n;++y)for(unsigned x=0;x<n;++x){
            const float u=(2*x+1.f)/n-1,v=(2*y+1.f)/n-1;
            float cloud=std::max(0.f,1-u*u-v*v);
            float noise=.75f+.13f*std::sin(8*u+3*std::sin(5*v))+.10f*std::cos(13*v-6*u);
            image.rgba[(y*n+x)*4+3]=uint8_t(255*cloud*cloud*noise);
        }
        return image;
    }
    void clear(){puffs.clear();carry.clear();}
    void advance(float dt){
        for(auto& p:puffs){p.age+=dt;p.center+=p.velocity*dt;}
        puffs.erase(std::remove_if(puffs.begin(),puffs.end(),[](const auto& p){return p.age>=p.life;}),puffs.end());
    }
    void emit(size_t id,const SurfaceWashProfile& profile,const M4& pose,V3 velocity,float rpm,float dt,const Terrain& terrain){
        if(profile.ceiling<=0||profile.radius<=0||rpm<=.08f)return;
        const auto point=pose.columns[3].xyz-pose.columns[2].xyz*profile.aft;
        auto height=[&](V3 p){return terrain.facetedCollisionSurfaceAt(p.x,p.z).height;};
        const float ground=height(point);
        const float top=terrain.waterLevel!=0?std::max(ground,terrain.waterLevel):ground;
        const float altitude=point.y-top;
        if(altitude < -1||altitude>=profile.ceiling)return;
        const float strength=std::min(1.f,rpm)*std::clamp(1-altitude/profile.ceiling,0.f,1.f);
        auto& count=carry[id];count+=dt*strength*38;
        const int release=int(count);count-=release;
        for(int i=0;i<release&&puffs.size()<768;++i){
            const float angle=random()*6.2831853f;
            const V3 spread={std::sin(angle),0,std::cos(angle)};
            auto p=point+spread*(profile.radius*(.2f+.8f*random()));
            const float floor=height(p);const bool spray=terrain.waterLevel!=0&&floor<terrain.waterLevel;
            p.y=(spray?terrain.waterLevel:floor)+.25f;
            const float radius=(spray?.55f:1.1f)+random()*.9f;
            const float life=(spray?.65f:1.1f)+random()*.65f;
            V3 drift=spread*((1+strength)*2.6f)+V3{velocity.x,0,velocity.z}*.055f;
            drift.y=(spray?1.4f:.8f)+random();
            puffs.push_back({p,drift,0,life,radius,.22f+.4f*strength,spray});
        }
    }
    void appendSprites(std::vector<ParticleSprite>& sprites,const M4& camera)const{
        const auto prior=sprites.size();
        for(const auto& p:puffs){
            const float depth=simd::dot(p.center-camera.columns[3].xyz,camera.columns[2].xyz);
            if(depth<=0)continue;
            const float t=p.age/p.life;
            const float alpha=p.alpha*std::min(t*10,1.f)*(1-t)*(1-t);
            const float radius=p.radius*(.65f+t*1.8f);
            ParticleSprite s;s.texture=textureKey;s.center=p.center;s.viewDepth=depth;
            s.color=p.spray?simd::float4{.73f,.83f,.84f,alpha}:simd::float4{.65f,.55f,.42f,alpha};
            const float y=radius*(p.spray?.72f:.83f);
            s.offsets={V2{-radius,y},V2{radius,y},V2{radius,-y},V2{-radius,-y}};
            s.uv=originalParticleUV(0,0);sprites.push_back(std::move(s));
        }
        if(sprites.size()!=prior)
            std::stable_sort(sprites.begin(),sprites.end(),[](const auto& a,const auto& b){return a.viewDepth>b.viewDepth;});
    }
};
}
