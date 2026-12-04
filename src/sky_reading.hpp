// SPDX-License-Identifier: GPL-3.0-or-later
// A map's painted sky box read on the CPU, for "Volumetric sky: Clean": the colour a ray from the
// eye meets, the clear-sky colour by height above the horizon, and how much of the sky is painted
// cloud. Written for this client.
// docs/superpowers/specs/2026-12-04-ios-volumetric-clouds-design.md (0.11.1)
#pragma once
#include "dds.hpp"
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace bf {
// One triangle of the sky box, placed around the eye at the origin, with its picture.
struct SkyTriangle {simd::float3 a,b,c;simd::float2 ua,ub,uc;int image;};
struct PaintedSky {
    std::vector<SkyTriangle> tris;std::vector<Image> images;
    static PaintedSky from(std::vector<SkyTriangle> tris,std::vector<Image> images){PaintedSky sky;sky.tris=std::move(tris);sky.images=std::move(images);return sky;}
    // The painted colour where a ray from the eye meets the sky box (the nearest triangle hit).
    bool look(simd::float3 ray,simd::float3& colour) const {
        float best=1e30f;bool hit=false;
        for(const auto& t:tris){ // Moller-Trumbore from the origin
            if(t.image<0||size_t(t.image)>=images.size())continue;
            const simd::float3 e1=t.b-t.a,e2=t.c-t.a,p=simd::cross(ray,e2);const float det=simd::dot(e1,p);if(std::fabs(det)<1e-9f)continue;
            const float inv=1/det;const simd::float3 s=-t.a;const float u=simd::dot(s,p)*inv;if(u<-1e-4f||u>1+1e-4f)continue;
            const simd::float3 q=simd::cross(s,e1);const float w=simd::dot(ray,q)*inv;if(w<-1e-4f||u+w>1+1e-4f)continue;
            const float d=simd::dot(e2,q)*inv;if(d<=0||d>=best)continue;
            best=d;hit=true;colour=sample(images[size_t(t.image)],t.ua*(1-u-w)+t.ub*u+t.uc*w);
        }
        return hit;
    }
    // Bilinear and wrapping, as the GPU samples it: sky meshes use coordinates from 0 to -1.
    static simd::float3 sample(const Image& im,simd::float2 uv){
        if(im.width==0||im.height==0||im.rgba.size()<size_t(im.width)*im.height*4)return {0,0,0};
        const float x=(uv.x-std::floor(uv.x))*im.width-.5f,y=(uv.y-std::floor(uv.y))*im.height-.5f;
        const int w=int(im.width),h=int(im.height),x0=int(std::floor(x)),y0=int(std::floor(y));const float fx=x-x0,fy=y-y0;
        auto at=[&](int px,int py){px=((px%w)+w)%w;py=((py%h)+h)%h;const auto* c=&im.rgba[(size_t(py)*w+px)*4];return simd::float3{c[0]/255.f,c[1]/255.f,c[2]/255.f};};
        return (at(x0,y0)*(1-fx)+at(x0+1,y0)*fx)*(1-fy)+(at(x0,y0+1)*(1-fx)+at(x0+1,y0+1)*fx)*fy;
    }
};
struct SkyReading {
    float cover=0;std::vector<simd::float3> clear; // the clear colour per 1-degree band above the horizon
    static float lum(simd::float3 c){return (c.x+c.y+c.z)/3;}
    static simd::float3 direction(float azimuth,float elevation){return {std::sin(azimuth)*std::cos(elevation),std::sin(elevation),std::cos(azimuth)*std::cos(elevation)};}
    // A band's clear colour is the mean of its darkest fifth (in daylight clouds are brighter than
    // the sky behind them), away from the sun's glare. A band that is nearly all cloud has no clear
    // patch to read, so the bands above the last readable one keep its colour. Smoothed three times
    // over 13 degrees, so no band or ring shows. A sky no ray meets reads as `fallback`, cloudless.
    static SkyReading of(const PaintedSky& sky,simd::float3 sun,simd::float3 fallback){
        constexpr int bands=90,around=180;const float pi=3.14159265f,glare=std::cos(25*pi/180);
        std::vector<std::vector<simd::float3>> samples(bands);
        for(int e=0;e<bands;++e)for(int k=0;k<around;++k){
            const auto ray=direction(k*2*pi/around,(e+.5f)*pi/180);if(simd::dot(ray,sun)>glare)continue;
            simd::float3 c;if(sky.look(ray,c))samples[e].push_back(c);
        }
        SkyReading r;r.clear.assign(bands,fallback);std::vector<float> clearLum(bands,0);
        int first=-1;
        for(int e=0;e<bands;++e){
            auto& s=samples[e];if(s.empty())continue;
            std::sort(s.begin(),s.end(),[](simd::float3 x,simd::float3 y){return lum(x)<lum(y);});
            const size_t n=std::max<size_t>(1,s.size()/5);simd::float3 sum{0,0,0};for(size_t i=0;i<n;++i)sum+=s[i];
            r.clear[e]=sum/float(n);clearLum[e]=lum(r.clear[e]);if(first<0)first=e;
        }
        if(first<0)return r; // nothing painted to read
        auto cloudy=[&](simd::float3 c,int e){return lum(c)>clearLum[e]+std::max(.06f,.18f*clearLum[e]);};
        for(int e=0;e<first;++e){r.clear[e]=r.clear[first];clearLum[e]=clearLum[first];}
        int reliable=first;
        for(int e=first;e<bands;++e){
            if(samples[e].empty()){r.clear[e]=r.clear[e-1];clearLum[e]=clearLum[e-1];continue;}
            size_t n=0;for(const auto& c:samples[e])if(cloudy(c,e))++n;
            if(float(n)/samples[e].size()<.8f)reliable=e;
        }
        for(int e=reliable+1;e<bands;++e)r.clear[e]=r.clear[reliable];
        for(int pass=0;pass<3;++pass){
            std::vector<simd::float3> smooth(bands);
            for(int e=0;e<bands;++e){simd::float3 s{0,0,0};for(int d=-6;d<=6;++d)s+=r.clear[std::clamp(e+d,0,bands-1)];smooth[e]=s/13.f;}
            r.clear=smooth;
        }
        double covered=0,total=0; // elevations 8 to 75 degrees, by solid angle, the sun's area left out
        for(int e=8;e<75;++e)for(const auto& c:samples[e]){const double w=std::cos((e+.5)*pi/180);total+=w;if(cloudy(c,e))covered+=w;}
        r.cover=total>0?float(covered/total):0;
        return r;
    }
    // The clean sky's colour for a ray; below the horizon, `below`.
    simd::float3 at(simd::float3 ray,simd::float3 below) const {
        const float el=std::asin(std::clamp(ray.y,-1.f,1.f))*180/3.14159265f;if(el<0||clear.empty())return below;
        const float x=std::clamp(el-.5f,0.f,float(clear.size()-1));const int i=int(x);const float f=x-i; // between band centres
        return clear[size_t(i)]+(clear[std::min(size_t(i)+1,clear.size()-1)]-clear[size_t(i)])*f;
    }
};
}
