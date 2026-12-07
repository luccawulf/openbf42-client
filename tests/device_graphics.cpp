// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Iios tests/device_graphics.cpp
#include "device_graphics.hpp"
#include <cmath>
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
// iOS 15's iPads (0.17.0): iPad Air 2 and iPad mini 4, A8X and A8, 2 GB, 60 Hz. Lighter by default:
// Medium, 75%, no sun shadows, the smallest textures, so they keep their frame rate and their memory.
static void aTwoGigabyteIPadGetsLighterSettings(){
    const DeviceFacts air2{uint64_t(1.9*GiB),2,false,false};CHECK(deviceClass(air2)==DeviceClass::Older);CHECK(lowMemory(air2));
    const auto g=automaticGraphics(air2);
    CHECK(g.quality==1);CHECK(g.resolution==1);CHECK(!g.shadows);CHECK(g.lightmaps);CHECK(!g.enhancedWater);CHECK(!g.volumetricClouds);
    CHECK(g.largestTextures==TextureSize::K1);CHECK(g.frameRate==0);
    CHECK(lowMemory({4*GiB,2,false,false})); // an A8 with more memory still has the A8's GPU
    CHECK(!lowMemory({4*GiB,3,true,false})); // the iPad Pro 10.5 keeps its settings
}
// The frame rate (0.18.0): 120 where chosen and the screen has it, else 60; 30 with Battery saver or in
// Low Power Mode, whatever was chosen.
static void batterySaverAndLowPowerModeHoldThirty(){
    CHECK(frameRateCap(true,1,false,false)==120);CHECK(frameRateCap(true,0,false,false)==60);CHECK(frameRateCap(false,1,false,false)==60);
    CHECK(frameRateCap(true,1,true,false)==30);CHECK(frameRateCap(true,1,false,true)==30);CHECK(frameRateCap(false,0,false,true)==30);
}
// The Vision Pro (native app, phase 1): its display runs at 90 Hz, so 90 whatever an iPad chose; 30 with
// Battery saver or in Low Power Mode. The iPhone and iPad rules are unchanged.
static void aHeadsetRunsAtItsDisplayRate(){
    CHECK(frameRateCap(false,0,false,false,true)==90);CHECK(frameRateCap(true,1,false,false,true)==90);
    CHECK(frameRateCap(false,1,true,false,true)==30);CHECK(frameRateCap(false,0,false,true,true)==30);
    CHECK(frameRateCap(true,1,false,false)==120);
}
// A big headset window (0.21.1): the drawing keeps its shape but stops at a set number of pixels.
static void aBigWindowIsDrawnSmallerAndScaledUp(){
    const auto small=cappedDrawable(2560,1440,2560*1440);CHECK(small.width==2560);CHECK(small.height==1440);
    const auto big=cappedDrawable(5400,2720,2560*1440);
    CHECK(big.width*big.height<=2560.0*1440.0);CHECK(big.width*big.height>2560.0*1440.0*.99);
    CHECK(std::fabs(big.width/big.height-5400.0/2720.0)<.01);
    CHECK(big.width==std::floor(big.width));CHECK(big.height==std::floor(big.height));
}
// Ray-traced reflections (0.19.0): only GPUs that trace in hardware (Apple family 9: A17 Pro, M3 and later).
static void onlyHardwareRayTracingReflects(){
    CHECK(rayTracedReflectionsAvailable({8*GiB,9,true,true,true,true}));   // iPhone 15 Pro Max
    CHECK(!rayTracedReflectionsAvailable({8*GiB,8,false,true,false,true})); // Vision Pro / M2: software only
    CHECK(!rayTracedReflectionsAvailable({8*GiB,9,true,true,true,false}));  // family 9 but no ray tracing reported
    CHECK(!rayTracedReflectionsAvailable({4*GiB,3,true,false,false,false}));} // iPad Pro 10.5
int main(){
#define RUN(test) current=#test;test()
    RUN(onlyHardwareRayTracingReflects);
    RUN(theOldIPadKeepsFullResolution);
    RUN(aRecentIPhoneGetsEverything);
    RUN(aSixGigabytePhoneReadingLowIsStillStrong);
    RUN(aStrongChipWithLessMemoryIsMiddle);
    RUN(aSixtyHertzScreenStaysAtSixty);
    RUN(fullNeedsBcAndSixGigabytes);
    RUN(aBigOlderChipStaysAtTwoK);
    RUN(limitsInPixels);
    RUN(aTwoGigabyteIPadGetsLighterSettings);
    RUN(batterySaverAndLowPowerModeHoldThirty);
    RUN(aHeadsetRunsAtItsDisplayRate);
    RUN(aBigWindowIsDrawnSmallerAndScaledUp);
    std::cout<<"9 device graphics tests passed"<<std::endl;
}
