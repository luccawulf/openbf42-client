// SPDX-License-Identifier: GPL-3.0-or-later
// Explosion flashes and shake (0.18.0).
// clang++ -std=c++17 -Isrc tests/explosion_flash.cpp
#include "explosion_flash.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

static void theGamesExplosionEffectsAreKnown(){
    CHECK(isExplosionEffect("e_ExpGrenade"));CHECK(isExplosionEffect("E_EXPTANK"));CHECK(isExplosionEffect("e_BigExplosion"));
    CHECK(!isExplosionEffect("e_MuzzleFlash"));CHECK(!isExplosionEffect("e_Exhaust"));CHECK(!isExplosionEffect(""));
}
// A flash fades over a third of a second; the four nearest the eye are lit.
static void aFlashFadesQuickly(){
    ExplosionFlashes f;f.add(simd::float3{0,0,10},1.0);
    auto lit=f.lit(1.0,simd::float3{0,0,0});CHECK(lit.size()==1&&lit[0].strength>.99f);
    CHECK(f.lit(1.2,simd::float3{0,0,0})[0].strength<lit[0].strength);CHECK(f.lit(1.4,simd::float3{0,0,0}).empty());
    for(int i=0;i<6;++i)f.add(simd::float3{float(i)*100,0,0},2.0);
    const auto many=f.lit(2.0,simd::float3{0,0,0});CHECK(many.size()==4&&many[0].position.x==0&&many[3].position.x==300);
}
// The view shakes for close ones only (within 60 m), the nearer the more, for half a second.
static void closeOnesShakeTheView(){
    ExplosionFlashes f;f.add(simd::float3{0,0,10},5.0);
    CHECK(f.shake(5.05,simd::float3{0,0,0})>.7f);CHECK(f.shake(5.6,simd::float3{0,0,0})==0);
    CHECK(f.shake(5.05,simd::float3{0,0,100})==0);
}
// Far ones (beyond 300 m) light nothing, so the shader's flash maths runs only for near ones.
static void farOnesLightNothing(){
    ExplosionFlashes f;f.add(simd::float3{0,0,350},1.0);f.add(simd::float3{0,0,250},1.0);
    const auto lit=f.lit(1.0,simd::float3{0,0,0});CHECK(lit.size()==1&&lit[0].position.z==250);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theGamesExplosionEffectsAreKnown);
    RUN(aFlashFadesQuickly);
    RUN(closeOnesShakeTheView);
    RUN(farOnesLightNothing);
    std::cout<<"explosion flash tests passed"<<std::endl;
}
