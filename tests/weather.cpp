// SPDX-License-Identifier: GPL-3.0-or-later
// The weather: which one a map gets, how it changes the light and fog, and the lightning's timing.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/weather.cpp on a Mac.
#include "weather.hpp"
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

// Storms bend the trees further (at the map's own pace: faster would reach the game's sway clamp
// sooner and leave them frozen bent); a clear day leaves them as the map has them.
static void stormsBendTheTrees(){
    const auto clear=weatherLook(Weather::Clear),storm=weatherLook(Weather::Storm);
    CHECK(weatherSwayRange(2,clear)==2);CHECK(weatherSwayRange(2,storm)>3);CHECK(weatherGust(storm)>weatherGust(weatherLook(Weather::Rain)));
}
// Close thunder shakes the view (0.15.0, after Reborn's storm shake): when the sound arrives, from
// strikes within 1.5 km, dying away over 0.8 s; none without a storm, none from far off.
static void closeThunderShakesTheView(){
    CHECK(thunderShake(100,0)==0);
    LightningStrike close,far;
    for(int64_t slot=0;slot<4000&&(!close.any||!far.any);++slot){
        const auto s=lightningInSlot(slot,1);if(!s.any)continue;
        if(s.bolt&&s.distance<700&&!close.any)close=s;
        if(s.distance>3000&&!far.any)far=s;
    }
    CHECK(close.any&&far.any);
    const double arrives=close.start+thunderDelay(close.distance);
    CHECK(thunderShake(arrives+.05,1)>.4f);CHECK(thunderShake(arrives+.6,1)<thunderShake(arrives+.05,1));
    CHECK(thunderShake(far.start+thunderDelay(far.distance)+.05,1)==0||thunderShake(far.start+thunderDelay(far.distance)+.05,1)<.05f);
    const auto still=thunderShakeAngles(0,12.3);CHECK(still.x==0&&still.y==0);
    for(double t=0;t<2;t+=.01){const auto a=thunderShakeAngles(1,t);CHECK(std::fabs(a.x)<=.021f&&std::fabs(a.y)<=.021f);}
}
// 0.24.0: weather that changes during the match, and snow.
static void theNewSettingsChooseTheirWeather(){
    CHECK(planWeather(0,7,false).weather==Weather::Clear&&!planWeather(0,7,false).changing);
    CHECK(planWeather(2,7,false).weather==Weather::Storm&&!planWeather(2,7,false).changing);
    const auto changing=planWeather(4,7,false);CHECK(changing.weather==Weather::Storm&&changing.changing);
    CHECK(planWeather(4,7,true).weather==Weather::Blizzard); // a winter map builds to a blizzard
    CHECK(planWeather(5,7,false).weather==Weather::Snow&&!planWeather(5,7,false).changing);
    CHECK(planWeather(1,7,true).weather==Weather::Rain); // what the player chose, whatever the map
    int changes=0,wet=0,cold=0;
    for(uint32_t seed=0;seed<3000;++seed){
        const auto p=planWeather(3,seed,false),w=planWeather(3,seed,true);CHECK(p.weather==chooseWeather(3,seed));
        if(p.weather!=Weather::Clear){++wet;changes+=p.changing;}
        CHECK(w.weather==Weather::Clear||w.weather==Weather::Snow||w.weather==Weather::Blizzard);cold+=w.weather!=Weather::Clear;
    }
    CHECK(changes>wet/3&&changes<wet*2/3);CHECK(cold==wet);
}
static void steadyWeatherStaysAsItIs(){
    for(auto w:{Weather::Clear,Weather::Rain,Weather::Storm,Weather::Snow,Weather::Blizzard})for(double t:{0.,100.,3000.}){
        const auto a=weatherLook(w),b=weatherLookAt({w,false,5},t);
        CHECK(a.overcast==b.overcast&&a.rain==b.rain&&a.snow==b.snow&&a.wind==b.wind&&a.lightning==b.lightning&&a.cloudCover==b.cloudCover);
    }
}
static void aChangingStormBuildsHoldsAndEases(){
    for(uint32_t seed:{1u,77u,4000000000u}){
        const WeatherPlan plan{Weather::Storm,true,seed};CHECK(weatherIntensity(plan,0)==0);CHECK(weatherIntensity(plan,30)==0); // calm first
        float most=0,last=0;double peakAt=0,calmAgain=0;
        for(double t=0;t<1800;t+=1){
            const float now=weatherIntensity(plan,t);CHECK(now>=0&&now<=1);CHECK(std::fabs(now-last)<.012f);last=now; // never a jump
            if(now>most){most=now;peakAt=t;}if(peakAt>0&&most==1&&now==0&&calmAgain==0)calmAgain=t;
        }
        CHECK(most==1);CHECK(peakAt>240&&peakAt<420);CHECK(calmAgain>peakAt+300&&calmAgain<1200);
        CHECK(weatherIntensity(plan,700)==weatherIntensity({Weather::Storm,true,seed},700));
    }
}
// Cloud and wind come first; the rain follows, then the lightning. All of a full storm at its height.
static void theRainLagsTheClouds(){
    const WeatherPlan plan{Weather::Storm,true,9};bool cloudedDry=false,wetNoLightning=false;
    for(double t=0;t<600;++t){
        const auto l=weatherLookAt(plan,t);const float s=weatherIntensity(plan,t);
        if(l.overcast>.2f&&l.rain==0)cloudedDry=true;if(l.rain>.3f&&l.lightning==0)wetNoLightning=true;
        if(s==0)CHECK(l.overcast==0&&l.rain==0&&l.wind==0&&l.lightning==0);
        if(s==1){const auto full=weatherLook(Weather::Storm);CHECK(l.overcast==full.overcast&&l.rain==full.rain&&l.lightning==full.lightning);}
        CHECK(l.cloudCover==1); // the clouds are made for the storm at its height
        CHECK(l.cloudNow>=.3f&&l.cloudNow<=1);
    }
    CHECK(cloudedDry&&wetNoLightning);
}
static void snowFallsInsteadOfRain(){
    const auto snow=weatherLook(Weather::Snow),blizzard=weatherLook(Weather::Blizzard);
    CHECK(snow.rain==0&&blizzard.rain==0&&snow.lightning==0&&blizzard.lightning==0);
    CHECK(blizzard.snow>snow.snow&&snow.snow>0&&blizzard.wind>snow.wind);CHECK(snow.cold&&blizzard.cold&&!weatherLook(Weather::Storm).cold);
    CHECK(weatherDim(blizzard)>weatherDim(weatherLook(Weather::Storm))); // white, not dark
    CHECK(weatherLight(blizzard).fogEnd<weatherLight(weatherLook(Weather::Storm)).fogEnd); // and harder to see through
}
static void theGroundWetsInAMinuteAndDriesInMinutes(){
    float wet=0;for(int i=0;i<60;++i)wet=groundWetStep(wet,1,1);CHECK(wet>.9f);
    for(int i=0;i<60;++i)wet=groundWetStep(wet,0,1);CHECK(wet>.5f);
    for(int i=0;i<600;++i)wet=groundWetStep(wet,0,1);CHECK(wet==0);
    CHECK(near(groundWetStep(.6f,.6f,1),.6f));
}
static void snowLiesDeeperTheLongerItFalls(){
    const WeatherPlan steady{Weather::Snow,false,1},changing{Weather::Blizzard,true,1};
    CHECK(snowCoverStart(steady)>snowCoverStart(changing)&&snowCoverStart(changing)>0);CHECK(snowCoverStart({Weather::Storm,true,1})==0);
    float cover=snowCoverStart(changing);const float first=cover;
    for(int i=0;i<30;++i)cover=snowCoverStep(cover,weatherLook(Weather::Blizzard),1);CHECK(cover>first+.1f);
    for(int i=0;i<3000;++i)cover=snowCoverStep(cover,weatherLook(Weather::Blizzard),1);CHECK(cover<=1&&cover>.95f);
    const float deep=cover;WeatherLook calm;calm.cold=true;cover=snowCoverStep(cover,calm,60);CHECK(cover==deep); // stays in the cold
    for(int i=0;i<200;++i)cover=snowCoverStep(cover,weatherLook(Weather::Rain),1);CHECK(cover==0); // rain melts it
}
// Lightning's strength changes only between its 8 second slots, so no strike starts or ends halfway.
static void lightningKeepsEachSlotsStrength(){
    LightningStrength l;l.update(3,0);CHECK(l.at(0)==0);l.update(5,1);CHECK(l.at(0)==0); // same slot: as it began
    l.update(9,1);CHECK(l.at(1)==1&&l.at(0)==0);l.update(17,.5f);CHECK(l.at(2)==.5f&&l.at(1)==1);
    for(double t=0;t<600;t+=.5){const auto a=lightningNear(t,1),b=lightningNear(t,[](int64_t){return 1.f;});CHECK(a.any==b.any&&a.start==b.start);}
    CHECK(thunderShake(123,0)==0&&thunderShake(123,[](int64_t){return 0.f;})==0);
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
    RUN(stormsBendTheTrees);
    RUN(closeThunderShakesTheView);
    RUN(theNewSettingsChooseTheirWeather);
    RUN(steadyWeatherStaysAsItIs);
    RUN(aChangingStormBuildsHoldsAndEases);
    RUN(theRainLagsTheClouds);
    RUN(snowFallsInsteadOfRain);
    RUN(theGroundWetsInAMinuteAndDriesInMinutes);
    RUN(snowLiesDeeperTheLongerItFalls);
    RUN(lightningKeepsEachSlotsStrength);
    std::cout<<"weather tests passed"<<std::endl;
}
