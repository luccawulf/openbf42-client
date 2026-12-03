// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>

namespace bf::ce {
// CE 1.43 0x47ab50 hands a driver's inputs to the vehicle. At 0x47aac0
// keyboard throttle and yaw approach their targets by twice the controller's
// input increment per CE tick. Dismount clears the vehicle axes at 0x4751ea.
struct DriveAxes {
    float throttle=0, yaw=0;
    void sample(bool occupied,float targetThrottle,float targetYaw,float increment){
        if(!occupied){throttle=0; yaw=0; return;}
        const float step=increment+increment;
        throttle=std::clamp(targetThrottle,throttle-step,throttle+step);
        yaw=std::clamp(targetYaw,yaw-step,yaw+step);
    }
};
}
