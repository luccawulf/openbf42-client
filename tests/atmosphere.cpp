// SPDX-License-Identifier: GPL-3.0-or-later
// The time of day and the air (0.15.0): dawn and its ground mist, the wet look of rain.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/atmosphere.cpp on a Mac.
#include "time_of_day.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}

static void theSettingChoosesTheTimeOfDay(){
    CHECK(chooseTimeOfDay(0,7)==TimeOfDay::Day);CHECK(chooseTimeOfDay(1,7)==TimeOfDay::Dawn);
    CHECK(chooseTimeOfDay(9,7)==TimeOfDay::Day); // nonsense: the map's own day
    int dawns=0;for(uint32_t seed=0;seed<3000;++seed)dawns+=chooseTimeOfDay(2,seed)==TimeOfDay::Dawn;
    CHECK(dawns>850&&dawns<1150); // Random: one map in three
    CHECK(chooseTimeOfDay(1,7,true)==TimeOfDay::Day); // a night map keeps its night
    for(uint32_t seed=0;seed<300;++seed)CHECK(chooseTimeOfDay(2,seed,true)==TimeOfDay::Day);
}
static void aDryDayChangesNothing(){
    const auto a=atmosphereLook(TimeOfDay::Day,weatherLook(Weather::Clear));
    CHECK(a.tint.x==1&&a.tint.y==1&&a.tint.z==1);CHECK(a.fogTintAmount==0&&a.fogNear==1);
    CHECK(a.mistDensity==0&&a.skyAmount==0&&a.wet==0&&a.sheen==0);
    CHECK(a.sunTint.x==1&&a.sunTint.y==1&&a.sunTint.z==1);
}
static void dawnIsWarmLowAndMisty(){
    const auto a=atmosphereLook(TimeOfDay::Dawn,weatherLook(Weather::Clear));
    CHECK(a.tint.x>a.tint.z&&a.tint.y<1);CHECK(a.fogNear<1&&a.fogTintAmount>0);CHECK(a.mistDensity>0&&a.skyAmount>0);
    CHECK(a.sunTint.x>a.sunTint.z);CHECK(a.skyHorizon.x>a.skyZenith.x);
    CHECK(atmosphereLook(TimeOfDay::Dawn,weatherLook(Weather::Storm)).skyAmount<a.skyAmount); // a storm hides the glow
}
static void rainWetsTheWorld(){
    const auto rain=atmosphereLook(TimeOfDay::Day,weatherLook(Weather::Rain)),storm=atmosphereLook(TimeOfDay::Day,weatherLook(Weather::Storm));
    CHECK(rain.wet>0&&rain.sheen>0);CHECK(storm.wet>rain.wet&&storm.sheen>rain.sheen);
}
// The mist lies in the low ground: thick along the water, thin up a hill, the same either way along a line.
static void theMistIsThickestLow(){
    const float low=air::airMistDepth(10,10,100,10,.015f,16);CHECK(near(low,1.5f,.01f));
    CHECK(air::airMistDepth(110,110,100,10,.015f,16)<low*.01f);
    CHECK(near(air::airMistDepth(10,60,100,10,.015f,16),air::airMistDepth(60,10,100,10,.015f,16),1e-4f));
    CHECK(air::airMistDepth(10,60,100,10,.015f,16)<low&&air::airMistDepth(10,60,100,10,.015f,16)>0);
    CHECK(air::airMistDepth(-5,-5,100,10,.015f,16)==low); // below the water: as thick as at it
    CHECK(air::airMistDepth(10,10,0,10,.015f,16)==0&&air::airMistDepth(10,10,100,10,0,16)==0);
}
// Wet ground shows the sky most at a grazing look; a wall, or dry ground, not at all.
static void aWetRoadShinesAtAGrazingLook(){
    CHECK(air::airSheen(1,.05f,1,.6f)>air::airSheen(1,.95f,1,.6f));CHECK(air::airSheen(1,.95f,1,.6f)>0);
    CHECK(air::airSheen(0,.05f,1,.6f)==0);CHECK(air::airSheen(1,.05f,0,.6f)==0);CHECK(air::airSheen(1,0,1,1)<=1);
    CHECK(air::airDarken(0)==1&&air::airDarken(1)<1&&air::airDarken(1)>.5f);
}
static void theMistLiesOnTheWaterOrTheLowestGround(){
    CHECK(mistBase(12,-40)==12);CHECK(mistBase(-100,30)==30);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theSettingChoosesTheTimeOfDay);
    RUN(aDryDayChangesNothing);
    RUN(dawnIsWarmLowAndMisty);
    RUN(rainWetsTheWorld);
    RUN(theMistIsThickestLow);
    RUN(aWetRoadShinesAtAGrazingLook);
    RUN(theMistLiesOnTheWaterOrTheLowestGround);
    std::cout<<"atmosphere tests passed"<<std::endl;
}
