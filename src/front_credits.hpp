// SPDX-License-Identifier: GPL-3.0-or-later
// The original credits are one tall page that starts below the visible part and moves up.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace bf {
constexpr float creditsTop=130,creditsBottom=515;
// Some lines of text are taller than their boxes say, so lines are kept this much longer.
constexpr float creditsSpare=900;
// The credits are the draws from first up to last. This is how far they move in all.
template<class Draws> float creditsLength(const Draws& draws,size_t first,size_t last){
    float end=creditsBottom;for(size_t i=first;i<last;++i)end=std::max(end,draws[i].rectangle[1]+draws[i].rectangle[3]);
    return end-creditsTop;
}
template<class Draws> void scrollCredits(Draws& draws,size_t first,size_t last,float distance){
    distance=std::fmod(std::max(0.f,distance),creditsLength(draws,first,last));
    const auto begin=draws.begin()+std::ptrdiff_t(first),end=draws.begin()+std::ptrdiff_t(last);
    for(auto draw=begin;draw!=end;++draw){
        draw->rectangle[1]-=distance;draw->rgba[3]=1;
        draw->clip=std::array<float,4>{0,creditsTop,800,creditsBottom+20-creditsTop};
    }
    draws.erase(std::remove_if(begin,end,[](const auto& draw){
        return draw.rectangle[1]+std::max(draw.rectangle[3],creditsSpare)<=creditsTop||draw.rectangle[1]>=creditsBottom+20;
    }),end);
}
}
