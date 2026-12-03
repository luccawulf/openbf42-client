// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Iios tests/device_graphics.cpp
#include "device_graphics.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf::ios;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
constexpr uint64_t GiB=1ull<<30;

static void theOldIPadKeepsFullResolution(){ // iPad Pro 10.5: A10X, 4 GB, 120 Hz
    const DeviceFacts ipad{4*GiB,3,true};CHECK(deviceClass(ipad)==DeviceClass::Older);
    const auto g=automaticGraphics(ipad);
    CHECK(g.quality==2);CHECK(g.resolution==2);CHECK(g.frameRate==1);CHECK(g.shadows);CHECK(g.lightmaps);CHECK(!g.enhancedWater);
    CHECK(g.largestTextures==TextureSize::K2);
}
static void aRecentIPhoneGetsEverything(){ // iPhone 15 Pro Max: A17 Pro, 8 GB, 120 Hz
    const DeviceFacts phone{8*GiB,9,true};CHECK(deviceClass(phone)==DeviceClass::Strong);
    const auto g=automaticGraphics(phone);CHECK(g.enhancedWater);CHECK(g.largestTextures==TextureSize::Full);CHECK(g.frameRate==1);
}
static void aSixGigabytePhoneReadingLowIsStillStrong(){
    CHECK(deviceClass({uint64_t(5.6*GiB),8,true})==DeviceClass::Strong);
}
static void aStrongChipWithLessMemoryIsMiddle(){ // iPhone 12: A14, 4 GB, 60 Hz
    const DeviceFacts phone{4*GiB,7,false};CHECK(deviceClass(phone)==DeviceClass::Middle);
    const auto g=automaticGraphics(phone);CHECK(g.frameRate==0);CHECK(!g.enhancedWater);CHECK(g.largestTextures==TextureSize::K2);
}
static void aSixtyHertzScreenStaysAtSixty(){CHECK(automaticGraphics({8*GiB,9,false}).frameRate==0);}
static void smallMemoryLimitsTextures(){
    CHECK(largestAllowedTextures(3*GiB)==TextureSize::K1);CHECK(largestAllowedTextures(4*GiB)==TextureSize::K2);
    CHECK(largestAllowedTextures(6*GiB)==TextureSize::Full);
}
static void aBigOlderChipStaysAtTwoK(){ // iPad Pro 2018: A12X, 6 GB. Full may be chosen; Automatic picks 2K.
    const DeviceFacts ipad{6*GiB,5,true};CHECK(deviceClass(ipad)==DeviceClass::Middle);
    CHECK(largestAllowedTextures(ipad.memoryBytes)==TextureSize::Full);CHECK(automaticGraphics(ipad).largestTextures==TextureSize::K2);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theOldIPadKeepsFullResolution);
    RUN(aRecentIPhoneGetsEverything);
    RUN(aSixGigabytePhoneReadingLowIsStillStrong);
    RUN(aStrongChipWithLessMemoryIsMiddle);
    RUN(aSixtyHertzScreenStaysAtSixty);
    RUN(smallMemoryLimitsTextures);
    RUN(aBigOlderChipStaysAtTwoK);
    std::cout<<"7 device graphics tests passed"<<std::endl;
}
