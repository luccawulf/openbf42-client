// SPDX-License-Identifier: GPL-3.0-or-later
// The volumetric clouds on the CPU: the look the user chose, the cloud field a map's picture
// becomes (the hills and the noise the GPU textures are made from), and the density at a point,
// sampled the same way the shader samples it. Written for this client.
// docs/superpowers/specs/2026-12-04-ios-volumetric-clouds-design.md
#pragma once
#include "cloud_coverage.hpp"
#include "map_clouds.hpp"
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

// The shared maths (src/volumetric_clouds.inc) as C++.
namespace bf::clouds {
using simd::float2;using simd::float3;
using std::floor;using std::sqrt;using std::pow;using std::exp;using std::abs;
inline float2 cloudVec2(float x,float y){float2 v;v.x=x;v.y=y;return v;}
inline float3 cloudVec3(float x,float y,float z){float3 v;v.x=x;v.y=y;v.z=z;return v;}
#define OPENBF42_VOLUMETRIC_CLOUDS(...) __VA_ARGS__
#include "volumetric_clouds.inc"
#undef OPENBF42_VOLUMETRIC_CLOUDS
}

namespace bf {
// The look the user chose from the PC previews ("spacing D", "1.5km"): the design's numbers.
struct VolumetricCloudLook {
    static constexpr float tileScale=2;          // one copy of the picture: twice the flat layer's 12 x height / TexScale
    static constexpr float grow=10,blur=13;      // pixels of a 256-pixel picture
    static constexpr float clearShare=.3f,clearPeriod=60000; // about 30% of the sky clear, in stretches kilometres across
    static constexpr float thickness=1375,below=275; // the slab, from the cloud height - 275 m
    static constexpr float shapePeriod=2214,detailPeriod=474; // metres the noise repeats over: puffs, wisps
    static constexpr float extinction=.015f;     // light lost per metre at full density
    static constexpr float fadeStart=10000,fadeEnd=60000;
    static constexpr float driftPerSpeed=400;    // metres a second per unit of the map's cloud speed
    static constexpr float noiseCells=8;
    static constexpr int noiseSize=64;
};
// One z slice of the noise texture: cloudBillow at the texel centres of an n-wide tiling cube.
inline void fillCloudNoiseSlice(std::vector<float>& noise,int n,int z){
    const float cells=VolumetricCloudLook::noiseCells;
    for(int y=0;y<n;++y)for(int x=0;x<n;++x)
        noise[(size_t(z)*n+y)*n+x]=clouds::cloudBillow(clouds::cloudVec3((x+.5f)/n*cells,(y+.5f)/n*cells,(z+.5f)/n*cells),cells);
}
// A picture larger than 256 pixels (an HD set's) is averaged down to 256 first: the 13-pixel blur
// leaves no finer detail, the look was tuned at 256, and the blur's cost stays the same.
inline std::vector<float> cloudPictureAt256(const std::vector<float>& alpha,int size){
    if(size<=256)return alpha;
    std::vector<float> out(256*256,0.f);
    for(int y=0;y<256;++y)for(int x=0;x<256;++x){
        const int x0=x*size/256,x1=std::max(x0+1,(x+1)*size/256),y0=y*size/256,y1=std::max(y0+1,(y+1)*size/256);
        float sum=0;for(int j=y0;j<y1;++j)for(int i=x0;i<x1;++i)sum+=alpha[size_t(j)*size+i];
        out[size_t(y)*256+x]=sum/float((x1-x0)*(y1-y0));
    }
    return out;
}
struct CloudField {
    int pictureSize=0,noiseSize=0;
    std::vector<float> hills,noise; // pictureSize^2 and noiseSize^3, both tiling
    float height=0,tile=1,driftX=0,driftZ=0,clearShare=VolumetricCloudLook::clearShare;
    float bottom() const{return height-VolumetricCloudLook::below;}
    float top() const{return bottom()+VolumetricCloudLook::thickness;}
    // A square picture's alpha becomes the hills; anything else leaves the field empty (no clouds).
    // forEach(count, work) may run the noise slices in parallel; empty runs them in turn.
    static CloudField make(const std::vector<float>& alpha,int pictureSize,const MapCloudLayer& layer,
                           int noiseSize=VolumetricCloudLook::noiseSize,const std::function<void(int,const std::function<void(int)>&)>& forEach={}){
        using Look=VolumetricCloudLook;CloudField f;
        f.height=layer.height;f.tile=Look::tileScale*12*layer.height/std::max(layer.tiling,1.f);
        f.driftX=layer.speed[0]*Look::driftPerSpeed;f.driftZ=layer.speed[1]*Look::driftPerSpeed;
        if(pictureSize<=0||alpha.size()!=size_t(pictureSize)*size_t(pictureSize)||noiseSize<=0)return f;
        const int size=std::min(pictureSize,256);const float scale=size/256.f;
        f.pictureSize=size;f.hills=cloudHills(cloudPictureAt256(alpha,pictureSize),size,Look::blur*scale,int(Look::grow*scale+.5f));
        f.noiseSize=noiseSize;f.noise.assign(size_t(noiseSize)*noiseSize*noiseSize,0.f);
        const std::function<void(int)> slice=[&](int z){fillCloudNoiseSlice(f.noise,noiseSize,z);};
        if(forEach)forEach(noiseSize,slice);else for(int z=0;z<noiseSize;++z)slice(z);
        cloudStretch(f.noise);
        return f;
    }
    // Sampled as Metal samples a linear, repeating texture: texel centres at (i + 0.5) / size.
    float hillAt(float u,float v) const{
        const float x=u*pictureSize-.5f,y=v*pictureSize-.5f;const int x0=int(std::floor(x)),y0=int(std::floor(y));const float fx=x-x0,fy=y-y0;
        auto at=[&](int i,int j){i=((i%pictureSize)+pictureSize)%pictureSize;j=((j%pictureSize)+pictureSize)%pictureSize;return hills[size_t(j)*pictureSize+i];};
        return (at(x0,y0)*(1-fx)+at(x0+1,y0)*fx)*(1-fy)+(at(x0,y0+1)*(1-fx)+at(x0+1,y0+1)*fx)*fy;
    }
    float noiseAt(float u,float v,float w) const{
        const int n=noiseSize;const float x=u*n-.5f,y=v*n-.5f,z=w*n-.5f;
        const int x0=int(std::floor(x)),y0=int(std::floor(y)),z0=int(std::floor(z));const float fx=x-x0,fy=y-y0,fz=z-z0;
        auto at=[&](int i,int j,int k){i=((i%n)+n)%n;j=((j%n)+n)%n;k=((k%n)+n)%n;return noise[(size_t(k)*n+j)*n+i];};
        auto lerp=[](float a,float b,float t){return a+(b-a)*t;};
        return lerp(lerp(lerp(at(x0,y0,z0),at(x0+1,y0,z0),fx),lerp(at(x0,y0+1,z0),at(x0+1,y0+1,z0),fx),fy),
                    lerp(lerp(at(x0,y0,z0+1),at(x0+1,y0,z0+1),fx),lerp(at(x0,y0+1,z0+1),at(x0+1,y0+1,z0+1),fx),fy),fz);
    }
    // The density at a world point (metres) at a game time: the whole field drifts with the map's wind.
    float densityAt(float x,float y,float z,float time) const{
        using Look=VolumetricCloudLook;
        if(hills.empty()||noise.empty())return 0;
        const float h=(y-bottom())/Look::thickness;if(h<=0||h>=1)return 0;
        const float px=x-driftX*time,pz=z-driftZ*time;
        const float hill=hillAt(px/tile,pz/tile);if(hill<=0)return 0;
        const float clear=noiseAt(px/Look::clearPeriod,.37f,pz/Look::clearPeriod);
        const float shape=noiseAt(px/Look::shapePeriod,y/Look::shapePeriod,pz/Look::shapePeriod);
        const float detail=noiseAt(px/Look::detailPeriod+.31f,y/Look::detailPeriod+.17f,pz/Look::detailPeriod+.53f);
        return clouds::cloudPointDensity(hill,clear,clearShare,shape,detail,h);
    }
};
// The reduced-size buffer the clouds are drawn into, and the steps along each ray.
struct CloudBuffer {int width,height,steps;};
inline CloudBuffer cloudBuffer(int drawableWidth,int drawableHeight,bool strong){
    const int share=strong?2:4;
    return {std::max(1,drawableWidth/share),std::max(1,drawableHeight/share),strong?48:32};
}
// The map's fog, pulled in to the cloud's colour while the camera is inside a cloud (inside 0 to 1).
struct CloudFogValues {float start,end,r,g,b;};
inline CloudFogValues fogInsideCloud(CloudFogValues map,float inside,const float cloud[3]){
    const float t=std::clamp(inside,0.f,1.f);
    CloudFogValues out=map;
    out.start=map.start*(1-t);
    out.end=std::min(map.end,map.end+(60-map.end)*t);
    out.r=map.r+(cloud[0]-map.r)*t;out.g=map.g+(cloud[1]-map.g)*t;out.b=map.b+(cloud[2]-map.b)*t;
    return out;
}
}
