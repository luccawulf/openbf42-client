// SPDX-License-Identifier: GPL-3.0-or-later
// Reading a painted sky box: its clear-sky colours by height and how much of it is painted cloud.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/sky_reading.cpp on a Mac.
#include "sky_reading.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=.02f){return std::fabs(a-b)<by;}
using simd::float2;using simd::float3;

static bf::Image plain(float3 c,uint32_t size=8){
    bf::Image im;im.width=im.height=size;im.rgba.resize(size_t(size)*size*4);
    for(size_t i=0;i<size_t(size)*size;++i){im.rgba[i*4]=uint8_t(c.x*255);im.rgba[i*4+1]=uint8_t(c.y*255);im.rgba[i*4+2]=uint8_t(c.z*255);im.rgba[i*4+3]=255;}
    return im;
}
// A cube around the eye: a face is centred on `centre`, spanned by `u` and `v` (half sizes), with
// its picture's 0..1 across them.
static void face(std::vector<bf::SkyTriangle>& tris,float3 centre,float3 u,float3 v,int image){
    const float3 a=centre-u-v,b=centre+u-v,c=centre+u+v,d=centre-u+v;
    tris.push_back({a,b,c,float2{0,0},float2{1,0},float2{1,1},image});
    tris.push_back({a,c,d,float2{0,0},float2{1,1},float2{0,1},image});
}
// A real sky box shades smoothly from face to face: the top is a slightly deeper blue of about the same brightness.
static const float3 blue{.25f,.35f,.7f},top{.21f,.31f,.66f},white{.95f,.95f,.95f};
static const float3 sun=simd::normalize(float3{-1,.2f,0}); // low, off the -x side
static bf::PaintedSky cube(bool cloudy){
    std::vector<bf::SkyTriangle> tris;std::vector<bf::Image> images{plain(blue),plain(top),plain(blue)};
    if(cloudy){ // the +x side's upper half is painted cloud
        auto& im=images[2];for(uint32_t y=0;y<8;++y)for(uint32_t x=0;x<8;++x)if(y>=4)for(int c=0;c<3;++c)im.rgba[(y*8+x)*4+c]=uint8_t(white[c]*255);
    }
    face(tris,float3{1,0,0},float3{0,0,1},float3{0,1,0},2);face(tris,float3{-1,0,0},float3{0,0,1},float3{0,1,0},0);
    face(tris,float3{0,0,1},float3{1,0,0},float3{0,1,0},0);face(tris,float3{0,0,-1},float3{1,0,0},float3{0,1,0},0);
    face(tris,float3{0,1,0},float3{1,0,0},float3{0,0,1},1);face(tris,float3{0,-1,0},float3{1,0,0},float3{0,0,1},0);
    return bf::PaintedSky::from(std::move(tris),std::move(images));
}
static float3 up(float degrees,float azimuth=0){return bf::SkyReading::direction(azimuth,degrees*3.14159265f/180);}
static void aClearSkyHasNoCover(){
    const auto r=bf::SkyReading::of(cube(false),sun,float3{.5f,.5f,.5f});
    CHECK(r.cover<.02f);
    const float3 high=r.at(up(89),float3{0,0,0}),low=r.at(up(10),float3{0,0,0});
    CHECK(near(high.z,top.z,.06f));CHECK(near(low.z,blue.z,.06f));
}
static void paintedCloudsAreCounted(){
    const auto r=bf::SkyReading::of(cube(true),sun,float3{.5f,.5f,.5f});
    CHECK(r.cover>.05f);CHECK(r.cover<.6f);
}
static void theClearColourComesFromTheGaps(){ // not the white of the painted clouds
    const auto r=bf::SkyReading::of(cube(true),sun,float3{.5f,.5f,.5f});
    const float3 c=r.at(up(30),float3{0,0,0});CHECK(c.x<.5f);CHECK(near(c.z,blue.z,.08f));
}
static void belowTheHorizonIsTheGivenColour(){
    const auto r=bf::SkyReading::of(cube(false),sun,float3{.5f,.5f,.5f});
    const float3 c=r.at(simd::normalize(float3{1,-.3f,0}),float3{.1f,.2f,.3f});CHECK(near(c.x,.1f,1e-4f)&&near(c.z,.3f,1e-4f));
}
static void aUniformSkyHasNoCloudsToCount(){ // a flat grey overcast reads as a grey sky
    std::vector<bf::SkyTriangle> tris;std::vector<bf::Image> images{plain(float3{.7f,.7f,.7f})};
    face(tris,float3{1,0,0},float3{0,0,1},float3{0,1,0},0);face(tris,float3{-1,0,0},float3{0,0,1},float3{0,1,0},0);face(tris,float3{0,0,1},float3{1,0,0},float3{0,1,0},0);
    face(tris,float3{0,0,-1},float3{1,0,0},float3{0,1,0},0);face(tris,float3{0,1,0},float3{1,0,0},float3{0,0,1},0);face(tris,float3{0,-1,0},float3{1,0,0},float3{0,0,1},0);
    const auto r=bf::SkyReading::of(bf::PaintedSky::from(std::move(tris),std::move(images)),sun,float3{0,0,0});
    CHECK(r.cover<.02f);CHECK(near(r.at(up(45),float3{0,0,0}).x,.7f,.02f));
}
static void aSkyThatIsNeverHitUsesTheFallback(){
    const auto r=bf::SkyReading::of(bf::PaintedSky::from({},{}),sun,float3{.4f,.5f,.6f});
    CHECK(r.cover==0);const float3 c=r.at(up(40),float3{0,0,0});CHECK(near(c.x,.4f,1e-4f)&&near(c.y,.5f,1e-4f)&&near(c.z,.6f,1e-4f));
}
static void textureCoordinatesWrap(){ // sky meshes use 0 to -1, which the GPU wraps
    bf::Image im=plain(float3{0,0,0},4);for(int i=0;i<16;++i)im.rgba[i*4]=uint8_t(i*16);
    const float3 a=bf::PaintedSky::sample(im,float2{-.25f,-.75f}),b=bf::PaintedSky::sample(im,float2{.75f,.25f});
    CHECK(near(a.x,b.x,1e-4f));
}
int main(){
#define RUN(test) current=#test;test()
    RUN(aClearSkyHasNoCover);
    RUN(paintedCloudsAreCounted);
    RUN(theClearColourComesFromTheGaps);
    RUN(belowTheHorizonIsTheGivenColour);
    RUN(aUniformSkyHasNoCloudsToCount);
    RUN(aSkyThatIsNeverHitUsesTheFallback);
    RUN(textureCoordinatesWrap);
    std::cout<<"sky reading tests passed"<<std::endl;
}
