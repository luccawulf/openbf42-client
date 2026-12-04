// SPDX-License-Identifier: GPL-3.0-or-later
// The Enhanced water's maths, as the shader runs it.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/enhanced_water.cpp on a Mac.
#include "water_look.hpp"
#include <simd/simd.h>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace water {
using simd::float2;using simd::float3;using simd::float4;using simd::normalize;using simd::dot;
using std::sin;using std::cos;using std::sqrt;using std::floor;using std::pow;
inline float2 waterVec2(float x,float y){float2 v;v.x=x;v.y=y;return v;}
inline float3 waterVec3(float x,float y,float z){float3 v;v.x=x;v.y=y;v.z=z;return v;}
inline float4 waterVec4(float3 c,float w){float4 v;v.x=c.x;v.y=c.y;v.z=c.z;v.w=w;return v;}
#define OPENBF42_ENHANCED_WATER(...) __VA_ARGS__
#include "enhanced_water.inc"
#undef OPENBF42_ENHANCED_WATER
}
using namespace water;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}
static const float2 wind=waterVec2(.6f,.8f);
static float luma(float3 c){return c.x*.3f+c.y*.59f+c.z*.11f;}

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
static void theHueIsTheTexturesColourMadeRicher(){ // same brightness, stronger colour
    const auto grey=waterVec3(.55f,.58f,.58f),teal=waterVec3(.52f,.59f,.58f);
    const auto hue=bf::waterHue(grey,teal);const auto plain=grey*teal;
    CHECK(near(luma(hue),luma(plain),.01f));CHECK(hue.y-hue.x>plain.y-plain.x);CHECK(hue.x>=0&&hue.y>=0&&hue.z>=0);
    const auto flat=bf::waterHue(waterVec3(.5f,.5f,.5f),waterVec3(.5f,.5f,.5f));CHECK(near(flat.x,.25f)&&near(flat.y,.25f)); // grey stays grey
}
static void theWavesRunWithTheMapsWater(){
    const auto w=bf::waterWind(waterVec2(3,4));CHECK(near(w.x,.6f));CHECK(near(w.y,.8f));
    const auto still=bf::waterWind(waterVec2(0,0));CHECK(near(still.x*still.x+still.y*still.y,1)); // no direction: a fixed one
}
static void noiseIsSmoothAndItsSlopeIsRight(){ // the ripples and patches that replace the map's texture
    for(int i=0;i<200;++i){
        const auto p=waterVec2(i*.37f-20,i*.91f+5);const auto n=waterNoise(p);CHECK(n.x>=0&&n.x<=1);
        CHECK(std::fabs(waterNoise(waterVec2(p.x+1e-3f,p.y)).x-n.x)<5e-3f); // no jumps
        const float e=1e-3f;
        CHECK(near(n.y,(waterNoise(waterVec2(p.x+e,p.y)).x-waterNoise(waterVec2(p.x-e,p.y)).x)/(2*e),2e-2f));
        CHECK(near(n.z,(waterNoise(waterVec2(p.x,p.y+e)).x-waterNoise(waterVec2(p.x,p.y-e)).x)/(2*e),2e-2f));
    }
    float low=1,high=0;for(int i=0;i<400;++i){const float h=waterHash(float(i%20),float(i/20));low=std::min(low,h);high=std::max(high,h);CHECK(h>=0&&h<1);}
    CHECK(low<.1f&&high>.9f); // spread over the range
}
static void eachMapKeepsItsPalette(){ // hue from its textures, tint from its shallow and deep colours
    const auto hue=waterVec3(.29f,.34f,.32f),shallow=waterVec3(.95f,1,.85f),deep=waterVec3(.5f,.5f,.5f);
    const auto top=waterBodyColour(hue,shallow,deep,6,0);CHECK(near(top.x/top.z,(.29f*.95f)/(.32f*.85f))); // same colour,
    CHECK(luma(top)>1.4f*luma(hue*shallow)); // but brighter: sunlight scattered back up from shallow water
    const auto mid=waterBodyColour(hue,shallow,deep,6,6);CHECK(near(mid.y,.34f*.5f));
    const auto bottom=waterBodyColour(hue,shallow,deep,6,60);CHECK(luma(bottom)<luma(mid));CHECK(bottom.x>=0&&bottom.y>=0&&bottom.z>=0);
}
static void seeThroughAsTheMapSays(){ // the original's depth alpha, per pixel
    CHECK(waterAlpha(-1,3,.1f)==.1f);CHECK(waterAlpha(1.5f,3,.1f)==.5f);CHECK(waterAlpha(9,3,.1f)==1);
    CHECK(waterAlpha(.2f,0,.5f)==1);CHECK(waterAlpha(0,0,.5f)==0);
}
static void shadingStaysInRange(){
    const auto hue=waterVec3(.29f,.34f,.32f),tint=waterVec3(.9f,.9f,.9f),sun=normalize(waterVec3(.3f,.7f,.5f));
    for(int i=0;i<300;++i){
        const auto view=normalize(waterVec3(std::sin(i*.1f),.05f+(i%10)*.1f,std::cos(i*.1f)));
        const auto c=waterShade(hue,tint,tint,5,1.5f,.2f,(i%40)*.5f-2,(i%33)*1.f,waterVec2(i*3.1f,i*1.7f),view,.002f+(i%7)*.3f,i*.2f,
            waterVec2(.6f,.8f),1,sun,waterVec3(1,1,.9f),waterVec3(.8f,.8f,.75f),waterVec3(.4f,.4f,.45f),waterVec3(.7f,.75f,.8f),waterVec3(.4f,.55f,.75f));
        CHECK(std::isfinite(c.x)&&std::isfinite(c.y)&&std::isfinite(c.z)&&std::isfinite(c.w));
        CHECK(c.x>=0&&c.y>=0&&c.z>=0&&c.w>=0&&c.w<=1);
    }
    const auto down=waterShade(hue,tint,tint,5,1.5f,.2f,.1f,20,waterVec2(3,4),waterVec3(0,1,0),.01f,0,waterVec2(.6f,.8f),1,sun,
        waterVec3(1,1,1),waterVec3(.8f,.8f,.8f),waterVec3(.4f,.4f,.4f),waterVec3(.7f,.7f,.7f),waterVec3(.5f,.6f,.8f));
    CHECK(down.w<.5f); // looking down into shallow water away from the surf, the sand shows through
    const auto clear=waterShade(hue,tint,tint,5,3,.2f,1,20,waterVec2(3,4),waterVec3(0,1,0),.01f,0,waterVec2(.6f,.8f),1,sun,
        waterVec3(1,1,1),waterVec3(.8f,.8f,.8f),waterVec3(.4f,.4f,.4f),waterVec3(.7f,.7f,.7f),waterVec3(.5f,.6f,.8f));
    CHECK(clear.w>.37f); // a metre deep, even on a map whose water stays clear to 3 m, the water's colour shows
}
static void wavesComeFromOneSum(){ // height and slope from the same phases, as the shader works them out once
    for(int i=0;i<30;++i){
        const auto p=waterVec2(i*5.3f,i*-2.2f);const auto w=waterSurfaceWaves(p,i*.4f,wind,.01f,.8f);
        CHECK(near(w.x,waterSurfaceHeight(p,i*.4f,wind,.01f,.8f)));
        const auto s=waterSurfaceSlope(p,i*.4f,wind,.01f,.8f);CHECK(near(w.y,s.x));CHECK(near(w.z,s.y));
    }
}
static void distantFoamDoesNotFlicker(){ // seen from far out, the foam's pattern evens out
    const auto hue=waterVec3(.29f,.34f,.32f),tint=waterVec3(.9f,.9f,.9f),sun=normalize(waterVec3(.3f,.7f,.5f));
    float low=1,high=0;
    for(int i=0;i<40;++i){
        const auto c=waterShade(hue,tint,tint,5,1.5f,.2f,.3f,1,waterVec2(i*.9f,i*1.3f),normalize(waterVec3(.2f,.05f,1)),40,0,
            waterVec2(.6f,.8f),1,sun,waterVec3(1,1,1),waterVec3(.8f,.8f,.8f),waterVec3(.4f,.4f,.4f),waterVec3(.7f,.7f,.7f),waterVec3(.5f,.6f,.8f));
        low=std::min(low,c.w);high=std::max(high,c.w);
    }
    CHECK(high-low<.2f);
}
static void aboveDryGroundTheMapDecides(){ // a map whose water fades out at the edge keeps doing so
    const auto hue=waterVec3(.29f,.34f,.32f),tint=waterVec3(.9f,.9f,.9f),sun=normalize(waterVec3(.3f,.7f,.5f));
    const auto c=waterShade(hue,tint,tint,5,1.5f,0,-.5f,0,waterVec2(3,4),normalize(waterVec3(0,.1f,1)),.01f,0,waterVec2(.6f,.8f),1,sun,
        waterVec3(1,1,1),waterVec3(.8f,.8f,.8f),waterVec3(.4f,.4f,.4f),waterVec3(.7f,.7f,.7f),waterVec3(.5f,.6f,.8f));
    CHECK(c.w<.05f);
}
// How well the waves' slopes at 256 places spread over 750 m match the same places moved by 60 to
// 300 m (1 is a perfect repeat). A handful of straight waves repeats almost exactly, which shows as
// one lattice across the whole sea.
static float bestRepeat(float footprint){
    float2 at[256],here[256];
    for(int i=0;i<256;++i){
        at[i]=waterVec2(47.f*(i%16)+3.1f*(i/16),47.f*(i/16)-2.3f*(i%16));here[i]=waterSurfaceSlope(at[i],3.7f,wind,footprint,1);
    }
    float best=0;
    for(float sx=-300;sx<=300;sx+=10)for(float sz=-300;sz<=300;sz+=10){
        if(sx*sx+sz*sz<60*60)continue;
        float both=0,first=0,second=0;
        for(int i=0;i<256;++i){
            const auto moved=waterSurfaceSlope(waterVec2(at[i].x+sx,at[i].y+sz),3.7f,wind,footprint,1);
            both+=dot(here[i],moved);first+=dot(here[i],here[i]);second+=dot(moved,moved);
        }
        best=std::max(best,both/std::sqrt(first*second+1e-20f));
    }
    return best;
}
static void theSeaDoesNotRepeat(){ // close by and far away, where only the longer waves are left
    CHECK(bestRepeat(.05f)<.5f);CHECK(bestRepeat(1.5f)<.5f);
}
// The same within a 64 m patch: how well the slopes at 256 places match the same places moved by
// 10 to 50 m. Two or three waves crossing would make a small lattice of bright spots there.
static float bestRepeatNearby(float2 corner,float footprint){
    float2 here[256];
    for(int i=0;i<256;++i)here[i]=waterSurfaceSlope(waterVec2(corner.x+4.f*(i%16),corner.y+4.f*(i/16)),3.7f,wind,footprint,1);
    float best=0;
    for(float sx=-50;sx<=50;sx+=4)for(float sz=-50;sz<=50;sz+=4){
        if(sx*sx+sz*sz<10*10)continue;
        float both=0,first=0,second=0;
        for(int i=0;i<256;++i){
            const auto moved=waterSurfaceSlope(waterVec2(corner.x+4.f*(i%16)+sx,corner.y+4.f*(i/16)+sz),3.7f,wind,footprint,1);
            both+=dot(here[i],moved);first+=dot(here[i],here[i]);second+=dot(moved,moved);
        }
        best=std::max(best,both/std::sqrt(first*second+1e-20f));
    }
    return best;
}
static void noPatchOfSeaRepeatsItself(){ // close by, and a few hundred metres out
    for(int patch=0;patch<2;++patch){
        const auto corner=waterVec2(137.f*patch-300,91.f*patch+40);
        CHECK(bestRepeatNearby(corner,.05f)<.5f);CHECK(bestRepeatNearby(corner,1)<.5f);
    }
}
static void wavesTooSmallToDrawAreCounted(){ // their slopes, as a variance, roughen the reflection instead
    const auto p=waterVec2(12,-7);
    CHECK(waterSurfaceWaves(p,1,wind,.001f,1).w<1e-5f);
    float before=0;
    // The 3 m waves start to go at 0.5 m, the 43 m swell last.
    for(float footprint:{.5f,1.f,2.f,4.f,8.f}){const float unseen=waterSurfaceWaves(p,1,wind,footprint,1).w;CHECK(unseen>before);before=unseen;}
    const float all=waterSurfaceWaves(p,1,wind,1000,1).w;CHECK(all>before);CHECK(near(waterSurfaceWaves(p,1,wind,1000,.5f).w,all*.25f,1e-5f));
}
static void farAwayTheSwellIsSoft(){ // seen low over the sea, a few hundred metres out: no bright stripes
    const auto hue=waterVec3(.26f,.35f,.36f),tint=waterVec3(.9f,.9f,.9f),sun=normalize(waterVec3(.63f,.66f,-.41f));
    float low=1,high=0;
    for(int i=0;i<300;++i){
        const auto c=waterShade(hue,tint,tint,5,1.5f,.2f,30,32,waterVec2(500+.37f*i,300+1.9f*i),normalize(waterVec3(.3f,.1f,-1)),2.5f,3.7f,
            waterVec2(1,0),1,sun,waterVec3(1,1,1),waterVec3(.8f,.8f,.8f),waterVec3(.4f,.4f,.4f),waterVec3(.81f,.83f,.92f),waterVec3(.74f,.76f,.84f));
        low=std::min(low,luma(waterVec3(c.x,c.y,c.z)));high=std::max(high,luma(waterVec3(c.x,c.y,c.z)));
    }
    CHECK(high-low<.2f);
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
    RUN(theHueIsTheTexturesColourMadeRicher);
    RUN(noiseIsSmoothAndItsSlopeIsRight);
    RUN(eachMapKeepsItsPalette);
    RUN(seeThroughAsTheMapSays);
    RUN(shadingStaysInRange);
    RUN(wavesComeFromOneSum);
    RUN(distantFoamDoesNotFlicker);
    RUN(aboveDryGroundTheMapDecides);
    RUN(farAwayTheSwellIsSoft);
    RUN(wavesTooSmallToDrawAreCounted);
    RUN(theSeaDoesNotRepeat);
    RUN(noPatchOfSeaRepeatsItself);
    std::cout<<"20 water tests passed"<<std::endl;
}
