// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Isrc tests/sound_panning.cpp
// Positions are relative to the listener: x right, y up, z ahead.
#include "sound_panning.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=.02f){return std::fabs(a-b)<by;}

static void soundsComeFromWhereTheyAre(){
    auto p=soundSpatial(0,0,10,1);CHECK(near(p[0],1));CHECK(near(p[1],1));       // ahead
    p=soundSpatial(10,0,0,1);CHECK(near(p[0],.4f));CHECK(near(p[1],1));          // right
    p=soundSpatial(-10,0,0,1);CHECK(near(p[0],1));CHECK(near(p[1],.4f));         // left
    p=soundSpatial(0,0,-10,1);CHECK(near(p[0],.4f));CHECK(near(p[1],.4f));       // behind
}
static void nothingJumpsWhenASoundMovesSlightly(){
    for(int degree=0;degree<720;++degree){
        const float a=degree*.5f*3.14159265f/180,b=(degree+1)*.5f*3.14159265f/180;
        const auto p=soundSpatial(10*std::sin(a),0,10*std::cos(a),1),q=soundSpatial(10*std::sin(b),0,10*std::cos(b),1);
        CHECK(near(p[0],q[0],.01f));CHECK(near(p[1],q[1],.01f));
    }
}
static void theSidesMirrorEachOther(){
    for(int degree=0;degree<180;degree+=7){
        const float a=degree*3.14159265f/180;
        const auto right=soundSpatial(10*std::sin(a),2,10*std::cos(a),1),left=soundSpatial(-10*std::sin(a),2,10*std::cos(a),1);
        CHECK(near(right[0],left[1],.001f));CHECK(near(right[1],left[0],.001f));CHECK(right[1]>=right[0]);
    }
}
static void aSoundOverheadIsInTheMiddle(){
    const auto p=soundSpatial(.01f,10,0,1);CHECK(near(p[0],p[1],.01f));
    const auto here=soundSpatial(0,0,0,1);CHECK(here[0]==1&&here[1]==1&&here[2]==1);
}
static void loudnessFallsWithDistanceAsBefore(){
    CHECK(near(soundSpatial(0,0,10,2)[2],.2f,.001f));CHECK(soundSpatial(0,0,1,2)[2]==1);
}
static void faintSoundsNeverDropOutInOneEarOnly(){
    for(const float volume:{1.f,.5f,.1f})for(float distance=1;distance<400;distance*=1.1f)for(int degree=0;degree<360;degree+=5){
        const float a=degree*3.14159265f/180;const auto p=soundSpatial(distance*std::sin(a),0,distance*std::cos(a),1);
        const float left=soundGain(volume,p[2],p[0]),right=soundGain(volume,p[2],p[1]);
        CHECK((left==0)==(right==0));CHECK(left==0||left/right>=.39f);CHECK(right==0||right/left>=.39f);
    }
}
static void volumeFollowsTheOriginalSteps(){ // whole decibels, silent below 1/256
    CHECK(soundGain(1,1,1)==1);CHECK(soundGain(2,1,1)==1);CHECK(soundGain(0,1,1)==0);CHECK(soundGain(-1,1,1)==0);
    CHECK(near(soundGain(.5f,1,1),.5012f,.001f));CHECK(near(soundGain(1,.5f,.4f),.2f,.001f));
    CHECK(soundGain(1,1/300.f,1)==0);CHECK(soundGain(1,1/200.f,1)>0);CHECK(soundGain(1e-9f,1,1)==0);
}

int main(){
#define RUN(test) current=#test;test()
    RUN(soundsComeFromWhereTheyAre);
    RUN(nothingJumpsWhenASoundMovesSlightly);
    RUN(theSidesMirrorEachOther);
    RUN(aSoundOverheadIsInTheMiddle);
    RUN(loudnessFallsWithDistanceAsBefore);
    RUN(faintSoundsNeverDropOutInOneEarOnly);
    RUN(volumeFollowsTheOriginalSteps);
    std::cout<<"7 sound tests passed"<<std::endl;
}
