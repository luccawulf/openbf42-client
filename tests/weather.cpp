// SPDX-License-Identifier: GPL-3.0-or-later
// The weather: which one a map gets, how it changes the light and fog, and the lightning's timing.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/weather.cpp on a Mac.
#include "weather.hpp"
#include "weather_lens.hpp"
namespace lens=bf::lens;
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}

static void theSettingChoosesTheWeather(){
    CHECK(chooseWeather(0,7)==Weather::Clear);CHECK(chooseWeather(1,7)==Weather::Rain);CHECK(chooseWeather(2,7)==Weather::Storm);
    CHECK(chooseWeather(9,7)==Weather::Clear); // nonsense: clear
}
static void randomIsMostlyClear(){ // about half clear, a third rain, the rest storm
    int counts[3]={0,0,0};for(uint32_t seed=0;seed<3000;++seed)++counts[int(chooseWeather(3,seed))];
    CHECK(counts[0]>1300&&counts[0]<1700);CHECK(counts[1]>750&&counts[1]<1050);CHECK(counts[2]>450&&counts[2]<750);
}
static void clearChangesNothing(){
    const auto look=weatherLook(Weather::Clear);CHECK(look.overcast==0&&look.rain==0&&look.lightning==0&&look.cloudCover<0);
    const auto light=weatherLight(look);CHECK(light.sun==1&&light.shade==1&&light.fogStart==1&&light.fogEnd==1&&light.fogGrey==0);
    CHECK(weatherSkyVeil(look)==0);
}
static void aStormIsDarkerThanRain(){
    const auto rain=weatherLook(Weather::Rain),storm=weatherLook(Weather::Storm);
    CHECK(rain.rain>0&&rain.lightning==0);CHECK(storm.rain>rain.rain&&storm.lightning>0&&storm.wind>rain.wind);
    CHECK(storm.cloudCover>rain.cloudCover&&rain.cloudCover>.45f); // more cloud than Wake's approved 45%
    const auto a=weatherLight(rain),b=weatherLight(storm);
    CHECK(b.sun<a.sun&&a.sun<1);CHECK(b.fogEnd<a.fogEnd&&a.fogEnd<1);CHECK(b.fogGrey>a.fogGrey);CHECK(b.sun>.2f&&b.shade>.6f); // never black
    CHECK(weatherSkyVeil(storm)>weatherSkyVeil(rain));
}
// The whole world drawn dimmer under the weather (terrain, lightmapped buildings, soldiers, vehicles).
static void theWorldDimsUnderCloud(){
    CHECK(weatherDim(weatherLook(Weather::Clear))==1);
    const float rain=weatherDim(weatherLook(Weather::Rain)),storm=weatherDim(weatherLook(Weather::Storm));
    CHECK(storm<rain&&rain<1);CHECK(storm>.45f); // a storm is dark, never black
}
static void greyKeepsTheBrightness(){
    const simd::float3 blue{.3f,.5f,.9f},g=greyed(blue,1);CHECK(near(g.x,g.y)&&near(g.y,g.z));
    const auto same=greyed(blue,0);CHECK(near(same.x,.3f)&&near(same.z,.9f));
}
// Lightning comes from the clock alone, so it is the same however often it is asked about.
static void noStormNoLightning(){
    for(double t=0;t<600;t+=.25)CHECK(lightningFlash(lightningNear(t,0),t)==0);
}
static void aStormStrikesEveryFewSeconds(){
    int strikes=0;int64_t last=-1;
    for(double t=0;t<600;t+=.05){const auto s=lightningNear(t,1);if(s.any&&int64_t(s.start*1000)!=last){last=int64_t(s.start*1000);++strikes;}}
    CHECK(strikes>=55&&strikes<=90); // ten minutes of a full storm: one every 7 to 11 seconds
    const auto a=lightningNear(123.4,1),b=lightningNear(123.4,1);CHECK(a.start==b.start&&a.distance==b.distance);
}
static void aFlashIsSharpAndDiesAway(){
    LightningStrike s;s.any=true;s.start=10;s.distance=1000;s.strokes=1;
    CHECK(lightningFlash(s,9.99)==0);CHECK(lightningFlash(s,10.01)>.6f);CHECK(lightningFlash(s,10.5)<.05f);
    s.strokes=3;CHECK(lightningFlash(s,10.21)>.5f); // the third stroke
    LightningStrike far=s;far.distance=7000;CHECK(lightningFlash(far,10.01)<lightningFlash(s,10.01));
}
static void thunderComesAtTheSpeedOfSound(){
    CHECK(near(float(thunderDelay(343)),1));CHECK(near(float(thunderDelay(3430)),10));
    LightningStrike s;s.any=true;s.bolt=true;s.distance=400;CHECK(thunderKind(s)==Thunder::Close);
    s.distance=4000;CHECK(thunderKind(s)==Thunder::Distant);s.bolt=false;CHECK(thunderKind(s)==Thunder::Cloud);
}
// A bolt's channel: from the cloud base to the ground, jagged, with a few branches that end in the air.
static void aBoltRunsFromTheCloudsToTheGround(){
    const simd::float3 top{100,450,-300},bottom{130,0,-280};const auto bolt=boltPath(top,bottom,42);
    CHECK(bolt.points.size()>=129);CHECK(!bolt.segments.empty()&&bolt.segments.size()==bolt.widths.size());
    CHECK(near(bolt.points.front().y,450)&&near(bolt.points[128].y,0)); // the main channel's ends
    float straight=0;for(size_t i=1;i<=128;++i)straight=std::max(straight,std::fabs(bolt.points[i].x-(100+30*(1-bolt.points[i].y/450))));
    CHECK(straight>2&&straight<120); // jagged, but it gets there
    int branches=0;for(size_t i=0;i<bolt.segments.size();++i)if(bolt.widths[i]<bolt.widths[0])++branches;
    CHECK(branches>0);
    const auto again=boltPath(top,bottom,42);CHECK(again.points.size()==bolt.points.size()&&near(again.points[60].x,bolt.points[60].x));
}

// Drops on the lens: none without rain; in rain some squares hold a drop that swells over half a second,
// sits, and dries; more of them, and more running drops, in heavier rain.
static void noRainNoDropsOnTheLens(){
    // (with no rain the lens isn't drawn at all: drawWeather asks only while it rains)
    int wet=0,storm=0;
    for(int x=0;x<40;++x)for(int y=0;y<20;++y){wet+=lens::lensDropLife(float(x),float(y),30,.3f)>0;storm+=lens::lensDropLife(float(x),float(y),30,1)>0;}
    CHECK(storm>wet&&wet>0);
    int runners=0,stormRunners=0;for(int c=0;c<200;++c){runners+=lens::lensRunnerAt(float(c),10,.2f)>=0;stormRunners+=lens::lensRunnerAt(float(c),10,1)>=0;}
    CHECK(stormRunners>runners);
}
static void aDropSwellsSitsAndDries(){
    float most=0;int changes=0;float last=0;
    for(float t=0;t<120;t+=.05f){const float life=lens::lensDropLife(4,9,t,1);CHECK(life>=0&&life<=1);most=std::max(most,life);if((life>0)!=(last>0))++changes;last=life;}
    CHECK(near(most,1));CHECK(changes>=2); // it came and went
    const auto at=lens::lensDropPlace(4,9,33);CHECK(at.x>=.25f&&at.x<=.75f&&at.y>=.25f&&at.y<=.75f);
    const float size=lens::lensDropSize(4,9,33);CHECK(size>=.15f&&size<=.32f);
}
static void aRunnerRunsDownTheView(){
    float column=-1;for(int c=0;c<50&&column<0;++c)if(lens::lensRunnerAt(float(c),0,1)>=0||lens::lensRunnerAt(float(c),20,1)>=0)column=float(c);
    CHECK(column>=0);float lastY=-1;int down=0;
    for(float t=0;t<40;t+=.1f){const float y=lens::lensRunnerAt(column,t,1);if(y>=0&&lastY>=0&&y>lastY)++down;CHECK(y<=1);lastY=y;}
    CHECK(down>10);
}
// Storms bend the trees further (at the map's own pace: faster would reach the game's sway clamp
// sooner and leave them frozen bent); a clear day leaves them as the map has them.
static void stormsBendTheTrees(){
    const auto clear=weatherLook(Weather::Clear),storm=weatherLook(Weather::Storm);
    CHECK(weatherSwayRange(2,clear)==2);CHECK(weatherSwayRange(2,storm)>3);CHECK(weatherGust(storm)>weatherGust(weatherLook(Weather::Rain)));
}
// The drops worked out once a frame: inside the view, their own size, more in heavier rain, and the
// running drops by their column.
static void theLensDropsAreWorkedOutOnceAFrame(){
    const auto light=bf::lensDropsNow(1.333f,30,.3f),heavy=bf::lensDropsNow(1.333f,30,1);
    CHECK(heavy.size()>light.size()&&!light.empty());
    int runners=0;
    for(const auto& d:heavy){
        if(d.z<0){++runners;CHECK(d.y>=0&&d.y<=1&&d.x>0&&d.x<1.34f);continue;}
        CHECK(d.x>=0&&d.x<=1.36f&&d.y>=0&&d.y<=1.05f);CHECK(d.z>0&&d.z<=.32f*bf::lensBigSquare+1e-4f);CHECK(d.w>0&&d.w<=1);
    }
    CHECK(runners>0);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theSettingChoosesTheWeather);
    RUN(randomIsMostlyClear);
    RUN(clearChangesNothing);
    RUN(aStormIsDarkerThanRain);
    RUN(theWorldDimsUnderCloud);
    RUN(greyKeepsTheBrightness);
    RUN(noStormNoLightning);
    RUN(aStormStrikesEveryFewSeconds);
    RUN(aFlashIsSharpAndDiesAway);
    RUN(thunderComesAtTheSpeedOfSound);
    RUN(aBoltRunsFromTheCloudsToTheGround);
    RUN(noRainNoDropsOnTheLens);
    RUN(aDropSwellsSitsAndDries);
    RUN(aRunnerRunsDownTheView);
    RUN(stormsBendTheTrees);
    RUN(theLensDropsAreWorkedOutOnceAFrame);
    std::cout<<"weather tests passed"<<std::endl;
}
