// SPDX-License-Identifier: GPL-3.0-or-later
// Photo mode's free camera (0.18.0).
// clang++ -std=c++17 -Isrc tests/photo_mode.cpp
#include "photo_mode.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}

// It starts where the game's camera was, looking the same way.
static void itStartsFromTheGamesCamera(){
    PhotoMode p;p.yaw=.7f;p.pitch=-.3f;p.position=simd::float3{100,50,200};
    const auto camera=p.camera();PhotoMode q;q.start(camera);
    CHECK(near(q.yaw,.7f)&&near(q.pitch,-.3f)&&near(q.position.x,100)&&near(q.position.y,50)&&near(q.position.z,200));
    CHECK(q.active);
    const auto f=camera.columns[2],r=camera.columns[0],u=camera.columns[1];
    CHECK(near(f.x*r.x+f.y*r.y+f.z*r.z,0)&&near(f.x*u.x+f.y*u.y+f.z*u.z,0)&&near(r.y,0)&&u.y>0); // square, level, upright
}
// Keys or a stick move it along its view (forward, sideways) and straight up or down; Shift four times as fast.
static void itFliesWhereItLooks(){
    PhotoMode p;p.yaw=0;p.pitch=0;p.forward=true;p.step(1);CHECK(near(p.position.z,PhotoMode::speed)&&near(p.position.x,0));
    PhotoMode s;s.right=true;s.fast=true;s.step(.5f);CHECK(near(s.position.x,PhotoMode::speed*4*.5f));
    PhotoMode u;u.up=true;u.pitch=1;u.step(1);CHECK(near(u.position.y,PhotoMode::speed)&&near(u.position.z,0));
    PhotoMode stick;stick.stickY=.5f;stick.step(1);CHECK(near(stick.position.z,PhotoMode::speed*.5f));
}
// The mouse (or the right stick) turns it; it never looks past straight up or down.
static void itTurnsButNeverOverTheTop(){
    PhotoMode p;p.look(100,0,.01f);CHECK(near(p.yaw,1));p.look(0,-1000,.01f);CHECK(p.pitch<=1.5f&&p.pitch>1.49f);
    p.look(0,5000,.01f);CHECK(p.pitch>=-1.5f&&p.pitch<-1.49f);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(itStartsFromTheGamesCamera);
    RUN(itFliesWhereItLooks);
    RUN(itTurnsButNeverOverTheTop);
    std::cout<<"photo mode tests passed"<<std::endl;
}
