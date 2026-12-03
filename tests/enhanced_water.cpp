// SPDX-License-Identifier: GPL-3.0-or-later
// The Enhanced water's maths, as the shader runs it.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/enhanced_water.cpp on a Mac.
#include "water_look.hpp"
#include <simd/simd.h>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace water {
using simd::float2;using simd::float3;using simd::normalize;
using std::sin;using std::cos;using std::sqrt;
inline float2 waterVec2(float x,float y){float2 v;v.x=x;v.y=y;return v;}
inline float3 waterVec3(float x,float y,float z){float3 v;v.x=x;v.y=y;v.z=z;return v;}
#define OPENBF42_ENHANCED_WATER(...) __VA_ARGS__
#include "enhanced_water.inc"
#undef OPENBF42_ENHANCED_WATER
}
using namespace water;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}
static const float2 wind=waterVec2(.6f,.8f);

static void theNormalIsAUnitVectorPointingUp(){
    for(int i=0;i<50;++i){
        const auto n=waterSurfaceNormal(waterVec2(13.7f*i,-4.1f*i),.37f*i,wind,.02f,1);
        CHECK(near(n.x*n.x+n.y*n.y+n.z*n.z,1));CHECK(n.y>.5f);
    }
}
static void withoutStrengthTheWaterIsFlat(){
    const auto n=waterSurfaceNormal(waterVec2(3,4),5,wind,.02f,0);CHECK(near(n.x,0));CHECK(near(n.y,1));CHECK(near(n.z,0));
}
static void theSlopeIsTheHeightsRateOfChange(){ // so the light falls on the waves the heights describe
    const float e=1e-3f;
    for(int i=0;i<20;++i){
        const auto p=waterVec2(7.3f*i,2.9f*i);const float t=.61f*i;
        const auto s=waterSurfaceSlope(p,t,wind,.001f,1);
        const float dx=(waterSurfaceHeight(waterVec2(p.x+e,p.y),t,wind,.001f,1)-waterSurfaceHeight(waterVec2(p.x-e,p.y),t,wind,.001f,1))/(2*e);
        const float dz=(waterSurfaceHeight(waterVec2(p.x,p.y+e),t,wind,.001f,1)-waterSurfaceHeight(waterVec2(p.x,p.y-e),t,wind,.001f,1))/(2*e);
        CHECK(near(s.x,dx,2e-2f));CHECK(near(s.y,dz,2e-2f));
    }
}
static void wavesSmallerThanAPixelFadeOut(){ // or distant water would sparkle
    CHECK(waterWaveFade(2.3f,.01f)==1);CHECK(waterWaveFade(2.3f,1)==0);CHECK(waterWaveFade(38,1)==1);
    const auto far=waterSurfaceNormal(waterVec2(3,4),5,wind,20,1);CHECK(near(far.y,1)); // a pixel 20 m wide sees none of them
    const auto close=waterSurfaceNormal(waterVec2(3,4),5,wind,.02f,1);CHECK(close.y<.9999f);
}
static void reflectionGrowsTowardsTheHorizon(){
    CHECK(near(waterFresnel(1),.02f));CHECK(near(waterFresnel(0),1));CHECK(waterFresnel(.2f)>waterFresnel(.6f));
    CHECK(waterFresnel(-1)==waterFresnel(0)); // seen from below the plane of a tilted wave
}
static void foamOnlyAtTheShore(){
    CHECK(waterFoam(16,.4f,1,0)==0);CHECK(waterFoam(30,.1f,1,3)==0);   // away from land
    CHECK(waterFoam(2,3,1,0)==0);CHECK(waterFoam(5,8,.5f,2)==0);       // deep water
    CHECK(waterFoam(0,0,1,0)>.3f);CHECK(waterFoam(1,-.5f,.6f,1)>0);   // at the water's edge, also where it meets dry ground
    for(int i=0;i<100;++i){const float f=waterFoam(i*.2f,i*.05f,(i%7)/6.f,i*.3f);CHECK(f>=0&&f<=1);}
}
static void theSkyIsItsPicturesAverageColour(){ // what the water reflects overhead
    bf::Image sky;sky.width=2;sky.height=1;sky.rgba={255,0,0,255, 0,0,255,255};
    const auto c=bf::averageColour(sky);CHECK(near(c.x,.5f,.01f));CHECK(near(c.y,0));CHECK(near(c.z,.5f,.01f));
    CHECK(bf::averageColour(bf::Image{}).x==0);
}
static void theWavesRunWithTheMapsWater(){
    const auto w=bf::waterWind(waterVec2(3,4));CHECK(near(w.x,.6f));CHECK(near(w.y,.8f));
    const auto still=bf::waterWind(waterVec2(0,0));CHECK(near(still.x*still.x+still.y*still.y,1)); // no direction: a fixed one
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theNormalIsAUnitVectorPointingUp);
    RUN(withoutStrengthTheWaterIsFlat);
    RUN(theSlopeIsTheHeightsRateOfChange);
    RUN(wavesSmallerThanAPixelFadeOut);
    RUN(reflectionGrowsTowardsTheHorizon);
    RUN(foamOnlyAtTheShore);
    RUN(theSkyIsItsPicturesAverageColour);
    RUN(theWavesRunWithTheMapsWater);
    std::cout<<"8 water tests passed"<<std::endl;
}
