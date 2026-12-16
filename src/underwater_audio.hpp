// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <cstddef>

namespace bf {
// The gameplay mixer produces interleaved stereo at 44.1 kHz. Keep separate
// filter history for each ear and ease into the wet mix across queue buffers.
struct UnderwaterAudio {
    float left=0,right=0,wet=0;
    void mix(float* stereo,size_t frames,float target){
        if(wet==0 && target==0)return;
        static const float filter=1.f-std::exp(-6.2831853f*850.f/44100.f);
        static const float ramp=1.f-std::exp(-1.f/(.045f*44100.f));
        if(wet==0 && frames){left=stereo[0];right=stereo[1];}
        for(size_t i=0;i<frames;++i,stereo+=2){
            wet+=ramp*(target-wet);
            left+=filter*(stereo[0]-left);
            right+=filter*(stereo[1]-right);
            stereo[0]+=wet*(.78f*left-stereo[0]);
            stereo[1]+=wet*(.78f*right-stereo[1]);
        }
        if(target==0 && wet<.00001f)wet=0;
    }
};
}
