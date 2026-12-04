// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on a Mac: clang++ -std=c++17 -Iios -Isrc tests/gyro_look.cpp
// Gyro aiming: docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md
#include "gyro_look.hpp"
#include "soldier_look.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf::ios;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(double a,double b,double by=1e-3){return std::fabs(a-b)<by;}
constexpr double degree=3.14159265358979/180;
static std::array<double,3> times(std::array<double,3> v,double k){for(auto& x:v)x*=k;return v;}
// One second of turning at `rate` degrees a second about `axis`, in steps of 1/100 s.
static Point turn(GyroReading r,std::array<double,3> axis,double rate,double speed=1,bool inverted=false){
    r.rate=times(axis,rate*degree);Point total;
    for(int i=0;i<100;++i){const auto p=gyroLook(r,.01,.234,.195,speed,inverted);total.x+=p.x;total.y+=p.y;}
    return total;
}
static GyroReading flat(){return {{},{0,0,-1},{1,0,0}};}                    // a controller lying flat
static GyroReading landscape(bool left){ // a device held upright in front of you
    return {{},left?std::array<double,3>{1,0,0}:std::array<double,3>{-1,0,0},deviceScreenRight(left)};
}

static void oneToOneAtNormal(){
    const auto r=flat();const auto p=turn(r,r.gravity,10);CHECK(near(p.x*.234,10,.01));CHECK(near(p.y,0));
    CHECK(near(turn(r,r.gravity,10,2).x*.234,20,.02)); // Fast is double
}
static void uprightAndFlatTurnAlike(){
    const auto lying=flat(),standing=landscape(false);
    CHECK(near(turn(lying,lying.gravity,30).x,turn(standing,standing.gravity,30).x,.01));
}
static void landscapeLeftAndRightLookTheSameWay(){
    const auto left=landscape(true),right=landscape(false);
    CHECK(near(turn(left,left.gravity,20).x,turn(right,right.gravity,20).x,.01));
    CHECK(near(turn(left,left.screenRight,20).y,turn(right,right.screenRight,20).y,.01));
}
static void tiltingUpLooksUp(){ // the top edge tipping away from you: the view looks up, unless inverted
    const auto r=landscape(false);
    CHECK(turn(r,r.screenRight,15).y<0);CHECK(turn(r,r.screenRight,15,1,true).y>0);
    CHECK(near(-turn(r,r.screenRight,15).y*.195,15,.01));
}
static void stillDeviceDoesNotDrift(){const auto r=flat();CHECK(turn(r,r.gravity,.3).x==0);CHECK(turn(r,r.screenRight,.3).y==0);}
static void noGravityNoTurn(){GyroReading r{};r.screenRight={1,0,0};CHECK(turn(r,{0,0,1},40).x==0);}
// Review finding 3: held tilted 15 degrees sideways, a pure turn must not look up or down, and
// tipping about the level right edge still looks up as far as it tipped.
static void aTiltedDeviceTurningDoesNotLookUp(){
    GyroReading r=flat();const double tilt=15*degree;r.screenRight={std::cos(tilt),0,std::sin(tilt)};
    CHECK(near(turn(r,r.gravity,90).y,0));CHECK(near(turn(r,r.gravity,90).x*.234,90,.05));
    CHECK(near(-turn(r,{1,0,0},20).y*.195,20,.02));
}
static void whileAimingOnlyWhenAiming(){
    CHECK(gyroActive(0,false));CHECK(gyroActive(0,true));CHECK(!gyroActive(1,false));CHECK(gyroActive(1,true));
}
static void soldierDegreesMatchTheGamesOwnRule(){
    // soldierMouseAxis over the game's 1/30 s sample, .001*(5*.5+.1)*30 = .078 a count, then 3 degrees
    // a unit sideways and 2.5 up and down (SoldierLook::afterTransitions and cameraRelative).
    const auto d=bf::soldierLookDegreesPerCount(.5f);CHECK(near(d.yaw,.234));CHECK(near(d.pitch,.195));
    CHECK(near(bf::soldierLookDegreesPerCount(1).yaw,.459));
}
int main(){
#define RUN(test) current=#test;test()
    RUN(oneToOneAtNormal);
    RUN(uprightAndFlatTurnAlike);
    RUN(landscapeLeftAndRightLookTheSameWay);
    RUN(tiltingUpLooksUp);
    RUN(stillDeviceDoesNotDrift);
    RUN(noGravityNoTurn);
    RUN(aTiltedDeviceTurningDoesNotLookUp);
    RUN(whileAimingOnlyWhenAiming);
    RUN(soldierDegreesMatchTheGamesOwnRule);
    std::cout<<"gyro look tests passed"<<std::endl;
}
