// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "binary.hpp"
#include <array>
#include <simd/simd.h>

namespace bf {
class MapPrecipitation {
    struct Drop {
        simd::float3 world{};
        simd::float2 previous{};
        bool alive=false,projected=false;
    };
public:
    struct Vertex { simd::float4 position,color,uv; };
    explicit MapPrecipitation(const Bytes& description){
        Reader r{description};
        demand(r.u32()==0x43455250&&r.u32()==1,"Invalid precipitation description");
        mode=r.u32();
        demand(mode==1||mode==2,"Unsupported precipitation type");
        drops.resize(r.count(16384));
        scale=r.f32();
        demand(!drops.empty()&&scale>0,"Invalid precipitation point cloud");
        for(float& value:frequency)value=r.f32();
        demand(r.p==description.size(),"Unexpected precipitation data");
        uint32_t state=0x1267;
        for(auto& value:table){
            state=state*214013u+2531011u;
            value=(state>>16)&32767;
        }
        vertices.reserve(drops.size()*(mode==2?3:6));
    }

    // The weather mesh follows the camera's translation. Keeping drops in
    // world coordinates also preserves parallax between two rendered frames.
    const std::vector<Vertex>& frame(double seconds,const simd::float4x4& camera,
            const simd::float4x4& projection,float width,float height){
        if(haveFrame&&seconds==lastTime&&width==lastWidth&&height==lastHeight&&
           std::memcmp(&camera,&lastCamera,sizeof(camera))==0&&
           std::memcmp(&projection,&lastProjection,sizeof(projection))==0)return vertices;
        const float delta=haveFrame?float(std::max(0.,seconds-lastTime)):0.f;
        lastTime=seconds;lastWidth=width;lastHeight=height;lastCamera=camera;lastProjection=projection;haveFrame=true;
        vertices.clear();
        const simd::float2 viewport={width,height};
        const auto eye=camera.columns[3].xyz;
        std::array<simd::float3,16> motion;
        for(size_t i=0;i<motion.size();++i){
            const float wobble=mode==2?1.1f:.1f;
            motion[i]=simd::float3{
                10.f+wobble*std::sin(float(seconds)*frequency[i]),
                -(3.f+std::sin(float(seconds)*frequency[(i+1)%16]))*(mode==2?100.f:2.575f),
                40.f+wobble*std::sin(float(seconds)*frequency[(i+2)%16])
            }*(scale*delta);
        }
        for(size_t i=0;i<drops.size();++i){
            auto& drop=drops[i];
            const auto relative=drop.world-eye;
            const simd::float4 local={simd_dot(relative,camera.columns[0].xyz),simd_dot(relative,camera.columns[1].xyz),
                simd_dot(relative,camera.columns[2].xyz),1};
            const float depth=local.z/scale;
            simd::float2 point{};
            simd::float4 clip{};
            bool recycle=!drop.alive||depth<=20||depth>=400;
            if(!recycle){
                clip=projection*local;
                point=(simd::float2{clip.x,-clip.y}/clip.w+1.f)*.5f*viewport;
                recycle=point.x<=-200||point.y<=-200||point.x>=width+200||point.y>=height+200;
            }
            if(recycle){
                const float d=float(random(400)+1);
                const float x=(float(random(80))-40)*d*.02f;
                const float y=(float(random(80))-40)*d*.02f;
                drop.world=eye+scale*(camera.columns[2].xyz*d+camera.columns[0].xyz*x-camera.columns[1].xyz*y);
                drop.alive=true;drop.projected=false;
                continue;
            }
            const auto previous=drop.projected?drop.previous:point;
            if(point.x>=0&&point.y>0&&point.x<width&&point.y<height&&
               (mode!=2||(previous.x>-200&&previous.y>-200&&previous.x<width&&previous.y<height))){
                auto emit=[&](simd::float2 xy,float u,float v){
                    const auto ndc=2.f*simd::trunc(xy)/viewport-1.f;
                    vertices.push_back({{ndc.x,-ndc.y,clip.z/clip.w,1.f},{1,1,1,1},{u,v,0,0}});
                };
                if(mode==2){
                    const float size=100.f/depth+1.f;
                    emit(point,0,0);emit(point-size,0,1);emit(previous,1,1);
                }else{
                    const float size=100.f/depth;
                    const simd::float2 a=point-size,b=point+simd::float2{-size,size},
                        c=point+size,d=point+simd::float2{size,-size};
                    emit(a,0,0);emit(b,0,1);emit(c,1,1);emit(a,0,0);emit(c,1,1);emit(d,1,0);
                }
            }
            drop.previous=point;drop.projected=true;drop.world+=motion[i%16];
        }
        return vertices;
    }
private:
    int random(int maximum){return (table[cursor++%table.size()]*maximum)/32767;}
    uint32_t mode=0;
    float scale=0,lastWidth=0,lastHeight=0;
    double lastTime=0;
    bool haveFrame=false;
    simd::float4x4 lastCamera{},lastProjection{};
    std::array<float,16> frequency{};
    std::array<uint16_t,512> table{};
    size_t cursor=0;
    std::vector<Drop> drops;
    std::vector<Vertex> vertices;
};
} // namespace bf
