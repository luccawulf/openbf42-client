// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "tree_sway_inputs.hpp"
#include "console_arguments.hpp"
#include "console_reused_float.hpp"

namespace bf {
inline bool isTreeSwayProperty(const std::string& key){
    return key=="swayenable"||key=="swayrangedegrees"||key=="swayperiodseconds"||
           key=="swaywindfactor"||key=="swaydirection";
}
template<class Uniform>
void setTreeSwayProperty(TreeSwaySettings& sway,const std::string& key,const std::string& text,
                         OriginalConsoleBoolArgument& enableArgument,Uniform&& uniform){
    if(key=="swayenable"){sway.enabled=enableArgument.extract(text);return;}
    if(key=="swaydirection"){
        const auto xy=originalConsoleReusedFloatComponents<2>(text,"GeometryTemplate.swayDirection");
        sway.direction=originalNormalizedTreeSwayDirection(simd::float2{xy[0],xy[1]});
        return;
    }
    std::istringstream input(text);float value;
    if(!readOriginalConsoleFloat(input,value)||!std::isfinite(value))
        throw std::runtime_error("Undefined TreeMesh "+key+" argument: "+text);
    if(key=="swayrangedegrees")sway.rangeDegrees=value;
    else if(key=="swaywindfactor")sway.windFactor=value;
    else if(key=="swayperiodseconds"){
        sway.primaryRate=value;
        sway.secondaryRate=(.5f*value)*uniform();
        sway.hasSecondaryRate=true;
    }
}
}
