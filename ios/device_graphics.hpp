// SPDX-License-Identifier: GPL-3.0-or-later
// Graphics settings chosen from the device: its memory, its Apple GPU family and
// whether its screen runs at 120 Hz. Plain C++ so it can be tested on any machine.
// docs/superpowers/specs/2026-12-03-ios-automatic-graphics-design.md
#pragma once
#include <cstdint>

namespace bf::ios {
struct DeviceFacts {uint64_t memoryBytes=0;int appleGpuFamily=0;bool fastScreen=false;};
enum class DeviceClass {Older,Middle,Strong};
enum class TextureSize {K1,K2,Full};
// quality and resolution are the first screen's indices: 2 is High and 100%.
struct GraphicsChoices {int quality=2;int resolution=2;int frameRate=0;bool shadows=true,lightmaps=true,enhancedWater=false;TextureSize largestTextures=TextureSize::K2;};

// Installed memory reads a little below the size on the box, so the classes start lower.
inline constexpr uint64_t sixGigabytes=uint64_t(5.5*double(1ull<<30)),fourGigabytes=uint64_t(3.5*double(1ull<<30));
inline constexpr int firstStrongGpuFamily=7,firstMiddleGpuFamily=4; // A14 and A11

inline DeviceClass deviceClass(const DeviceFacts& device){
    if(device.appleGpuFamily>=firstStrongGpuFamily&&device.memoryBytes>=sixGigabytes)return DeviceClass::Strong;
    return device.appleGpuFamily>=firstMiddleGpuFamily?DeviceClass::Middle:DeviceClass::Older;
}
inline TextureSize largestAllowedTextures(uint64_t memoryBytes){
    return memoryBytes>=sixGigabytes?TextureSize::Full:memoryBytes>=fourGigabytes?TextureSize::K2:TextureSize::K1;
}
// Every class keeps High, 100% and the screen's own frame rate: the old iPad's logs show 90 to 120 fps there.
inline GraphicsChoices automaticGraphics(const DeviceFacts& device){
    GraphicsChoices choices;
    choices.frameRate=device.fastScreen?1:0;
    choices.enhancedWater=deviceClass(device)==DeviceClass::Strong;
    // Full is for the strong class; others start at 2K but may still choose Full when their memory allows it.
    const auto allowed=largestAllowedTextures(device.memoryBytes);
    choices.largestTextures=choices.enhancedWater||allowed!=TextureSize::Full?allowed:TextureSize::K2;
    return choices;
}
}
