// SPDX-License-Identifier: GPL-3.0-or-later
// The ray-traced water reflections' plain logic (0.19.0): the terrain's step, the picture's size, why the
// reflections are off, and the mirrored ray off the sea the trace kernel repeats.
// docs/superpowers/specs/2026-12-06-ios-raytraced-water-reflections-design.md
#include "water_reflection.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

static void aBigMapIsSteppedTo512Cells(){
    CHECK(bf::reflectionTerrainStep(256)==1);CHECK(bf::reflectionTerrainStep(512)==1);CHECK(bf::reflectionTerrainStep(1024)==2);CHECK(bf::reflectionTerrainStep(2048)==4);
    CHECK(bf::reflectionTerrainTriangles(512)==524288);CHECK(bf::reflectionTerrainTriangles(1024)==524288);CHECK(bf::reflectionTerrainTriangles(256)==131072);}
static void thePictureIsAQuarterOfTheScreen(){
    auto p=bf::reflectionPicture(2796,1290);CHECK(p.width==699&&p.height==322);p=bf::reflectionPicture(1290,2796);CHECK(p.width==322&&p.height==699);
    p=bf::reflectionPicture(2,2);CHECK(p.width==1&&p.height==1);}
static void reflectionStateNamesWhyItIsOff(){
    using S=bf::ReflectionState;
    CHECK(bf::reflectionState(true,1,true,true)==S::On);CHECK(std::string(bf::reflectionOffReason(S::On)).empty());
    CHECK(bf::reflectionState(false,1,true,true)==S::NoHardware);CHECK(std::string(bf::reflectionOffReason(S::NoHardware))=="no ray tracing hardware");
    CHECK(bf::reflectionState(true,0,true,true)==S::SettingOff);CHECK(bf::reflectionState(true,1,false,true)==S::OriginalWater);
    CHECK(bf::reflectionState(true,1,true,false)==S::NoSea);CHECK(std::string(bf::reflectionOffReason(S::NoSea))=="no sea");}
static void aRayDownOntoTheSeaIsMirrored(){
    const auto m=bf::mirrorOffSea({0,10,0},{0,-0.6f,0.8f},0,1000);
    CHECK(m.hit);CHECK(std::fabs(m.travelled-16.6667f)<1e-3f);CHECK(std::fabs(m.origin.y-0.05f)<1e-5f);CHECK(std::fabs(m.origin.z-13.3333f)<1e-3f);
    CHECK(std::fabs(m.direction.y-0.6f)<1e-6f&&std::fabs(m.direction.z-0.8f)<1e-6f);}
static void aRayThatNeverMeetsTheSeaCastsNothing(){
    CHECK(!bf::mirrorOffSea({0,10,0},{0,0,1},0,1000).hit);      // level with the horizon
    CHECK(!bf::mirrorOffSea({0,10,0},{0,0.5f,0.866f},0,1000).hit); // up at the sky
    CHECK(!bf::mirrorOffSea({0,0,0},{0,-1,0},0,1000).hit);       // the eye on the water
    CHECK(!bf::mirrorOffSea({0,-2,0},{0,-1,0},0,1000).hit);      // below it
    CHECK(!bf::mirrorOffSea({0,10,0},{0,-0.01f,0.99995f},0,500).hit);} // meets it beyond the view distance (1000 m)
int main(){
#define RUN(test) current=#test;test()
    RUN(aBigMapIsSteppedTo512Cells);RUN(thePictureIsAQuarterOfTheScreen);RUN(reflectionStateNamesWhyItIsOff);
    RUN(aRayDownOntoTheSeaIsMirrored);RUN(aRayThatNeverMeetsTheSeaCastsNothing);
    std::cout<<"water reflection tests passed\n";
}
