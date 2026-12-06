// SPDX-License-Identifier: GPL-3.0-or-later
// AirPods spatial audio (0.18.0): the listener turned by the head's turn (from the AirPods' motion), so a
// sound stays put as the head turns. yaw: radians, to the right positive. The app sets headTurnNow().
#pragma once
#include <simd/simd.h>
#include <atomic>
#include <cmath>

namespace bf {
inline simd::float4x4 turnedByHead(simd::float4x4 listener,float yaw){
    if(yaw==0)return listener;
    const float c=std::cos(yaw),s=std::sin(yaw);
    const simd::float4 right=listener.columns[0],forward=listener.columns[2];
    listener.columns[2]=forward*c+right*s;listener.columns[0]=right*c-forward*s;
    return listener;
}
// The head's turn now (0 without AirPods or with the setting off), written by the motion handler.
inline std::atomic<float>& headTurnNow(){static std::atomic<float> yaw{0};return yaw;}
}
