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
// Review fixes (0.19.0): the water fogs the whole surface over the eye's distance, so a reflection is fogged
// only over the ray's way from the sea to what it hit, and not tinted or dimmed again.
static void aReflectionIsFoggedOnlyBeyondTheSea(){
    const simd::float4 range{100,300,1,0};const simd::float3 fog{1,1,1},land{0,0.5f,0};
    auto c=bf::reflectionFog(land,0,range,fog);CHECK(std::fabs(c.y-0.5f)<1e-6f&&c.x==0);
    c=bf::reflectionFog(land,200,range,fog);CHECK(std::fabs(c.x-0.5f)<1e-6f&&std::fabs(c.y-0.75f)<1e-6f);
    c=bf::reflectionFog(land,400,range,fog);CHECK(c.x==1&&c.y==1);
    c=bf::reflectionFog(land,400,{100,300,0,0},fog);CHECK(c.x==0&&std::fabs(c.y-0.5f)<1e-6f);} // fog off
// The picture's colours are already multiplied by their cover (empty pixels are 0,0,0,0), so they go over the sky as such.
static void halfCoveredLandIsNotDarkened(){
    const auto c=bf::reflectionOverSky({0.4f,0.4f,0.4f},{0.3f,0.1f,0,0.5f});
    CHECK(std::fabs(c.x-0.5f)<1e-6f&&std::fabs(c.y-0.3f)<1e-6f&&std::fabs(c.z-0.2f)<1e-6f);
    const auto sky=bf::reflectionOverSky({0.4f,0.4f,0.4f},{0,0,0,0});CHECK(std::fabs(sky.x-0.4f)<1e-6f);}
int main(){
#define RUN(test) current=#test;test()
    RUN(aBigMapIsSteppedTo512Cells);RUN(thePictureIsAQuarterOfTheScreen);RUN(reflectionStateNamesWhyItIsOff);
    RUN(aRayDownOntoTheSeaIsMirrored);RUN(aRayThatNeverMeetsTheSeaCastsNothing);
    RUN(aReflectionIsFoggedOnlyBeyondTheSea);RUN(halfCoveredLandIsNotDarkened);
    std::cout<<"water reflection tests passed\n";
}
