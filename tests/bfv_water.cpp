// SPDX-License-Identifier: GPL-3.0-or-later
// Battlefield Vietnam's maps set their water by colour and depth only; BF1942's also name texture layers,
// scrolling and a sun streak. Both load (BFV port, phase 1).
// Runs on any machine: g++ -std=c++17 -Isrc tests/bfv_water.cpp src/environment.cpp ... (with a simd stand-in off Apple)
#include "environment.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b){return std::fabs(a-b)<1e-4f;}

// Operation Irving's water lines, as its Init.con has them.
static const char* vietnam=
    "water.shallowcolor .281/.266/.205\r\n"
    "water.color .281/.266/.205\r\n"
    "water.deepcolor .281/.266/.205\r\n"
    "water.waterAlphaDepth 20\r\n"
    "water.waterColorDepth 20\r\n"
    "water.waterShallowAlpha .25\r\n";
// A BF1942 map's full set.
static const char* bf1942=
    "water.texlayer1 texture/water1\n water.texlayer2 texture/water2\n water.normalmap texture/waternormal\n"
    "water.shallowcolor 0.5/0.6/0.7\n water.deepcolor 0.1/0.2/0.3\n water.specularcolor 1/0.9/0.8\n"
    "water.lightdirection 0/-1/1\n water.scrolldirection1 1/0\n water.scrolldirection2 0/1\n water.scrolldirectionnormalmap 1/1\n"
    "water.tilelayer1 0.1\n water.tilelayer2 0.2\n water.tilenormalmap 0.3\n water.scrolllayer1 0.01\n water.scrolllayer2 0.02\n"
    "water.scrollnormalmap 0.03\n water.specularstreakfactor 4\n water.specularenable 1\n";

static void vietnamWaterLoadsFromItsColours(){
    current="Vietnam water";
    const auto w=bf::WaterAppearance::load(vietnam);
    CHECK(!w.authoredLayers);CHECK(w.layer1.empty()&&w.layer2.empty()&&w.normalMap.empty());
    CHECK(near(w.shallow.x,.281f)&&near(w.shallow.y,.266f)&&near(w.shallow.z,.205f));
    CHECK(near(w.deep.z,.205f));
    CHECK(w.alphaDepth==20&&w.colorDepth==20&&near(w.shallowAlpha,.25f));
    CHECK(!w.specularEnabled); // no sun streak without its settings
}
static void bf1942WaterIsUnchanged(){
    current="BF1942 water";
    const auto w=bf::WaterAppearance::load(bf1942);
    CHECK(w.authoredLayers);
    CHECK(w.layer1=="texture/water1.dds"&&w.layer2=="texture/water2.dds"&&w.normalMap=="texture/waternormal.dds");
    CHECK(near(w.specular.y,.9f));CHECK(w.tile2==.2f&&w.normalScroll==.03f&&w.streak==4&&w.specularEnabled);
    CHECK(w.alphaDepth==1.7f&&w.colorDepth==5.f&&w.shallowAlpha==0.f); // the original defaults when unset
}
// A map with some texture layers but not all is still a broken map, not a Vietnam one.
static void halfAnOldStyleMapIsStillAnError(){
    current="incomplete";
    bool threw=false;
    try{(void)bf::WaterAppearance::load("water.texlayer1 texture/water1\n");}catch(const std::exception&){threw=true;}
    CHECK(threw);
}

int main(){
    vietnamWaterLoadsFromItsColours();
    bf1942WaterIsUnchanged();
    halfAnOldStyleMapIsStillAnError();
    std::cout<<"3 water tests passed\n";
}
