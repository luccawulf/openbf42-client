// SPDX-License-Identifier: GPL-3.0-or-later
// Ray-traced water reflections (0.19.0): the trace kernel, compiled at run time as its own library with
// Metal 3.1 (iOS 17), apart from the client's 2.4 shaders. ReflectionFrame is laid out the same on both
// sides (water_reflection_draw.inc fills it). docs/superpowers/specs/2026-12-06-ios-raytraced-water-reflections-design.md
#pragma once

namespace bf {
inline const char* const waterReflectionShader = R"(
#include <metal_stdlib>
#include <metal_raytracing>
using namespace metal;
using namespace metal::raytracing;
// right, up: the camera's columns over the projection's scale (as the clouds' frame); forward: its third column.
// eye.w: the sea level. fogRange, fogColor: the world's (fogColor.w the weather's dimming); tint: the air's.
// info: x the view distance, y the terrain geometry (-1 none), z the map's size.
struct ReflectionFrame { float4 right,up,forward,eye,fogRange,fogColor,tint,info; };
)";
}
