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
// eye.w: the sea level. fogRange, fogColor: the world's; tint: unused (the water applies the air's tint).
// info: x the view distance, y the terrain geometry (-1 none), z the map's size.
struct ReflectionFrame { float4 right,up,forward,eye,fogRange,fogColor,tint,info; };
// One pixel of the quarter-size picture: the eye's ray off the sea (water_reflection.hpp's mirrorOffSea), traced
// into the static world. A hit is the world's own colour, fogged beyond the sea; alpha 1.
// No sea under the pixel, or nothing hit within the view: alpha 0, and the water keeps its sky.
kernel void waterReflectionKernel(constant ReflectionFrame& f [[buffer(0)]],primitive_acceleration_structure world [[buffer(1)]],
    const device uint* colours [[buffer(2)]],const device uint* firstTriangle [[buffer(3)]],
    texture2d<float> terrainColour [[texture(0)]],texture2d<float,access::write> out [[texture(1)]],uint2 p [[thread_position_in_grid]]) {
    const uint2 size=uint2(out.get_width(),out.get_height());if(p.x>=size.x||p.y>=size.y)return;
    const float2 ndc=float2((float(p.x)+.5f)/size.x*2-1,1-(float(p.y)+.5f)/size.y*2);
    const float3 direction=normalize(f.forward.xyz+ndc.x*f.right.xyz+ndc.y*f.up.xyz),eye=f.eye.xyz;const float sea=f.eye.w,view=f.info.x;
    if(direction.y>=-1e-4f||eye.y<=sea){out.write(float4(0),p);return;}
    const float travelled=(eye.y-sea)/-direction.y;
    if(travelled>view){out.write(float4(0),p);return;}
    float3 origin=eye+direction*travelled;origin.y=sea+.05f;
    ray r(origin,float3(direction.x,-direction.y,direction.z),0,view);
    intersector<triangle_data> trace;trace.assume_geometry_type(geometry_type::triangle);trace.force_opacity(forced_opacity::opaque);
    trace.accept_any_intersection(false);
    const auto hit=trace.intersect(r,world);
    if(hit.type!=intersection_type::triangle){out.write(float4(0),p);return;}
    float3 colour;
    if(int(hit.geometry_id)==int(f.info.y)){ // the terrain: its colour map, as the ground draws it
        constexpr sampler mapped(filter::linear,mip_filter::linear,address::clamp_to_edge);
        const float3 at=r.origin+r.direction*hit.distance;
        colour=terrainColour.sample(mapped,(at.xz+f.info.z*.5f)/f.info.z,level(2)).rgb;
    }else colour=unpack_unorm4x8_to_float(colours[firstTriangle[hit.geometry_id]+hit.primitive_id]).rgb;
    // water_reflection.hpp's reflectionFog: fogged from the sea to the hit only; the water's own fog, tint and the
    // weather's dimming then cover the rest, as for everything on the water.
    const float visibility=f.fogRange.z>0?saturate((f.fogRange.y-hit.distance)/(f.fogRange.y-f.fogRange.x)):1.0f;
    out.write(float4(mix(f.fogColor.rgb,colour,visibility),1),p);
}
)";
}
