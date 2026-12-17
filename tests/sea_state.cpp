// SPDX-License-Identifier: GPL-3.0-or-later
// The sea under the weather: how far it rises, how fast, and the swell boats ride.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/sea_state.cpp on a Mac.
#include "sea_state.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}

static void clearWeatherLeavesTheSea(){
    const auto t=seaTarget(weatherLook(Weather::Clear));CHECK(t.rise==0&&t.swell==0);
    SeaState s;s.limit=1.5f;for(int i=0;i<1000;++i)s.step(weatherLook(Weather::Clear),.1f);CHECK(s.rise==0&&s.swell==0);
}
static void aStormLiftsItAMetreAndAHalf(){
    const auto rain=seaTarget(weatherLook(Weather::Rain)),storm=seaTarget(weatherLook(Weather::Storm));
    CHECK(near(storm.rise,1.5f)&&near(rain.rise,.5f,.02f));CHECK(near(storm.swell,.5f)&&rain.swell>.08f&&rain.swell<.2f);
    const auto snow=seaTarget(weatherLook(Weather::Snow)),blizzard=seaTarget(weatherLook(Weather::Blizzard));
    CHECK(snow.rise<.1f&&blizzard.rise>.7f&&blizzard.rise<storm.rise&&blizzard.swell<=.5f);
}
// The map's lowest dry place decides: never more than 30 cm over it. What is under already doesn't count.
static void noFlagIsDrowned(){
    CHECK(seaRiseLimit({})==seaHighestRise);CHECK(seaRiseLimit({5,9,20})==seaHighestRise);
    CHECK(near(seaRiseLimit({5,.07f,20}),.37f));CHECK(near(seaRiseLimit({-3,.5f}),.8f));
}
static void itTakesMinutesAndGoesBack(){
    SeaState s;s.limit=1.5f;const auto storm=weatherLook(Weather::Storm);float last=0;
    for(int i=0;i<60*30;++i){s.step(storm,1/30.f);CHECK(s.rise>=last&&s.rise-last<.001f);last=s.rise;}
    CHECK(s.rise>.3f&&s.rise<.7f); // a minute in
    for(int i=0;i<240*30;++i)s.step(storm,1/30.f);CHECK(s.rise==1.5f&&s.swell==.5f);
    for(int i=0;i<300*30;++i)s.step(WeatherLook{},1/30.f);CHECK(s.rise==0&&s.swell==0);
    SeaState low;low.limit=.37f;for(int i=0;i<600;++i)low.step(storm,1);CHECK(low.rise==.37f);
    SeaState none;for(int i=0;i<600;++i)none.step(storm,1);CHECK(none.rise==0&&none.swell==0); // no limit worked out: as the map has it
}
static void theSwellIsTheSameInShallowAndDeepCells(){
    // On the 16 m corners it is the waves themselves; between them a straight line, along either edge.
    for(int i=-40;i<40;++i)for(float t:{0.f,7.3f,900.f}){
        const float x=float(i*16),z=float(i*48-160);CHECK(near(swellmaths::seaSwellAt(x,z,t),swellmaths::seaSwellWave(x,z,t),1e-4f));
        const float a=swellmaths::seaSwellAt(x,z,t),b=swellmaths::seaSwellAt(x,z+16,t);
        CHECK(near(swellmaths::seaSwellAt(x,z+4,t),a+(b-a)*.25f,1e-4f));CHECK(near(swellmaths::seaSwellAt(x,z+12,t),a+(b-a)*.75f,1e-4f));
    }
    for(int i=0;i<5000;++i)CHECK(std::fabs(swellmaths::seaSwellAt(i*3.7f,i*1.9f,i*.3f))<=1.0001f);
}
static void beachesStayCalm(){
    CHECK(swellmaths::seaSwellDepth(-5)==0&&swellmaths::seaSwellDepth(.2f)==0&&swellmaths::seaSwellDepth(4)==1&&swellmaths::seaSwellDepth(50)==1);
    CHECK(swellmaths::seaSwellDepth(2)>.2f&&swellmaths::seaSwellDepth(2)<.8f);
}
static void theSlopeIsTheWaves(){
    for(int i=0;i<200;++i){
        const simd::float2 p{i*5.3f-300,i*2.1f};const float t=i*.7f,h=.05f;const auto s=swellmaths::seaSwellSlope(p,t);
        CHECK(near(s.x,(swellmaths::seaSwellWave(p.x+h,p.y,t)-swellmaths::seaSwellWave(p.x-h,p.y,t))/(2*h),2e-3f));
        CHECK(near(s.y,(swellmaths::seaSwellWave(p.x,p.y+h,t)-swellmaths::seaSwellWave(p.x,p.y-h,t))/(2*h),2e-3f));
    }
}
static void bigShipsBarelyRoll(){
    CHECK(seaSwellShare(5)==1&&seaSwellShare(14)==1);CHECK(seaSwellShare(56)<.3f&&seaSwellShare(130)<.12f&&seaSwellShare(130)>0);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(clearWeatherLeavesTheSea);
    RUN(aStormLiftsItAMetreAndAHalf);
    RUN(noFlagIsDrowned);
    RUN(itTakesMinutesAndGoesBack);
    RUN(theSwellIsTheSameInShallowAndDeepCells);
    RUN(beachesStayCalm);
    RUN(theSlopeIsTheWaves);
    RUN(bigShipsBarelyRoll);
    std::cout<<"sea state tests passed"<<std::endl;
}
