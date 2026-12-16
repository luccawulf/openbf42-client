// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "particle_effects.hpp"

namespace bf::ce {
// The installed effect sheet is decoded to top-left texture memory. The
// original procedural UVs count 64x48 frames upward from the lower edge.
inline V2 effectTileOrigin(unsigned tile){
    return {float(tile%4)*.25f,1.f-float(tile/4+1)*.1875f};
}
// 44e9a0 creates type-one BSmoke after each nearby helicopter rocket step.
struct RocketSmoke {
    static constexpr unsigned lifetime=72;
    // 44fa30 uses the same particle project update as rocket smoke. The
    // visible flame changes gravity each tick; its invisible hit point does not.
    uint64_t start,updated;
    V3 center,speed; // position in metres, velocity in original units per tick
    enum class Kind { Rocket,Flame,AfterSmoke,HandFlame,Gas,HullHaze,HullSmoke,HullFire,WaterSpray,WaterMark };
    Kind kind=Kind::Rocket;
    float hullAlpha=1,hullRadius=.5f,hullGrowth=1.04f;
    unsigned hullLife=36;
    bool hull()const{return kind==Kind::HullHaze||kind==Kind::HullSmoke||kind==Kind::HullFire;}
    bool flame()const{return kind==Kind::Flame||kind==Kind::HandFlame;}
    unsigned duration()const{return kind==Kind::WaterMark?72:kind==Kind::WaterSpray||hull()?hullLife:kind==Kind::Rocket?72:flame()?(kind==Kind::HandFlame?16:36)+10*(start&1):36;}
    void advance(uint64_t now){
        if(kind==Kind::WaterMark){updated=now;return;}
        while(updated<now&&updated-start<duration()){
            const V3 along={0,0,speed.z},side=speed-along;
            const float gravity=kind==Kind::WaterSpray?1.f:hull()?-.3f-(kind==Kind::HullFire?.02f*float(updated-start):0.f):flame()?.28f-.02f*float(updated-start):-.1f;
            const V3 acceleration=V3{0,-.11117316782474518f*gravity,0}-
                .006f*(along*simd_length(along)+side*simd_length(side));
            center+=.1f*(speed+.5f*acceleration);
            speed+=acceleration;
            ++updated;
        }
    }
    void append(std::vector<ParticleSprite>& out,const M4& camera,uint64_t now)const{
        if(now<start||now-start>=duration())return;
        ParticleSprite s;
        s.viewDepth=simd_dot(center-camera.columns[3].xyz,camera.columns[2].xyz);
        if(s.viewDepth<=0)return;
        const auto age=unsigned(now-start);
        if(kind==Kind::WaterMark){
            const float r=hullRadius*std::pow(1.03f,int(age));
            s.center=center;s.texture="ceripple";s.additive=true;s.horizontal=true;s.color.w=254.f/255;
            s.offsets={V2{-r,r},V2{r,r},V2{r,-r},V2{-r,-r}};
            s.uv={V2{0,0},V2{1,0},V2{1,1},V2{0,1}};out.push_back(std::move(s));return;
        }
        const bool atlas=kind==Kind::WaterSpray||flame()||kind==Kind::Gas||kind==Kind::HullHaze||kind==Kind::HullFire;
        const float size=kind==Kind::WaterSpray?hullRadius*std::pow(hullGrowth,int(age)):hull()?hullRadius*std::pow(hullGrowth,int(age)+int(kind==Kind::HullFire)):kind==Kind::Gas?.3f*std::pow(1.07f,int(age)+1):
                         flame()?.2f*std::pow(kind==Kind::HandFlame?1.1f:1.06f,int(age)+1):
                             (kind==Kind::AfterSmoke?2.f:1.2f)*std::pow(1.01f,int(age));
        const float angle=(start%2?1.f:-1.f)*float(start%10)*.25f+.02f*(age+unsigned(atlas));
        const V2 right={std::cos(angle)*size,std::sin(angle)*size},up={-right.y,right.x};
        s.center=center;s.texture=atlas?"ceblast_smoke":"cetrail_smoke";
        if(kind==Kind::Gas)s.color={0,1,0,1};
        if(kind==Kind::WaterSpray)s.color={192.f/255,192.f/255,1,1};
        s.color.w=std::min(1.f,2.f*(1.f-float(age)/duration()))*(kind==Kind::WaterSpray?.5f:hull()?hullAlpha:kind==Kind::Gas?.2f:flame()?.75f:1.f)*254.f/255;
        s.offsets={up-right,up+right,right-up,-right-up};
        s.uv={V2{0,0},V2{1,0},V2{1,1},V2{0,1}};
        if(atlas){
            const auto tile=(start%3)+5;
            const auto origin=effectTileOrigin(unsigned(tile));
            for(auto& uv:s.uv)uv=origin+uv*V2{.25f,.1875f};
            if(kind==Kind::HullHaze||kind==Kind::WaterSpray){
                s.uv={V2{.75f,0},V2{.99f,0},V2{.99f,.1796875f},V2{.75f,.1796875f}};
            }
            // 430800 passes material 0x805 for the RGB-only flame/gas
            // sheet. Black texels contribute no light to the destination.
            s.additive=true;
        }
        out.push_back(std::move(s));
    }
};
inline void appendQuad(std::vector<ParticleSprite>& out,const M4& camera,const char* texture,V3 p,float halfSize,simd::float4 color,
                    float u,float v,float width,float height){
    const float depth=simd_dot(p-camera.columns[3].xyz,camera.columns[2].xyz);
    if(depth<=0)return;
    ParticleSprite sprite;
    sprite.texture=texture;sprite.center=p;sprite.color=color;sprite.viewDepth=depth;sprite.additive=true;
    sprite.uv={V2{u,v},V2{u+width,v},V2{u+width,v+height},V2{u,v+height}};
    sprite.offsets={V2{-halfSize,halfSize},V2{halfSize,halfSize},V2{halfSize,-halfSize},V2{-halfSize,-halfSize}};
    out.push_back(std::move(sprite));
}
struct BlastSprites {
    uint64_t start;
    V3 center,smokeCenter;
    bool hull=false;
    unsigned duration()const{return hull?72:lifetime;}
    static constexpr unsigned lifetime=46; // last smoke starts at tick 16 and lives for 30
    void append(std::vector<ParticleSprite>& out,const M4& camera,uint64_t now) const {
        if(now<start||now-start>=duration())return;
        const unsigned age=unsigned(now-start);
        if(hull){
            const float fade=std::min(1.f,2.f*(1.f-float(age)/72));
            appendQuad(out,camera,"ceblast_flash",center,age?(15+7.5f*age)*.1f:6.f,
                       simd::float4{1,225.f/255,192.f/255,fade*254.f/255},0,0,1,1);
        }
        // 435230 uses 20 at construction; callback 435320 uses 15+7.5*age
        // and fades the material's 254 alpha over the final half of its life.
        if(age<14){
            const float alpha=254.f/255*std::min(1.f,2.f*(1.f-float(age)/14));
            appendQuad(out,camera,"ceblast_flash",center,age?(15+7.5f*age)*.1f:2.f,simd::float4{1,200.f/255,128.f/255,alpha},0,0,1,1);
        }
        // 435c80 schedules three 431ba0 callbacks. 431bc0 advances a
        // 64x48 tile in the 256x256 atlas every other CE tick.
        for(unsigned i=0;i<3;++i){
            if(age<i*8||age>=i*8+30)continue;
            const unsigned local=age-i*8,frame=local/2;
            const float radius=4.f/(float(i)+1.5f)*std::pow(1.02f,int(local)+1);
            const auto origin=effectTileOrigin(frame);
            appendQuad(out,camera,"ceblast_smoke",smokeCenter+V3{0,float(i),0},radius,simd::float4{1,1,1,254.f/255},
                       origin.x,origin.y,.25f,.1875f);
        }
    }
};
}
