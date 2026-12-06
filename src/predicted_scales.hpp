// SPDX-License-Identifier: GPL-3.0-or-later
// The movement scales (forward, turn, strafe) that live prediction took from the soldier's lower-body
// animation state for each numbered input. A correction replays the unconfirmed inputs; with neutral
// scales the replay turned faster than the prediction and the server whenever the state slows turning
// (aiming down the sights, crouched, prone), and the view bounced back at every correction (0.19.1).
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <utility>

namespace bf {
class PredictedScales {
    std::deque<std::pair<uint32_t,std::array<float,3>>> steps_;
public:
    void record(uint32_t sequence,const std::array<float,3>& scales){
        steps_.emplace_back(sequence,scales);if(steps_.size()>256)steps_.pop_front(); // a few seconds of input
    }
    std::optional<std::array<float,3>> find(uint32_t sequence)const{
        for(auto it=steps_.rbegin();it!=steps_.rend();++it)if(it->first==sequence)return it->second;
        return std::nullopt;
    }
    // Forgets every input up to and including `confirmed` (sequence numbers wrap around).
    void forgetThrough(uint32_t confirmed){
        while(!steps_.empty()&&int32_t(steps_.front().first-confirmed)<=0)steps_.pop_front();
    }
    void clear(){steps_.clear();}
};
}
