// SPDX-License-Identifier: GPL-3.0-or-later
// The safety net while a level's textures load: when the memory left before the iOS limit falls
// under the reserve, the rest of the level's textures come in one size smaller. Each further step
// waits for half the previous reserve, and the limit never goes under 512 px. A limit of 0 (no
// limit, as on the Mac) never changes. docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md
#pragma once
#include <algorithm>
#include <cstdint>

namespace bf {
class TextureBudget {
    uint32_t limit_;uint64_t threshold_;int steps_=0;
public:
    static constexpr uint32_t smallest=512;
    explicit TextureBudget(uint32_t limit,uint64_t reserve=600ull<<20):limit_(limit),threshold_(reserve){}
    // Call before each texture with the memory left; returns the limit for that texture.
    uint32_t limitFor(uint64_t memoryLeft){
        if(limit_>smallest&&memoryLeft<threshold_){limit_=std::max(limit_/2,smallest);++steps_;threshold_/=2;}
        return limit_;
    }
    uint32_t limit()const{return limit_;}
    int steps()const{return steps_;}
};
}
