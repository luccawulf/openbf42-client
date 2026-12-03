// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <initializer_list>

namespace bf {
inline constexpr uint32_t originalEngineRandomSeed=0x759dc150;
// Random::getUniform 0x810720. The engine performs two multiply/reduce rounds.
inline float originalEngineUniform(uint32_t& state){
    for(uint32_t multiplier:{0x5e30u,0x661fu}){
        const uint32_t low=(state&65535u)*multiplier;
        const int32_t high=(int32_t(low)>>16)+(int32_t(state)>>16)*int32_t(multiplier);
        const uint32_t reduced=(low&65535u)+((uint32_t(high)<<16)&0x7fff0000u)+uint32_t(high>>15);
        const uint32_t candidate=reduced+0x80000001u;
        state=int32_t(candidate)<0?reduced:candidate;
    }
    return float((uint32_t(int32_t(state)>>7)|1u)+1u)/16777216.f;
}
}
