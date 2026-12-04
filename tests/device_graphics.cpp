// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Iios tests/device_graphics.cpp
#include "device_graphics.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf::ios;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
constexpr uint64_t GiB=1ull<<30;

static void theOldIPadKeepsFullResolution(){ // iPad Pro 10.5: A10X, 4 GB, 120 Hz, no BC textures
    const DeviceFacts ipad{4*GiB,3,true,false};CHECK(deviceClass(ipad)==DeviceClass::Older);
    const auto g=automaticGraphics(ipad);
    CHECK(g.quality==2);CHECK(g.resolution==2);CHECK(g.frameRate==1);CHECK(g.shadows);CHECK(g.lightmaps);CHECK(!g.enhancedWater);CHECK(!g.volumetricClouds); // chosen by hand there
    CHECK(g.largestTextures==TextureSize::K1); // every texture is unpacked there
}
static void aRecentIPhoneGetsEverything(){ // iPhone 15 Pro Max: A17 Pro, 8 GB, 120 Hz, BC textures
    const DeviceFacts phone{8*GiB,9,true,true};CHECK(deviceClass(phone)==DeviceClass::Strong);
    const auto g=automaticGraphics(phone);CHECK(g.enhancedWater);CHECK(g.volumetricClouds);CHECK(g.largestTextures==TextureSize::Full);CHECK(g.frameRate==1);
}
static void aSixGigabytePhoneReadingLowIsStillStrong(){
    CHECK(deviceClass({uint64_t(5.6*GiB),8,true,true})==DeviceClass::Strong);
}
static void aStrongChipWithLessMemoryIsMiddle(){ // iPhone 12: A14, 4 GB, 60 Hz
    const DeviceFacts phone{4*GiB,7,false,true};CHECK(deviceClass(phone)==DeviceClass::Middle);
    const auto g=automaticGraphics(phone);CHECK(g.frameRate==0);CHECK(!g.enhancedWater);CHECK(!g.volumetricClouds);CHECK(g.largestTextures==TextureSize::K2);
    CHECK(automaticGraphics({4*GiB,7,false,false}).largestTextures==TextureSize::K1);
}
static void aSixtyHertzScreenStaysAtSixty(){CHECK(automaticGraphics({8*GiB,9,false,true}).frameRate==0);}
static void fullNeedsBcAndSixGigabytes(){
    CHECK(largestAllowedTextures({3*GiB,3,false,false})==TextureSize::K1);
    CHECK(largestAllowedTextures({4*GiB,3,false,false})==TextureSize::K1);
    CHECK(largestAllowedTextures({6*GiB,5,false,false})==TextureSize::K2);
    CHECK(largestAllowedTextures({16*GiB,8,false,false})==TextureSize::K2);
    CHECK(largestAllowedTextures({4*GiB,7,false,true})==TextureSize::K2);
    CHECK(largestAllowedTextures({uint64_t(5.6*GiB),8,false,true})==TextureSize::Full);
}
static void aBigOlderChipStaysAtTwoK(){ // iPad Pro 2018: A12X, 6 GB, no BC textures
    const DeviceFacts ipad{6*GiB,5,true,false};CHECK(deviceClass(ipad)==DeviceClass::Middle);
    CHECK(largestAllowedTextures(ipad)==TextureSize::K2);CHECK(automaticGraphics(ipad).largestTextures==TextureSize::K2);
}
static void limitsInPixels(){
    CHECK(textureLimit(TextureSize::K1)==1024);CHECK(textureLimit(TextureSize::K2)==2048);CHECK(textureLimit(TextureSize::Full)==4096);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theOldIPadKeepsFullResolution);
    RUN(aRecentIPhoneGetsEverything);
    RUN(aSixGigabytePhoneReadingLowIsStillStrong);
    RUN(aStrongChipWithLessMemoryIsMiddle);
    RUN(aSixtyHertzScreenStaysAtSixty);
    RUN(fullNeedsBcAndSixGigabytes);
    RUN(aBigOlderChipStaysAtTwoK);
    RUN(limitsInPixels);
    std::cout<<"8 device graphics tests passed"<<std::endl;
}
