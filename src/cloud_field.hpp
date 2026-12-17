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
#include <array>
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
    // Under the flight ceiling (0.11.1): the layer from 40% to 70% of it, and every size above scaled
    // by its thickness over 1,375 m, so the clouds look as approved from the ground. The picture's
    // tile is worked out from the 3,500 m the look was chosen at, not the height the map names.
    static constexpr float ceilingBase=.4f,ceilingTop=.7f,defaultCeiling=1000,referenceHeight=3500;
    static constexpr float fillPeriod=9000; // the patches that fill in a cloudier sky (Clean sky, matched clouds)
    // 0.11.2: the share of each frame in the clouds' running picture (the rest is the last frames,
    // found where the last camera saw them), and the room around the camera they are never drawn
    // in front of, in metres.
    static constexpr float historyShare=.1f,clearAround=40; // 0.12.0: lower, with the smoothing pass's neighbourhood clip; the same inside the layer
    static constexpr float jump=50; // metres the camera moves in one frame that mean a new view (a respawn), not flight
    static constexpr int layoutPictures=4; // the hills are laid out again over a square this many pictures wide
};
// How much cloud, from how much of a map's painted sky is cloud. Wake's 45% is the look the user
// chose: more cover clears less sky, grows the patches and, past Wake's, fills in between; less
// clears more.
struct CloudAmount {float clearShare=.3f,grow=10,fill=0;};
inline CloudAmount cloudAmount(float cover){
    constexpr float wake=.45f;
    return {std::clamp(.3f+(wake-cover),0.f,.85f),std::clamp(10*(.5f+.5f*cover/wake),4.f,30.f),std::clamp((cover-wake)/.3f,0.f,1.f)};
}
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
// The picture repeats every tile, so read as it is the same clouds line up picture after picture.
// The hills are laid out again over a square VolumetricCloudLook::layoutPictures pictures wide: each
// point reads the picture pushed sideways by a slow noise (up to about a tenth of a picture), and a
// second noise picks between that and a reading turned 37 degrees and a fifth smaller (where both
// meet, the taller of the two, lowered), so
// neighbouring pictures get different clouds in different places. Heights are not touched. The
// square still tiles: the noises repeat with it, and the turn (4/5, 3/5, times 5/4) takes its sides
// onto whole pictures. forEach(count, work) may run the rows in parallel.
inline std::vector<float> cloudLayout(const std::vector<float>& hills,int size,const std::function<void(int,const std::function<void(int)>&)>& forEach={}){
    constexpr int pictures=VolumetricCloudLook::layoutPictures;static_assert(pictures%4==0,"the turn needs whole pictures");
    const int n=size*pictures;std::vector<float> out(size_t(std::max(n,0))*std::max(n,0),0.f);
    if(size<=0||hills.size()!=size_t(size)*size)return out;
    auto at=[&](float u,float v){ // as Metal samples a linear, repeating texture
        const float x=u*size-.5f,y=v*size-.5f;const int x0=int(std::floor(x)),y0=int(std::floor(y));const float fx=x-x0,fy=y-y0;
        auto h=[&](int i,int j){i=((i%size)+size)%size;j=((j%size)+size)%size;return hills[size_t(j)*size+i];};
        return (h(x0,y0)*(1-fx)+h(x0+1,y0)*fx)*(1-fy)+(h(x0,y0+1)*(1-fx)+h(x0+1,y0+1)*fx)*fy;
    };
    const std::function<void(int)> row=[&](int j){
        using clouds::cloudValueNoise;using clouds::cloudVec3;
        for(int i=0;i<n;++i){
            const float u=(i+.5f)/size,v=(j+.5f)/size; // in pictures
            const float a=u+(cloudValueNoise(cloudVec3(u,v,1.7f),pictures)-.5f)*.3f,b=v+(cloudValueNoise(cloudVec3(u,v,5.3f),pictures)-.5f)*.3f;
            const float first=at(a,b),turned=at((a*.8f-b*.6f)*1.25f+.37f,(a*.6f+b*.8f)*1.25f+.61f);
            const float pick=clouds::cloudSmooth(clouds::cloudSaturate((cloudValueNoise(cloudVec3(u*1.5f,v*1.5f,3.1f),pictures*1.5f)-.4f)/.2f));
            const float x=first-pick*.4f,y=turned-(1-pick)*.4f; // where both meet, the taller wins (rounded): whole clouds, no faint doubles
            out[size_t(j)*n+i]=std::max(0.f,(x+y+std::sqrt((x-y)*(x-y)+.15f*.15f))*.5f-.075f);
        }
    };
    if(forEach)forEach(n,row);else for(int j=0;j<n;++j)row(j);
    return out;
}
struct CloudField {
    int pictureSize=0,noiseSize=0,hillsSize=0;
    std::vector<float> hills,noise; // hillsSize^2 (the picture laid out over several) and noiseSize^3, both tiling
    float bottomHeight=0,topHeight=1,scale=1,tile=1,hillsPeriod=1,driftX=0,driftZ=0;
    float shapePeriod=1,detailPeriod=1,clearPeriod=1,fillPeriod=1,extinction=0,fadeStart=0,fadeEnd=0;
    float clearShare=VolumetricCloudLook::clearShare,fill=0;
    float bottom() const{return bottomHeight;}
    float top() const{return topHeight;}
    float thickness() const{return topHeight-bottomHeight;}
    // A square picture's alpha becomes the hills; anything else leaves the field empty (no clouds).
    // ceiling: the map's flight ceiling (nonsense means the game's 1,000 m). forEach(count, work) may
    // run the noise slices in parallel; empty runs them in turn.
    static CloudField make(const std::vector<float>& alpha,int pictureSize,const MapCloudLayer& layer,float ceiling,const CloudAmount& amount={},
                           int noiseSize=VolumetricCloudLook::noiseSize,const std::function<void(int,const std::function<void(int)>&)>& forEach={}){
        using Look=VolumetricCloudLook;CloudField f;
        if(!(ceiling>50))ceiling=Look::defaultCeiling;
        f.bottomHeight=Look::ceilingBase*ceiling;f.topHeight=Look::ceilingTop*ceiling;
        const float k=f.thickness()/Look::thickness;f.scale=k;
        f.tile=Look::tileScale*12*Look::referenceHeight/std::max(layer.tiling,1.f)*k;
        f.driftX=layer.speed[0]*Look::driftPerSpeed*k;f.driftZ=layer.speed[1]*Look::driftPerSpeed*k;
        f.shape(alpha,pictureSize,amount,noiseSize,forEach);return f;
    }
    // A layer whose base and top are given in metres (Desert Combat Neo's, from OpenBF42 248): the picture is
    // laid as the mod's flat layer has it at the middle of the two, and drifts with it.
    static CloudField between(const std::vector<float>& alpha,int pictureSize,float tiling,std::array<float,2> speed,float bottom,float top,
                              const CloudAmount& amount={},int noiseSize=VolumetricCloudLook::noiseSize,
                              const std::function<void(int,const std::function<void(int)>&)>& forEach={}){
        CloudField f;
        if(!std::isfinite(bottom)||!std::isfinite(top)||top<=bottom||!(tiling>0))return f;
        f.bottomHeight=bottom;f.topHeight=top;f.scale=f.thickness()/VolumetricCloudLook::thickness;
        f.tile=12*(bottom+top)*.5f/tiling;
        f.driftX=-speed[0]*f.tile;f.driftZ=-speed[1]*f.tile; // the layer's picture adds wind x time, the volume's takes it away
        f.shape(alpha,pictureSize,amount,noiseSize,forEach);return f;
    }
    // The rest from the layer's height, tile and scale: the sizes of the puffs, the hills and the noise.
    void shape(const std::vector<float>& alpha,int pictureSize,const CloudAmount& amount,int noiseSize,
               const std::function<void(int,const std::function<void(int)>&)>& forEach){
        using Look=VolumetricCloudLook;CloudField& f=*this;const float k=f.scale;
        f.hillsPeriod=f.tile*Look::layoutPictures;
        f.shapePeriod=Look::shapePeriod*k;f.detailPeriod=Look::detailPeriod*k;f.clearPeriod=Look::clearPeriod*k;f.fillPeriod=Look::fillPeriod*k;
        f.extinction=Look::extinction/k;f.fadeStart=Look::fadeStart*k;f.fadeEnd=Look::fadeEnd*k;
        f.clearShare=amount.clearShare;f.fill=amount.fill;
        if(pictureSize<=0||alpha.size()!=size_t(pictureSize)*size_t(pictureSize)||noiseSize<=0)return;
        const int size=std::min(pictureSize,256);const float pixels=size/256.f;
        f.pictureSize=size; // grown by the amount, blurred by 8 + half of it (13 at the approved 10)
        f.hills=cloudLayout(cloudHills(cloudPictureAt256(alpha,pictureSize),size,(8+amount.grow*.5f)*pixels,int(amount.grow*pixels+.5f)),size,forEach);
        f.hillsSize=size*Look::layoutPictures;
        f.noiseSize=noiseSize;f.noise.assign(size_t(noiseSize)*noiseSize*noiseSize,0.f);
        const std::function<void(int)> slice=[&](int z){fillCloudNoiseSlice(f.noise,noiseSize,z);};
        if(forEach)forEach(noiseSize,slice);else for(int z=0;z<noiseSize;++z)slice(z);
        cloudStretch(f.noise);
    }
    // Sampled as Metal samples a linear, repeating texture: texel centres at (i + 0.5) / size.
    float hillAt(float u,float v) const{
        const int n=hillsSize;
        const float x=u*n-.5f,y=v*n-.5f;const int x0=int(std::floor(x)),y0=int(std::floor(y));const float fx=x-x0,fy=y-y0;
        auto at=[&](int i,int j){i=((i%n)+n)%n;j=((j%n)+n)%n;return hills[size_t(j)*n+i];};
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
        if(hills.empty()||noise.empty())return 0;
        const float h=(y-bottom())/thickness();if(h<=0||h>=1)return 0;
        const float px=x-driftX*time,pz=z-driftZ*time;
        const float hill=hillAt(px/hillsPeriod,pz/hillsPeriod),fillNoise=fill>0?noiseAt(px/fillPeriod,.61f,pz/fillPeriod):0;
        if(hill<=0&&clouds::cloudFill(fillNoise,fill)<=0)return 0;
        const float clear=noiseAt(px/clearPeriod,.37f,pz/clearPeriod);
        const float shape=noiseAt(px/shapePeriod,y/shapePeriod,pz/shapePeriod);
        const float detail=noiseAt(px/detailPeriod+.31f,y/detailPeriod+.17f,pz/detailPeriod+.53f);
        return clouds::cloudPointDensity(hill,fillNoise,fill,clear,clearShare,shape,detail,h);
    }
};
// Where in its pixel each frame's rays go (-0.5 to 0.5 across and down): the Halton sequence in
// bases 2 and 3, eight frames long, so the small cloud picture builds up finer detail over them.
inline std::array<float,2> cloudSubPixelOffset(uint32_t frame){
    auto halton=[](uint32_t index,uint32_t base){float f=1,r=0;while(index>0){f/=float(base);r+=f*float(index%base);index/=base;}return r;};
    const uint32_t i=frame%8+1;return {halton(i,2)-.5f,halton(i,3)-.5f};
}
// Planes through the clouds (0.14.0, after Battlefield 1943 Reborn's D234 by ZaliaS): each plane's path
// kept as a point every half second for 45 seconds. A piece of it in the cloud layer carves a hole
// round it, 12 m wide either side growing 0.6 m a second, held for 15 seconds and closed by 45. It
// opens half a second behind the plane, over a quarter of a second (0.16.0).
inline constexpr double cloudWakeDelay=.5;
inline float cloudWakeRadius(double age){return 12.f+.6f*float(std::max(age,0.));}
inline float cloudWakeStrength(double age){
    if(age<=cloudWakeDelay)return 0;
    if(age<cloudWakeDelay+.25){const float t=float((age-cloudWakeDelay)/.25);return t*t*(3-2*t);}
    return age<=15?1.f:float(std::clamp((45-age)/30,0.,1.));
}
struct CloudWakeSegment{simd::float3 a,b;float radius,strength;};
class CloudWakes{
    struct Trail{uint64_t id;std::vector<std::pair<double,simd::float3>> points;};
    std::vector<Trail> list;
public:
    // A plane's place now: the newest point follows it, a new one starts every half second.
    void add(uint64_t id,simd::float3 at,double time){
        auto it=std::find_if(list.begin(),list.end(),[&](const Trail& t){return t.id==id;});
        if(it==list.end()){list.push_back({id,{}});it=list.end()-1;}
        auto& p=it->points;
        if(p.size()>=2&&time-p[p.size()-2].first<.5)p.back()={time,at};else p.push_back({time,at});
        while(!p.empty()&&time-p.front().first>45)p.erase(p.begin());
    }
    // Planes not seen for 45 seconds are let go.
    void forget(double time){
        list.erase(std::remove_if(list.begin(),list.end(),[&](const Trail& t){return t.points.empty()||time-t.points.back().first>45;}),list.end());
    }
    size_t trails() const{return list.size();}
    // How much of the cloud the open holes leave at p (1 untouched, 0 cleared): the fog of a cloud the
    // camera is in. The piece a plane flies along now doesn't count, as in segments.
    float cutAt(simd::float3 p,double time) const{
        float keep=1;
        for(const auto& t:list)for(size_t i=0;i+1<t.points.size();++i){
            const double age=time-t.points[i+1].first;if(age<=cloudWakeDelay)continue;
            const float strength=cloudWakeStrength(age);if(strength<=0)continue;
            keep*=clouds::cloudWakeCut(clouds::cloudSegmentDistance(p,t.points[i].second,t.points[i+1].second),cloudWakeRadius(age),strength);
        }
        return keep;
    }
    // The pieces still open, within 30 m of the layer from `bottom` to `top`, nearest `eye` first, at most `most`.
    std::vector<CloudWakeSegment> segments(double time,float bottom,float top,simd::float3 eye,size_t most) const{
        std::vector<std::pair<float,CloudWakeSegment>> found;
        for(const auto& t:list)for(size_t i=0;i+1<t.points.size();++i){
            const auto& [ta,a]=t.points[i];const auto& [tb,b]=t.points[i+1];(void)ta;
            const double age=time-tb;if(age<=cloudWakeDelay)continue; // the piece a plane flies along now: its hole opens just behind it
            const float strength=cloudWakeStrength(age);if(strength<=0)continue;
            if((a.y<bottom-30&&b.y<bottom-30)||(a.y>top+30&&b.y>top+30))continue;
            found.push_back({clouds::cloudSegmentDistance(eye,a,b),{a,b,cloudWakeRadius(age),strength}});
        }
        std::sort(found.begin(),found.end(),[](const auto& x,const auto& y){return x.first<y.first;});
        std::vector<CloudWakeSegment> out;
        for(size_t i=0;i<found.size()&&out.size()<most;++i)out.push_back(found[i].second);
        return out;
    }
};
// A respawn or a new view puts the camera somewhere else: the clouds start afresh.
inline bool cloudCameraJumped(float moved){return moved>VolumetricCloudLook::jump;}
// The room around the camera the clouds are never drawn in front of: the cockpit and anything
// close, or the player's own vehicle seen from behind, out to its far side when that is further.
inline float cloudClearAround(float ownVehicleFarSide){return std::max(VolumetricCloudLook::clearAround,ownVehicleFarSide);}
// The colour inside a cloud: as bright as the lit cloud, but white rather than the map's sky and
// fog colours (a desert's beige), keeping a quarter of the sun's own tint (a low sun's warmth).
inline std::array<float,3> cloudInsideColour(const float lit[3],const float sun[3]){
    const auto luma=[](const float* c){return .2126f*c[0]+.7152f*c[1]+.0722f*c[2];};
    const float sunLuma=std::max(luma(sun),1e-4f);
    std::array<float,3> c{};
    for(int i=0;i<3;++i)c[i]=1+(sun[i]/sunLuma-1)*.25f;
    const float scale=luma(lit)/std::max(luma(c.data()),1e-4f);
    for(auto& x:c)x*=scale;
    return c;
}
// The reduced-size buffer the clouds are drawn into, and the steps along each ray.
struct CloudBuffer {int width,height,steps;};
// A quarter of the screen with 32 steps on every device (0.19.0): the half-size, 48-step clouds took 25-50 ms
// on an iPhone 15 Pro Max and 7-90 ms on the Vision Pro's M2.
inline CloudBuffer cloudBuffer(int drawableWidth,int drawableHeight,int divisor=4){
    return {std::max(1,drawableWidth/divisor),std::max(1,drawableHeight/divisor),32};
}
// Just below the layer, as in Battle Royale's plane, nearly every ray runs through it for kilometres and even the
// fewest steps took an iPad Pro 10.5 25 to 58 ms (0.27.1). While the pass stays over 12 ms at the fewest steps the
// buffer goes to a sixth and then an eighth of the screen, and comes back once it has been quick for a while.
struct CloudPace {
    int divisor=4,slow=0,quick=0;
    void after(int steps,float lastPassMs,int full){
        if(lastPassMs<0)return; // no new measurement
        slow=lastPassMs>12.f&&steps<=std::min(24,full)?slow+1:0;quick=lastPassMs<3.f?quick+1:0;
        if(slow>=8&&divisor<8){divisor+=2;slow=quick=0;}
        else if(quick>=180&&divisor>4){divisor-=2;slow=quick=0;}
    }
};
// The steps for the next frame, from this frame's and the last cloud pass's time in ms (below 0: none
// measured since): two fewer while it is over 9 ms (half a 60 fps frame), never below 24; two more once it is
// under 6 ms, never above `full`; held in between (0.19.1).
inline int cloudStepsAfter(int steps,float lastPassMs,int full){
    if(lastPassMs<0)return steps;
    if(lastPassMs>9.f)return std::max(std::min(24,full),steps-2);
    if(lastPassMs<6.f)return std::min(full,steps+2);
    return steps;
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
