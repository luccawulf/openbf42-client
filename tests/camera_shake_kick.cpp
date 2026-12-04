// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on a Mac: clang++ -std=c++17 -Isrc tests/camera_shake_kick.cpp
// How hard a weapon's camera shake kicks, for rumble: docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md
#include "camera_shake.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

static void kickIsTheLargestTurnAmplitude(){
    CameraShakeStage stage;stage.enabled=true;stage.pitch.amplitude=1.5f;stage.yaw.amplitude=-2.5f;stage.roll.amplitude=.5f;
    stage.upDown.amplitude=9; // moving the view, not turning it, doesn't count
    CHECK(shakeKick(stage)==2.5f);
}
static void aDisabledStageKicksNothing(){
    CameraShakeStage stage;stage.pitch.amplitude=3;CHECK(shakeKick(stage)==0);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(kickIsTheLargestTurnAmplitude);
    RUN(aDisabledStageKicksNothing);
    std::cout<<"camera shake kick tests passed"<<std::endl;
}
