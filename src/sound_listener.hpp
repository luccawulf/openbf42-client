// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <simd/simd.h>

namespace bf {
// ListenerBF::updatePosition 0x585d8 and MacCreateListenerMatrix 0x121f8
// use the camera's horizontal heading. Subtract the listener before rotating
// so the bearing is invariant under a change of map origin.
class HorizontalSoundListener {
    simd::float2 forward;
public:
    explicit HorizontalSoundListener(const simd::float4x4& camera):forward(camera.columns[2].xz) {
        if(simd::length_squared(forward)==0)
            forward=simd::float2{-camera.columns[0].z,camera.columns[0].x};
        forward=simd::length_squared(forward)>0?simd::normalize(forward):simd::float2{0,1};
    }
    simd::float3 local(simd::float3 delta) const {
        return {delta.x*forward.y-delta.z*forward.x,delta.y,delta.x*forward.x+delta.z*forward.y};
    }
};
}
