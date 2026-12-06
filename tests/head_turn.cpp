// SPDX-License-Identifier: GPL-3.0-or-later
// AirPods spatial audio (0.18.0): the head's turn added to the listener, so a sound stays where it is.
// clang++ -std=c++17 -Isrc tests/head_turn.cpp
#include "head_turn.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b){return std::fabs(a-b)<1e-4f;}

// Turning the head right by a quarter turn: the listener's forward is now where its right was.
static void aTurnedHeadTurnsTheListener(){
    simd::float4x4 l;l.columns[0]=simd::float4{1,0,0,0};l.columns[1]=simd::float4{0,1,0,0};l.columns[2]=simd::float4{0,0,1,0};l.columns[3]=simd::float4{5,6,7,1};
    const auto t=bf::turnedByHead(l,float(M_PI/2));
    CHECK(near(t.columns[2].x,1)&&near(t.columns[2].z,0));CHECK(near(t.columns[0].z,-1)&&near(t.columns[0].x,0));
    CHECK(near(t.columns[1].y,1)&&near(t.columns[3].x,5)&&near(t.columns[3].z,7)); // up and place unchanged
    const auto same=bf::turnedByHead(l,0);CHECK(near(same.columns[2].z,1));
}
int main(){
#define RUN(test) current=#test;test()
    RUN(aTurnedHeadTurnsTheListener);
    std::cout<<"head turn tests passed"<<std::endl;
}
