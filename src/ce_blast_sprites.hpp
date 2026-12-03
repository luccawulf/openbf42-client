// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "particle_effects.hpp"

namespace bf::ce {
// 44e9a0 creates type-one BSmoke after each nearby helicopter rocket step.
struct RocketSmoke {
    static constexpr unsigned lifetime=72;
    uint64_t start,updated;
    V3 center,speed; // position in metres, velocity in original units per tick
    void advance(uint64_t now){
        while(updated<now&&updated-start<lifetime){
            const V3 along={0,0,speed.z},side=speed-along;
            const V3 acceleration=V3{0,.11117316782474518f*.1f,0}-
                .006f*(along*simd_length(along)+side*simd_length(side));
            center+=.1f*(speed+.5f*acceleration);
            speed+=acceleration;
            ++updated;
        }
    }
    void append(std::vector<ParticleSprite>& out,const M4& camera,uint64_t now)const{
        if(now<start||now-start>=lifetime)return;
        ParticleSprite s;
        s.viewDepth=simd_dot(center-camera.columns[3].xyz,camera.columns[2].xyz);
        if(s.viewDepth<=0)return;
        const auto age=unsigned(now-start);
        const float size=1.2f*std::pow(1.01f,int(age));
        const float angle=(start%2?1.f:-1.f)*float(start%10)*.25f+.02f*age;
        const V2 right={std::cos(angle)*size,std::sin(angle)*size},up={-right.y,right.x};
        s.center=center;s.texture="cetrail_smoke";
        s.color.w=std::min(1.f,2.f*(1.f-float(age)/lifetime))*254.f/255;
        s.offsets={up-right,up+right,right-up,-right-up};
        s.uv={V2{0,0},V2{1,0},V2{1,1},V2{0,1}};
        out.push_back(std::move(s));
    }
};
struct BlastSprites {
    uint64_t start;
    V3 center,smokeCenter;
    static constexpr unsigned lifetime=46; // last smoke starts at tick 16 and lives for 30
    void append(std::vector<ParticleSprite>& out,const M4& camera,uint64_t now) const {
        if(now<start||now-start>=lifetime)return;
        const unsigned age=unsigned(now-start);
        auto appendQuad=[&](const char* texture,V3 p,float halfSize,simd::float4 color,
                            float u,float v,float width,float height){
            const float depth=simd_dot(p-camera.columns[3].xyz,camera.columns[2].xyz);
            if(depth<=0)return;
            ParticleSprite sprite;
            sprite.texture=texture;sprite.center=p;sprite.color=color;sprite.viewDepth=depth;sprite.additive=true;
            sprite.uv={V2{u,v},V2{u+width,v},V2{u+width,v+height},V2{u,v+height}};
            sprite.offsets={V2{-halfSize,halfSize},V2{halfSize,halfSize},V2{halfSize,-halfSize},V2{-halfSize,-halfSize}};
            out.push_back(std::move(sprite));
        };
        // 435230 uses 20 at construction; callback 435320 uses 15+7.5*age
        // and fades the material's 254 alpha over the final half of its life.
        if(age<14){
            const float alpha=254.f/255*std::min(1.f,2.f*(1.f-float(age)/14));
            appendQuad("ceblast_flash",center,age?(15+7.5f*age)*.1f:2.f,simd::float4{1,200.f/255,128.f/255,alpha},0,0,1,1);
        }
        // 435c80 schedules three 431ba0 callbacks. 431bc0 advances a
        // 64x48 tile in the 256x256 atlas every other CE tick.
        for(unsigned i=0;i<3;++i){
            if(age<i*8||age>=i*8+30)continue;
            const unsigned local=age-i*8,frame=local/2;
            const float radius=4.f/(float(i)+1.5f)*std::pow(1.02f,int(local)+1);
            appendQuad("ceblast_smoke",smokeCenter+V3{0,float(i),0},radius,simd::float4{1,1,1,254.f/255},
                       (frame%4)*.25f,(frame/4)*.1875f,.25f,.1875f);
        }
    }
};
}
