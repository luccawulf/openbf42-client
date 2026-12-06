// SPDX-License-Identifier: GPL-3.0-or-later
// Photo mode (0.18.0): the game paused (local games), the HUD hidden, a free camera flown with the keys,
// the mouse, a controller or the touch sticks; Return (or the controller's A) saves the picture to Photos.
// The camera here is in the map's space, as the renderer's snapshotCamera: columns right, up, forward
// (+z ahead), place. docs/superpowers/specs/2026-12-06-ios-0180-batch.md
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cmath>

namespace bf {
struct PhotoMode {
    static constexpr float speed=8; // metres a second; Shift four times
    bool active=false;
    simd::float3 position{0,0,0};float yaw=0,pitch=0;
    bool forward=false,back=false,left=false,right=false,up=false,down=false,fast=false;
    float stickX=0,stickY=0; // a controller's left stick, -1 to 1
    void start(const simd::float4x4& camera){
        const simd::float3 f=camera.columns[2].xyz;
        yaw=std::atan2(f.x,f.z);pitch=std::asin(std::clamp(f.y,-1.f,1.f));position=camera.columns[3].xyz;active=true;
    }
    void look(float dx,float dy,float sensitivity){
        yaw+=dx*sensitivity;pitch=std::clamp(pitch-dy*sensitivity,-1.5f,1.5f);
    }
    void step(float seconds){
        const float cy=std::cos(yaw),sy=std::sin(yaw),cp=std::cos(pitch),sp=std::sin(pitch);
        const simd::float3 ahead{sy*cp,sp,cy*cp},side{cy,0,-sy};
        float along=float(forward)-float(back)+stickY,across=float(right)-float(left)+stickX,rise=float(up)-float(down);
        const float pace=speed*(fast?4.f:1.f)*seconds;
        position+=(ahead*along+side*across)*pace+simd::float3{0,rise*pace,0};
    }
    simd::float4x4 camera() const{
        const float cy=std::cos(yaw),sy=std::sin(yaw),cp=std::cos(pitch),sp=std::sin(pitch);
        const simd::float3 f{sy*cp,sp,cy*cp},r{cy,0,-sy},u{-sy*sp,cp,-cy*sp}; // u = f x r
        simd::float4x4 m;
        m.columns[0]=simd::float4{r.x,r.y,r.z,0};m.columns[1]=simd::float4{u.x,u.y,u.z,0};
        m.columns[2]=simd::float4{f.x,f.y,f.z,0};m.columns[3]=simd::float4{position.x,position.y,position.z,1};
        return m;
    }
};
}
