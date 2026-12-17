// SPDX-License-Identifier: GPL-3.0-or-later
// The steady frame rate: clang++ -std=c++17 -Isrc tests/steady_rate.cpp
#include "steady_rate.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
// A scene that costs `fixed` ms whatever the size and `pixels` ms at the full one.
static int play(SteadyRate& r,float fixed,float pixels,int seconds){int changes=0;for(int i=0;i<seconds;++i){const float ms=fixed+pixels*r.scale()*r.scale();changes+=r.second(int(1000/std::max(ms,8.f)),ms);}return changes;}

static void aLightSceneStaysAtFullSize(){SteadyRate r;CHECK(play(r,3,9,120)==0&&r.scale()==1);}
static void aHeavyOneComesDownUntilItFits(){
    SteadyRate r;play(r,3,20,10);CHECK(r.scale()<1);const float ms=3+20*r.scale()*r.scale();CHECK(ms<=SteadyRate::full);
    CHECK(play(r,3,20,300)==0); // and then stays: never up and down
}
static void aSceneTooHeavyStopsAtTheSmallest(){SteadyRate r;play(r,5,80,60);CHECK(std::fabs(r.scale()-.6f)<1e-6f);}
static void itGoesBackUpWhenThereIsRoom(){
    SteadyRate r;play(r,3,40,30);const float low=r.scale();CHECK(low<.8f);
    play(r,3,5,4);CHECK(r.scale()==low); // not at once
    play(r,3,5,120);CHECK(r.scale()==1);
}
static void oneSlowSecondIsNoReason(){SteadyRate r;CHECK(!r.second(30,30));CHECK(!r.second(60,10));CHECK(!r.second(30,30));CHECK(r.scale()==1);}
static void loadingIsNoReason(){SteadyRate r;for(int i=0;i<20;++i)CHECK(!r.second(1,900)&&!r.second(0,0));CHECK(r.scale()==1);}
static void everyLoadSettles(){ // no scene makes it swing
    for(float fixed=0;fixed<14;fixed+=1.7f)for(float pixels=2;pixels<90;pixels+=1.3f){SteadyRate r;play(r,fixed,pixels,120);CHECK(play(r,fixed,pixels,300)==0);}
}
static void overlappingPassesCountOnce(){
    GpuBusy b;b.add(1,1.010);b.add(1.004,1.012);b.add(1.020,1.025);b.add(1.021,1.023);CHECK(std::fabs(b.take()-.017)<1e-9);CHECK(b.take()==0);
    b.add(1.024,1.030);CHECK(std::fabs(b.take()-.005)<1e-9);b.add(2,1);CHECK(b.take()==0);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(aLightSceneStaysAtFullSize);
    RUN(aHeavyOneComesDownUntilItFits);
    RUN(aSceneTooHeavyStopsAtTheSmallest);
    RUN(itGoesBackUpWhenThereIsRoom);
    RUN(oneSlowSecondIsNoReason);
    RUN(loadingIsNoReason);
    RUN(everyLoadSettles);
    RUN(overlappingPassesCountOnce);
    std::cout<<"steady rate tests passed"<<std::endl;
}
