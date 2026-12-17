// SPDX-License-Identifier: GPL-3.0-or-later
// The roofs rain and snow stay off.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/shelter_map.cpp on a Mac.
#include "shelter_map.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static void slab(ShelterRoofs& r,float x0,float z0,float x1,float z1,float y0,float y1){ // from y0 at x0 to y1 at x1
    const simd::float3 a{x0,y0,z0},b{x1,y1,z0},c{x1,y1,z1},d{x0,y0,z1};r.add(a,b,c);r.add(a,c,d);
}
static void aRoofCoversWhatIsUnderIt(){
    ShelterRoofs r;r.low=-20;slab(r,1000,1000,1010,1020,36,36);
    const auto w=ShelterWindow::round(r,1003,1003);
    CHECK(w.covers({1005,30,1010}));CHECK(!w.covers({1005,36,1010})); // inside, and on the roof itself
    CHECK(!w.covers({1005,40,1010}));CHECK(!w.covers({1013,30,1010})&&!w.covers({1005,30,1022}));
    CHECK(std::fabs(w.top(ShelterWindow::side/2+2,ShelterWindow::side/2+4)-36)<.02f);
    CHECK(!w.covers({1500,0,1003})); // past its edge: open sky
}
static void aSlopingRoofIsNotItsOwnShelter(){
    ShelterRoofs r;slab(r,0,0,8,20,40,48);const auto w=ShelterWindow::round(r,4,10); // 45 degrees
    for(float x=.5f;x<8;x+=.25f)CHECK(!w.covers({x,40+x,10}));CHECK(w.covers({4,38,10}));
}
static void wallsAndTheHighestRoofOfSeveral(){
    ShelterRoofs r;r.add({0,0,0},{0,9,0},{0,9,10});CHECK(r.roofs.empty()); // a wall
    slab(r,0,0,10,10,3,3);slab(r,0,0,10,10,12,12);slab(r,0,0,10,10,7,7);
    const auto w=ShelterWindow::round(r,5,5);CHECK(w.covers({5,7,5})&&w.covers({5,0,5})&&!w.covers({5,12,5}));
}
static void aPlaceKeepsItsCellAsThePlayerMoves(){
    ShelterRoofs r;slab(r,200.3f,200.1f,207.9f,211.7f,20,20);
    const auto a=ShelterWindow::round(r,180,200),b=ShelterWindow::round(r,233.4f,251.9f);
    for(float x=198;x<212;x+=.31f)for(float z=198;z<214;z+=.31f)CHECK(a.covers({x,10,z})==b.covers({x,10,z}));
    CHECK(a.near(200,200)&&!a.near(300,200)&&!ShelterWindow{}.near(0,0)&&!ShelterWindow{}.covers({0,0,0}));
}
int main(){
#define RUN(test) current=#test;test()
    RUN(aRoofCoversWhatIsUnderIt);
    RUN(aSlopingRoofIsNotItsOwnShelter);
    RUN(wallsAndTheHighestRoofOfSeveral);
    RUN(aPlaceKeepsItsCellAsThePlayerMoves);
    std::cout<<"shelter map tests passed"<<std::endl;
}
