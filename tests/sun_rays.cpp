// SPDX-License-Identifier: GPL-3.0-or-later
// Sun rays (0.15.0): when they show, and how last frame's are moved onto this one.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/sun_rays.cpp on a Mac.
#include "sun_rays.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}

// Full with the sun in the view, fading as it leaves past the edge, none behind the eye.
static void theRaysNeedTheSunInOrNearTheView(){
    CHECK(sunRayReach(simd::float2{0,.2f},1)==1);CHECK(sunRayReach(simd::float2{.9f,-.5f},1)==1);
    CHECK(sunRayReach(simd::float2{1.3f,0},1)>0&&sunRayReach(simd::float2{1.3f,0},1)<1);
    CHECK(sunRayReach(simd::float2{1.7f,0},1)==0);CHECK(sunRayReach(simd::float2{0,0},-.5f)==0);CHECK(sunRayReach(simd::float2{0,0},.01f)==0);
}
// The screen's place of the sun: x right, y down, 0 to 1.
static void theSunsPlaceOnTheScreen(){
    const auto uv=sunRayScreen(simd::float2{1,1});CHECK(near(uv.x,1)&&near(uv.y,0));
    const auto middle=sunRayScreen(simd::float2{0,0});CHECK(near(middle.x,.5f)&&near(middle.y,.5f));
}
// Last frame's rays move with the sun: where it was is where it is now.
static void lastFramesRaysFollowTheSun(){
    const simd::float2 then{.4f,.3f},now{.45f,.32f};
    const auto from=sunRayLookup(now,then,now);CHECK(near(from.x,then.x)&&near(from.y,then.y));
    const auto other=sunRayLookup(simd::float2{.1f,.9f},then,now);CHECK(near(other.x,.05f)&&near(other.y,.88f));
}
// Which rays a GPU and a map get (0.16.0): the full ones where the GPU can mark the sky, else (the
// iPad Pro 10.5's A10X) only through the gaps in the volumetric clouds, and none without them.
static void eachGPUGetsTheRaysItCanDraw(){
    CHECK(sunRayKind(true,true)==SunRayKind::Full&&sunRayKind(true,false)==SunRayKind::Full);
    CHECK(sunRayKind(false,true)==SunRayKind::CloudGaps);CHECK(sunRayKind(false,false)==SunRayKind::None);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theRaysNeedTheSunInOrNearTheView);
    RUN(theSunsPlaceOnTheScreen);
    RUN(lastFramesRaysFollowTheSun);
    RUN(eachGPUGetsTheRaysItCanDraw);
    std::cout<<"sun ray tests passed"<<std::endl;
}
