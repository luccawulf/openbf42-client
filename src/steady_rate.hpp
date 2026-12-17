// SPDX-License-Identifier: GPL-3.0-or-later
// Steady frame rate (0.24.1): where the graphics chip can't keep 60 frames a second at the chosen
// resolution, the picture is drawn a little smaller and the display scales it up, and it goes back up once
// there is room. Decided once a second from how long the chip was busy for each frame, so a slow processor
// never lowers it.
#pragma once
#include <algorithm>
#include <cstdint>

namespace bf {
// The chip's busy time from its passes' starts and ends, which overlap: counted once.
class GpuBusy {
    double until=0,busy=0;
public:
    void add(double start,double end){if(!(end>start))return;busy+=std::max(0.,end-std::max(start,until));until=std::max(until,end);}
    double take(){const double b=busy;busy=0;return b;}
};
class SteadyRate {
    static constexpr float sizes[]={1.f,.9f,.8f,.7f,.6f};
    int step=0,slow=0,quick=0,hold=0; // hold: seconds before it may go up again
public:
    static constexpr float full=15.8f,aim=14.6f; // ms a frame: over the first it is too slow, the second is where it should land
    float scale() const{return sizes[step];}
    void reset(){step=slow=quick=0;hold=0;}
    // One second's frames, and the chip's busy ms for each. True when the size changed.
    bool second(int frames,float busyMs){
        if(hold>0)--hold;
        if(frames<5||!(busyMs>0)){slow=quick=0;return false;} // loading, or nothing drawn
        slow=busyMs>full?slow+1:0;
        if(slow>=2&&step<4){ // two in a row: down, two sizes at once where it is far off
            const float now=sizes[step];int to=step+1;
            if(to<4&&busyMs*(sizes[to]*sizes[to])/(now*now)>full*1.08f)++to;
            step=to;slow=quick=0;hold=12;return true;
        }
        // Up only where the next size should fit with room, for five seconds running.
        const bool fits=step>0&&busyMs*(sizes[step-1]*sizes[step-1])/(sizes[step]*sizes[step])<aim-1;
        quick=fits?quick+1:0;
        if(quick>=5&&hold==0){--step;slow=quick=0;hold=6;return true;}
        return false;
    }
};
}
