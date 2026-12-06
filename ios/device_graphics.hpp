// SPDX-License-Identifier: GPL-3.0-or-later
// Graphics settings chosen from the device: its memory, its Apple GPU family and
// whether its screen runs at 120 Hz. Plain C++ so it can be tested on any machine.
// docs/superpowers/specs/2026-12-03-ios-automatic-graphics-design.md
#pragma once
#include <cstdint>

namespace bf::ios {
// bcTextures: the GPU samples DXT (BC1 to BC3) textures directly, so they stay compressed in memory.
// phone: an iPhone (0.18.1: its clouds are the lighter ones).
struct DeviceFacts {uint64_t memoryBytes=0;int appleGpuFamily=0;bool fastScreen=false;bool bcTextures=false;bool phone=false;};
enum class DeviceClass {Older,Middle,Strong};
enum class TextureSize {K1,K2,Full};
// quality and resolution are the first screen's indices: 2 is High and 100%.
struct GraphicsChoices {int quality=2;int resolution=2;int frameRate=0;bool shadows=true,lightmaps=true,enhancedWater=false,volumetricClouds=false;TextureSize largestTextures=TextureSize::K2;};

// Installed memory reads a little below the size on the box, so the classes start lower.
inline constexpr uint64_t sixGigabytes=uint64_t(5.5*double(1ull<<30));
inline constexpr int firstStrongGpuFamily=7,firstMiddleGpuFamily=4; // A14 and A11

inline DeviceClass deviceClass(const DeviceFacts& device){
    if(device.appleGpuFamily>=firstStrongGpuFamily&&device.memoryBytes>=sixGigabytes)return DeviceClass::Strong;
    return device.appleGpuFamily>=firstMiddleGpuFamily?DeviceClass::Middle:DeviceClass::Older;
}
// The detailed clouds (half-size buffer, 48 steps; cloud_field.hpp's cloudBuffer) on strong iPads and Macs
// only. An iPhone's chip is strong but its screen is as big as an iPad's: 25-50 ms a frame on an iPhone
// 15 Pro Max (0.18.1), so phones draw the lighter clouds as the older iPads do.
inline bool detailedClouds(const DeviceFacts& device){return deviceClass(device)==DeviceClass::Strong&&!device.phone;}
// The largest texture size the player may choose. Unpacked textures take 4 to 8 times the memory of
// compressed ones, so without BC support the sizes are one step smaller.
// docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md
inline TextureSize largestAllowedTextures(const DeviceFacts& device){
    const bool big=device.memoryBytes>=sixGigabytes;
    if(device.bcTextures)return big?TextureSize::Full:TextureSize::K2;
    return big?TextureSize::K2:TextureSize::K1;
}
// iOS 15's iPads (0.17.0: iPad Air 2, iPad mini 4): an A8-class GPU (Apple family 2) or under 2.5 GB.
inline constexpr uint64_t lowMemoryBelow=uint64_t(2.5*double(1ull<<30));
inline bool lowMemory(const DeviceFacts& device){return device.memoryBytes<lowMemoryBelow||device.appleGpuFamily<=2;}
// The frame rate (0.18.0): 120 where chosen (choice 1) and the screen has it, else 60; 30 with Battery
// saver or in Low Power Mode, whatever was chosen.
inline int frameRateCap(bool fastScreen,int choice,bool batterySaver,bool lowPowerMode){
    if(batterySaver||lowPowerMode)return 30;
    return fastScreen&&choice==1?120:60;
}
inline uint32_t textureLimit(TextureSize size){return size==TextureSize::K1?1024:size==TextureSize::K2?2048:4096;}
// Every class keeps High, 100% and the screen's own frame rate: the old iPad's logs show 90 to 120 fps there.
inline GraphicsChoices automaticGraphics(const DeviceFacts& device){
    GraphicsChoices choices;
    choices.frameRate=device.fastScreen?1:0;
    choices.enhancedWater=deviceClass(device)==DeviceClass::Strong;
    choices.volumetricClouds=deviceClass(device)==DeviceClass::Strong; // selectable by hand everywhere
    choices.largestTextures=largestAllowedTextures(device);
    if(lowMemory(device)){choices.quality=1;choices.resolution=1;choices.shadows=false;choices.largestTextures=TextureSize::K1;} // Medium, 75%
    return choices;
}
}
