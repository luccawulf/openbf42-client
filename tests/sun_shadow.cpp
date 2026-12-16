// SPDX-License-Identifier: GPL-3.0-or-later
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/sun_shadow.cpp on a Mac.
#include "sun_shadow.hpp"
#include <cstdlib>
#include <iostream>

using simd::float3;using simd::float4;using simd::float4x4;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}
static float4 clip(const float4x4& m,float3 p){auto c=m*float4{p.x,p.y,p.z,1};return c/c.w;}
static const float3 eye{812,64,-377};

static void theViewerIsInTheMiddle(){
    const auto m=bf::sunShadowMatrix({.4f,.8f,-.3f},eye,45,150,2048);const auto c=clip(m,eye);
    CHECK(near(c.x,0,2e-3f));CHECK(near(c.y,0,2e-3f));CHECK(near(c.z,.5f));
}
static void pointsAlongTheSunRayFallOnTheSameSpot(){
    const float3 sun=bf::shadowSun({.4f,.8f,-.3f});const auto m=bf::sunShadowMatrix(sun,eye,45,150,2048);
    const float3 ground=eye+float3{10,-2,7};const auto a=clip(m,ground),b=clip(m,ground+sun*20.f);
    CHECK(near(a.x,b.x));CHECK(near(a.y,b.y));CHECK(b.z<a.z);CHECK(near(a.z-b.z,20/300.f));
}
static void theMapCoversTheRadius(){
    const auto m=bf::sunShadowMatrix({0,1,0},eye,45,150,2048);
    CHECK(std::fabs(clip(m,eye+float3{44,0,0}).x)+std::fabs(clip(m,eye+float3{44,0,0}).y)<1);
    const auto far=clip(m,eye+float3{60,0,0});CHECK(std::fabs(far.x)>1||std::fabs(far.y)>1);
}
static void itMovesInWholeTexels(){ // or the shadow edges would crawl while walking
    const float3 sun{.4f,.8f,-.3f};const float texel=2.f/2048;const float3 p=eye+float3{3,0,4};
    const auto a=clip(bf::sunShadowMatrix(sun,eye,45,150,2048),p),b=clip(bf::sunShadowMatrix(sun,eye+float3{1.37f,.2f,-.61f},45,150,2048),p);
    const float x=(a.x-b.x)/texel,y=(a.y-b.y)/texel;CHECK(near(x,std::round(x),.06f));CHECK(near(y,std::round(y),.06f));
}
static void aLowOrMissingSunIsRaised(){
    CHECK(bf::shadowSun({1,.02f,0}).y>.29f);CHECK(near(simd::length(bf::shadowSun({1,.02f,0})),1));
    CHECK(bf::shadowSun({0,0,0}).y==1);CHECK(bf::shadowSun({0,-1,0}).y>.29f);CHECK(near(bf::shadowSun({0,5,0}).y,1));
}
static void aPixelFindsItsPlaceOnTheMap(){ // through a camera at the eye, with reversed depth
    const float n=.05f,f=600,s=1.3f;float4x4 projection{float4{s,0,0,0},float4{0,s,0,0},float4{0,0,-n/(f-n),1},float4{0,0,n*f/(f-n),0}};
    const float a=.7f;float4x4 turn{float4{std::cos(a),0,std::sin(a),0},float4{0,1,0,0},float4{-std::sin(a),0,std::cos(a),0},float4{0,0,0,1}};
    const auto map=bf::sunShadowMatrix({.4f,.8f,-.3f},eye,45,150,2048);const auto back=bf::screenToShadow(map,eye,projection,turn);
    for(const float3 offset:{float3{2,-1.7f,9},float3{-12,3,30},float3{.3f,-.4f,1}}){
        const auto seen=projection*(turn*float4{offset.x,offset.y,offset.z,1});const auto ndc=seen/seen.w;if(seen.w<=0)continue;
        auto found=back*float4{ndc.x,ndc.y,ndc.z,1};found=found/found.w;const auto expected=clip(map,eye+offset);
        CHECK(near(found.x,expected.x,2e-3f));CHECK(near(found.y,expected.y,2e-3f));CHECK(near(found.z,expected.z,1e-3f));
    }
}
// On a map with a short view the scene is drawn into part of the depth range (a viewport from zn to 1, build 248),
// so the water beyond it keeps its place. A pixel's depth read in a shader is then the squeezed one.
static void aSqueezedDepthRangeIsUndone(){
    for(const float zn:{0.f,.00025f,.4f}){
        const auto m=bf::screenDepthWithin(zn);
        for(const float z:{0.f,.001f,.5f,1.f}){const auto p=m*float4{.3f,-.6f,zn+z*(1-zn),1};CHECK(near(p.x,.3f)&&near(p.y,-.6f)&&near(p.z/p.w,z,1e-4f)&&p.w==1);}
    }
}
static void shadowsAreAsDarkAsTheMapsShade(){
    CHECK(near(bf::shadowStrength({.2f,.2f,.2f},{.8f,.8f,.8f}),.35f));CHECK(near(bf::shadowStrength({.5f,.5f,.5f},{.5f,.5f,.5f}),.5f));
    CHECK(near(bf::shadowStrength({1,1,1},{0,0,0}),.75f));CHECK(near(bf::shadowStrength({0,0,0},{0,0,0}),.6f));
}
// Long shadows (0.11.2): a second, wider map that reaches from the ground up to planes near the
// flight ceiling, so a plane overhead throws its shadow onto the ground around the player.
static void theLongMapReachesPlanesOverhead(){
    const float3 sunVector{.4f,.8f,-.3f},sun=bf::shadowSun(sunVector),ground{812,60,-377};
    const auto reach=bf::shadowReach(sunVector,ground.y,-100,1500,250);
    const auto m=bf::sunShadowMatrixReaching(sunVector,ground,250,reach.towardSun,reach.awayFromSun,2048);
    const auto plane=clip(m,ground+sun*((1450-ground.y)/sun.y)),below=clip(m,float3{ground.x,-90.f,ground.z});
    CHECK(plane.z>0&&plane.z<1);CHECK(below.z>0&&below.z<1);
    CHECK(near(plane.x,0,2e-3f)&&near(plane.y,0,2e-3f)); // its shadow falls where the player stands
    CHECK(clip(m,ground).z>plane.z); // nearer the sun is nearer 0
}
static void aReachIsNeverNegative(){ // a player above the highest caster still has the ground below
    const auto reach=bf::shadowReach(float3{0,1,0},2000,-100,1500,250);CHECK(reach.towardSun>0);CHECK(reach.awayFromSun>=2100);
}
static void theEvenMatrixIsTheOldOne(){
    const float3 sun{.4f,.8f,-.3f};const auto a=bf::sunShadowMatrix(sun,eye,45,150,2048),b=bf::sunShadowMatrixReaching(sun,eye,45,150,150,2048);
    for(int c=0;c<4;++c)for(int r=0;r<4;++r)CHECK(near(a.columns[c][r],b.columns[c][r],1e-6f));
}
// The ground across the whole long square stays inside the map's depth, a low sun's too: the
// square's far corners sit much higher or lower along the sun than the player does.
static void theLongMapHoldsAllOfItsGround(){
    for(const float3 sunVector:{float3{.95f,.3f,0},float3{.5f,.7f,.5f},float3{0,1,0}}){
        const float3 ground{812,20,-377};const auto reach=bf::shadowReach(sunVector,ground.y,0,1500,250);
        const auto m=bf::sunShadowMatrixReaching(sunVector,ground,250,reach.towardSun,reach.awayFromSun,1024);
        int inSquare=0;
        for(float x=-1500;x<=1500;x+=25)for(float z=-1500;z<=1500;z+=25){
            const auto c=clip(m,float3{ground.x+x,0.f,ground.z+z});
            if(std::fabs(c.x)>=1||std::fabs(c.y)>=1)continue;
            ++inSquare;CHECK(c.z>0&&c.z<1);
        }
        CHECK(inSquare>100);
        const float3 sun=bf::shadowSun(sunVector);const float3 corner=ground+sun*((1450-ground.y)/sun.y); // a plane up high, its shadow at a corner
        CHECK(clip(m,corner).z>0);
    }
}
// With long shadows on, the near map takes only what casts wholly inside it (its middle and its
// depth); the long map takes the rest, planes overhead too, so nothing is drawn twice.
static void theNearMapTakesOnlyWhatFitsInIt(){
    const float3 sunVector{.4f,.8f,-.3f},sun=bf::shadowSun(sunVector);
    CHECK(bf::castsIntoNearShadow(sunVector,eye,eye+float3{10,0,-8},30,140));
    CHECK(!bf::castsIntoNearShadow(sunVector,eye,eye+sun*400.f,30,140)); // a plane overhead: too high for the near map
    CHECK(!bf::castsIntoNearShadow(sunVector,eye,eye+float3{60,0,0},30,140));
}
// Which drawn things go into the long map: those whose shadow lands in its square, however high.
static void aPlaneOverheadCastsIntoTheLongSquare(){
    const float3 sunVector{.4f,.8f,-.3f},sun=bf::shadowSun(sunVector);
    CHECK(bf::castsIntoShadowSquare(sunVector,eye,eye+sun*900.f,250));
    CHECK(bf::castsIntoShadowSquare(sunVector,eye,eye+float3{100,0,100},250));
    CHECK(!bf::castsIntoShadowSquare(sunVector,eye,eye+float3{2000,0,0},250));
}
// The offset that keeps a surface from shadowing itself, in metres along a map's depth.
static void theDepthOffsetIsInMetres(){
    CHECK(near(bf::shadowDepthOffset(.12f,300),.0004f,1e-6f));CHECK(near(bf::shadowDepthOffset(.5f,5000),1e-4f,1e-7f));
}

// Under a cloud's shadow a slope turned away from the sun is no brighter than one facing it (0.15.0:
// skipping the turned-away faces left them bright in the triangles' shapes). Things' shadows still
// skip them: their own shade is already there.
static void aCloudShadowsEveryFace(){
    const float shade=.5f,cloud=.15f;
    CHECK(near(bf::shadowLightShare(false,1,cloud,shade),bf::shadowLightShare(true,1,cloud,shade)));
    CHECK(bf::shadowLightShare(false,1,cloud,shade)<1);
    CHECK(near(bf::shadowLightShare(false,0,1,shade),1)); // a thing's shadow on a turned-away face
    CHECK(near(bf::shadowLightShare(true,0,1,shade),shade));CHECK(near(bf::shadowLightShare(true,1,1,shade),1));
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theViewerIsInTheMiddle);
    RUN(pointsAlongTheSunRayFallOnTheSameSpot);
    RUN(theMapCoversTheRadius);
    RUN(itMovesInWholeTexels);
    RUN(aLowOrMissingSunIsRaised);
    RUN(aPixelFindsItsPlaceOnTheMap);
    RUN(aSqueezedDepthRangeIsUndone);
    RUN(shadowsAreAsDarkAsTheMapsShade);
    RUN(theLongMapReachesPlanesOverhead);
    RUN(aReachIsNeverNegative);
    RUN(theEvenMatrixIsTheOldOne);
    RUN(aPlaneOverheadCastsIntoTheLongSquare);
    RUN(theDepthOffsetIsInMetres);
    RUN(theLongMapHoldsAllOfItsGround);
    RUN(theNearMapTakesOnlyWhatFitsInIt);
    RUN(aCloudShadowsEveryFace);
    std::cout<<"14 shadow tests passed"<<std::endl;
}
