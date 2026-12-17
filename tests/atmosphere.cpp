// SPDX-License-Identifier: GPL-3.0-or-later
// The time of day and the air (0.15.0): dawn and its ground mist, the wet look of rain.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/atmosphere.cpp on a Mac.
#include "time_of_day.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}

static void theSettingChoosesTheTimeOfDay(){
    CHECK(chooseTimeOfDay(0,7)==TimeOfDay::Day);CHECK(chooseTimeOfDay(1,7)==TimeOfDay::Dawn);
    CHECK(chooseTimeOfDay(9,7)==TimeOfDay::Day); // nonsense: the map's own day
    int dawns=0;for(uint32_t seed=0;seed<3000;++seed)dawns+=chooseTimeOfDay(2,seed)==TimeOfDay::Dawn;
    CHECK(dawns>350&&dawns<650); // Random: a dawn one map in six (and a dusk one in six, 0.18.0)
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
    const auto after=atmosphereLook(TimeOfDay::Day,weatherLook(Weather::Clear),.5f);CHECK(after.wet==.5f&&after.sheen>0); // the rain gone, still wet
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
static void snowLiesFlatAndInPatches(){
    CHECK(air::airSnowLies(0,1,0,0)==0);CHECK(air::airSnowLies(1,1,1,0)==1&&air::airSnowLies(1,1,0,0)==1); // whole at the end
    CHECK(air::airSnowLies(1,0,0,0)==0&&air::airSnowLies(1,.3f,0,1)==0); // never on a wall
    CHECK(air::airSnowLies(.4f,1,.2f,0)==1&&air::airSnowLies(.4f,1,.9f,0)==0); // the hollows first
    for(float cover:{.15f,.35f,.6f,.8f,1.f}){ // far off the patches' average: as white as near
        double sum=0;int n=0;for(int a=0;a<100;++a)for(int b=0;b<100;++b,++n)sum+=air::airSnowLies(cover,1,.45f*(float(a)+.5f)/100+.55f*(float(b)+.5f)/100,0);
        CHECK(near(float(sum/n),air::airSnowLies(cover,1,.5f,1),.08f));
    }
    CHECK(air::airSnowLight(.1f,.3f)<air::airSnowLight(.4f,.3f)&&air::airSnowLight(1,.3f)==1);
}
static void theMistLiesOnTheWaterOrTheLowestGround(){
    CHECK(mistBase(12,-40)==12);CHECK(mistBase(-100,30)==30);
}
// The ground's slopes for the wet look (0.16.0): smooth, from the heightmap once a map, so the shine
// flows over the hills instead of showing each triangle. Up is green; a slope rising to +x leans to -x.
static void theGroundsSlopesComeFromItsHeights(){
    const uint32_t side=8;std::vector<float> flat(side*side,20.f);
    const auto n=groundNormals(flat,side,64);CHECK(n.size()==side*side*4);
    for(size_t i=0;i<side*side;++i){CHECK(n[i*4]>=127&&n[i*4]<=128&&n[i*4+1]==255&&n[i*4+2]>=127&&n[i*4+2]<=128&&n[i*4+3]==255);}
    std::vector<float> ramp(side*side);for(uint32_t z=0;z<side;++z)for(uint32_t x=0;x<side;++x)ramp[z*side+x]=float(x)*8; // 1 in 1 over 8 m cells
    const auto r=groundNormals(ramp,side,64);const size_t mid=(4*side+4)*4;
    CHECK(r[mid]<100&&r[mid+2]>=127&&r[mid+2]<=128&&r[mid+1]<230); // leans back from the rise, not sideways
    // The ground repeats past the map's edge (Terrain::renderHeight wraps), so the edges take the other side
    // as their neighbour: here the drop from the top of the ramp back to its foot leans them the other way.
    CHECK(r[(4*side+0)*4]>156&&r[(4*side+side-1)*4]>156);
    std::vector<float> wave(side*side);for(uint32_t z=0;z<side;++z)for(uint32_t x=0;x<side;++x)wave[z*side+x]=x%2?4.f:0.f;
    const auto w=groundNormals(wave,side,64);CHECK(w[(4*side+0)*4]>=127&&w[(4*side+0)*4]<=128); // a repeating pattern meets itself
}
// And for the distance a smaller copy at each halving (mipmaps), from heights averaged in squares of
// four, so the shine far off doesn't shimmer.
static void theSlopesHaveAHalvingForEachDistance(){
    const uint32_t side=16;std::vector<float> ramp(side*side);for(uint32_t z=0;z<side;++z)for(uint32_t x=0;x<side;++x)ramp[z*side+x]=float(z)*4;
    const auto levels=groundNormalLevels(ramp,side,64);CHECK(levels.size()==5);
    for(size_t k=0;k<levels.size();++k){const size_t s=size_t(side>>k);CHECK(levels[k].size()==s*s*4);}
    const size_t inside=(2*4+2)*4; // away from the edges, which wrap
    CHECK(levels[2][inside+2]<100&&levels[2][inside]>=127&&levels[2][inside]<=128); // still leaning back from the rise, at a quarter size
}
// A very fine map (8192 samples a side came with build 248) starts at a halving that fits a phone's memory.
static void aFineMapStartsAtAHalving(){
    const uint32_t side=16;std::vector<float> ramp(side*side);for(uint32_t z=0;z<side;++z)for(uint32_t x=0;x<side;++x)ramp[z*side+x]=float(z)*4;
    const auto all=groundNormalLevels(ramp,side,64),small=groundNormalLevels(ramp,side,64,4);
    CHECK(groundNormalSide(side,4)==4&&groundNormalSide(side)==side&&groundNormalSide(8192)==2048&&groundNormalSide(6,4)==3);
    CHECK(small.size()==3);for(size_t k=0;k<small.size();++k)CHECK(small[k]==all[k+2]); // the same slopes, without the two finest
}
// Dusk (0.18.0, setting 3: the earlier values keep their meaning): warmer and redder than dawn, a red
// horizon, little mist. Random gives dawn or dusk a map in six each.
static void duskIsRedderThanDawn(){
    CHECK(chooseTimeOfDay(3,7)==TimeOfDay::Dusk);CHECK(chooseTimeOfDay(3,7,true)==TimeOfDay::Day);
    int dawn=0,dusk=0;for(uint32_t seed=0;seed<3000;++seed){const auto t=chooseTimeOfDay(2,seed);dawn+=t==TimeOfDay::Dawn;dusk+=t==TimeOfDay::Dusk;}
    CHECK(dawn>350&&dawn<650&&dusk>350&&dusk<650);
    const auto d=atmosphereLook(TimeOfDay::Dusk,weatherLook(Weather::Clear)),a=atmosphereLook(TimeOfDay::Dawn,weatherLook(Weather::Clear));
    CHECK(d.sunTint.y<a.sunTint.y&&d.skyHorizon.y<a.skyHorizon.y);CHECK(d.mistDensity<a.mistDensity&&d.skyAmount>0);
    CHECK(std::string(timeOfDayName(TimeOfDay::Dusk))=="dusk");
}
// Storms lay a grey ground fog, rain a lighter one; a clear day none.
static void stormsLayGroundFog(){
    CHECK(atmosphereLook(TimeOfDay::Day,weatherLook(Weather::Clear)).mistDensity==0);
    const auto rain=atmosphereLook(TimeOfDay::Day,weatherLook(Weather::Rain)),storm=atmosphereLook(TimeOfDay::Day,weatherLook(Weather::Storm));
    CHECK(storm.mistDensity>rain.mistDensity&&rain.mistDensity>0);CHECK(storm.mistTint.x==storm.mistTint.z); // grey
    WeatherLook first=weatherLook(Weather::Rain);first.rain=.01f;CHECK(atmosphereLook(TimeOfDay::Day,first).mistDensity<.0005f); // it comes with the rain, not all at once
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
    RUN(snowLiesFlatAndInPatches);
    RUN(theGroundsSlopesComeFromItsHeights);
    RUN(theSlopesHaveAHalvingForEachDistance);
    RUN(aFineMapStartsAtAHalving);
    RUN(duskIsRedderThanDawn);
    RUN(stormsLayGroundFog);
    std::cout<<"atmosphere tests passed"<<std::endl;
}
