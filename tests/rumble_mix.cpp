// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Iios -Isrc tests/rumble_mix.cpp
// Rumble from the game's signals: docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md
#include "rumble_mix.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
using namespace bf::ios;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
constexpr double frame=1./60;

static PlayerFeedback playing(){PlayerFeedback f;f.playing=true;f.soldierHealth=1;return f;}
// Run a mix for a while with nothing new happening, and return the last motors.
static Motors quiet(RumbleMix& mix,PlayerFeedback f,double seconds){
    Motors m;f.explosionDistances.clear();f.explosionRadii.clear();
    for(double t=0;t<seconds;t+=frame)m=mix.update(f,frame);
    return m;
}
static Motors shot(RumbleMix& mix,PlayerFeedback& f,float kick){++f.shots;f.shotKick=kick;return mix.update(f,frame);}

static void aShotPulsesAndFades(){
    RumbleMix mix;auto f=playing();mix.update(f,frame);
    const auto m=shot(mix,f,2);CHECK(m.grips>=.4f);CHECK(m.trigger>=.6f);
    const auto later=quiet(mix,f,.25);CHECK(later.grips==0);CHECK(later.trigger==0);
}
static void aHeavierWeaponKicksHarder(){
    RumbleMix rifle,cannon;auto a=playing(),b=playing();rifle.update(a,frame);cannon.update(b,frame);
    CHECK(shot(cannon,b,5).grips>shot(rifle,a,.5f).grips);
}
static void damagePulsesByTheHealthLost(){
    RumbleMix small,big;auto a=playing(),b=playing();small.update(a,frame);big.update(b,frame);
    a.soldierHealth=.9f;b.soldierHealth=.5f;
    const auto lightly=small.update(a,frame),badly=big.update(b,frame);
    CHECK(lightly.grips>0);CHECK(badly.grips>lightly.grips);
}
static void vehicleDamagePulsesToo(){
    RumbleMix mix;auto f=playing();f.vehicleHealth=1;mix.update(f,frame);
    f.vehicleHealth=.6f;CHECK(mix.update(f,frame).grips>0);
}
static void healingAndRespawningStaySilent(){
    RumbleMix mix;auto f=playing();f.soldierHealth=.5f;mix.update(f,frame);
    f.soldierHealth=.8f;CHECK(mix.update(f,frame).grips==0); // a medic
    f.soldierHealth=-1;mix.update(f,frame);f.soldierHealth=1;CHECK(mix.update(f,frame).grips==0); // a new life
    f.vehicleHealth=1;CHECK(mix.update(f,frame).grips==0); // getting into a vehicle
}
static void explosionsFadeWithDistanceAndStopAt60m(){
    auto blast=[](float distance){RumbleMix mix;auto f=playing();mix.update(f,frame);
        f.explosionDistances={distance};f.explosionRadii={8};return mix.update(f,frame).grips;};
    CHECK(blast(5)>blast(30));CHECK(blast(30)>0);CHECK(blast(60)==0);CHECK(blast(200)==0);
}
static void engineRumbleFollowsSpeedAndStaysLight(){
    RumbleMix mix;auto f=playing();
    f.engine=.2f;const auto slow=mix.update(f,frame).grips;
    f.engine=1;const auto fast=mix.update(f,frame).grips;
    CHECK(slow>0);CHECK(fast>slow);CHECK(fast<=.25f);
    f.engine=0;CHECK(mix.update(f,frame).grips==0);
}
static void menusAndDeathSilenceEverything(){
    RumbleMix mix;auto f=playing();f.engine=1;mix.update(f,frame);shot(mix,f,5);
    f.playing=false;f.soldierHealth=.2f;++f.shots;const auto m=mix.update(f,frame);CHECK(m.grips==0);CHECK(m.trigger==0);
    f.playing=true;f.engine=0;const auto back=mix.update(f,frame);CHECK(back.grips==0);CHECK(back.trigger==0); // nothing saved up
}
static void aFreshMixNeverRumblesForWhatCameBefore(){ // the app starts a fresh mix when it comes back to the game
    RumbleMix mix;auto f=playing();f.shots=40;f.shotKick=5;f.soldierHealth=.3f;
    const auto m=mix.update(f,frame);CHECK(m.grips==0);CHECK(m.trigger==0);
}
// Review finding 6: blasts collected while no mix was running (a menu over the game) are old news.
static void aFreshMixIgnoresOldBlasts(){
    RumbleMix mix;auto f=playing();f.explosionDistances={3,5};f.explosionRadii={10,10};
    CHECK(mix.update(f,frame).grips==0);
    f.explosionDistances={3};f.explosionRadii={10};CHECK(mix.update(f,frame).grips>0); // a new one does rumble
}
static void motorsNeverExceedOne(){
    RumbleMix mix;auto f=playing();f.vehicleHealth=1;mix.update(f,frame);
    f.engine=1;f.soldierHealth=.1f;f.vehicleHealth=0;f.explosionDistances={1,2};f.explosionRadii={30,30};++f.shots;f.shotKick=40;
    const auto m=mix.update(f,frame);CHECK(m.grips<=1);CHECK(m.trigger<=1);CHECK(m.grips>0);
}
// A rumble that couldn't be made (no motors) is tried again only after 30 s, or for another controller;
// one that worked is rebuilt whenever iOS asks (0.18.1: the Xbox controller on iOS 27 failed every time).
static void aFailedRumbleWaitsBeforeTryingAgain(){
    CHECK(rumbleRebuild(false,true,true,0));            // asked to, and the last one worked
    CHECK(!rumbleRebuild(false,true,false,1));          // the last one failed a second ago
    CHECK(rumbleRebuild(false,true,false,rumbleRetrySeconds));
    CHECK(rumbleRebuild(true,false,false,0));           // another controller
    CHECK(!rumbleRebuild(false,false,true,100));        // nothing asked for
}
int main(){
#define RUN(test) current=#test;test()
    RUN(aShotPulsesAndFades);
    RUN(aHeavierWeaponKicksHarder);
    RUN(damagePulsesByTheHealthLost);
    RUN(vehicleDamagePulsesToo);
    RUN(healingAndRespawningStaySilent);
    RUN(explosionsFadeWithDistanceAndStopAt60m);
    RUN(engineRumbleFollowsSpeedAndStaysLight);
    RUN(menusAndDeathSilenceEverything);
    RUN(aFreshMixNeverRumblesForWhatCameBefore);
    RUN(aFreshMixIgnoresOldBlasts);
    RUN(motorsNeverExceedOne);
    RUN(aFailedRumbleWaitsBeforeTryingAgain);
    std::cout<<"rumble mix tests passed"<<std::endl;
}
