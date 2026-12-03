// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <vector>
#include <algorithm>
namespace bf::ce {
struct VehicleSoundSample {
    bool occupied=false;
    uint64_t tick=0;
    float drive=0, speedContribution=0, fuel=0, damage=0;
};
// CE 1.43 0x44b0f0, 0x44b260, 0x44b310, 0x44bdc0: a starter recording
// and a separate tick callback. The callback checks occupancy when it fires.
class VehicleIgnition {
    bool occupied=false;
    std::vector<uint64_t> callbacks;
    bool running=false;
public:
    bool engineRunning() const {return running;}
    // Slot numbers index the owner's vehicle sound bank.
    template<class Play,class Stop>
    void sample(const VehicleSoundSample& input,uint32_t delay,Play play,Stop stop) {
        const bool empty=input.fuel<=.0001;
        if(!input.occupied){
            if(running){stop(3);play(1);}
            running=false;
        }else if(!occupied){
            if(empty)play(2);else if(delay)play(0);
            if(!empty)callbacks.push_back(input.tick+std::max(1u,delay));
        }
        // 0x46d670 queues an event even for a zero delay (next tick).
        // Exit clears the control flags, not the event. A new occupant can
        // complete an earlier starter at its original deadline.
        auto due=callbacks.begin();
        while(due!=callbacks.end()&&*due<=input.tick){
            if(input.occupied&&!empty){play(3);running=true;}
            ++due;
        }
        callbacks.erase(callbacks.begin(),due);
        if(running&&empty){stop(3);play(6);running=false;}
        occupied=input.occupied;
    }
};
}
