// SPDX-License-Identifier: GPL-3.0-or-later
// Rain splashes and boat wakes (0.18.0).
// clang++ -std=c++17 -Isrc tests/splashes.cpp
#include "splashes.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

// Splashes pop on the ground round the eye, none on the water, more in heavier rain, none without rain.
static void splashesPopOnTheGroundRoundTheEye(){
    const simd::float3 eye{500,30,500};auto ground=[](float x,float){return x<495?2.f:20.f;}; // water (level 5) west of x=495
    const auto light=rainSplashes(eye,10.0,.3f,400,ground,5),heavy=rainSplashes(eye,10.0,1,400,ground,5);
    CHECK(!light.empty()&&heavy.size()>light.size());CHECK(rainSplashes(eye,10.0,0,400,ground,5).empty());
    for(const auto& s:heavy){
        CHECK(std::hypot(s.at.x-eye.x,s.at.z-eye.z)<=SplashLook::reach+1e-3f);CHECK(s.at.y==20.f);CHECK(s.life>=0&&s.life<1);
    }
    const auto later=rainSplashes(eye,10.4,1,400,ground,5);CHECK(later.size()>0&&(later[0].at.x!=heavy[0].at.x||later[0].life!=heavy[0].life)); // they come and go
}
// A moving boat leaves a trail that widens and fades over eight seconds; a still one leaves none.
static void aMovingBoatLeavesAWake(){
    BoatWakes w;for(int i=0;i<=8;++i)w.add(7,simd::float3{float(i)*2.5f,5,0},i*.25); // 10 m/s
    const auto pieces=w.pieces(2.0);CHECK(pieces.size()>=6);
    float lastWidth=1e9f;for(const auto& p:pieces){CHECK(p.alpha>0&&p.alpha<=BoatWakes::startAlpha+1e-4f);CHECK(p.width<=lastWidth+1e-4f);lastWidth=p.width;} // newest first: narrowest last? (oldest widest)
    CHECK(w.pieces(11).empty()); // gone after eight seconds
    BoatWakes still;for(int i=0;i<=8;++i)still.add(3,simd::float3{0,5,0},i*.25);CHECK(still.pieces(2.0).empty());
}
// A boat that respawns (or jumps) far away leaves no foam across the map between the two places.
static void aJumpLeavesNoFoamAcross(){
    BoatWakes w;for(int i=0;i<=4;++i)w.add(7,simd::float3{float(i)*2.5f,5,0},i*.25);
    for(int i=0;i<=4;++i)w.add(7,simd::float3{800+float(i)*2.5f,5,0},1.25+i*.25);
    for(const auto& p:w.pieces(2.5))CHECK(std::fabs(p.b.x-p.a.x)<30);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(splashesPopOnTheGroundRoundTheEye);
    RUN(aMovingBoatLeavesAWake);
    RUN(aJumpLeavesNoFoamAcross);
    std::cout<<"splash tests passed"<<std::endl;
}
