// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "radio_controls.hpp"
#include "spawn_menu.hpp"

namespace bf {
struct RadioWheelChoice {
    std::string label;
    unsigned group=0,key=0;
    int nextPage=-1;
};
struct RadioWheel {
    bool enabled=false,open=false;
    unsigned page=0,spot=0;
    simd::float2 cursor{};
    void begin(){page=0;cursor={};spot=0;open=true;}
    int sector()const;
    void move(simd::float2 delta);
    std::array<RadioWheelChoice,8> choices(const RadioControls&,const RadioContext&)const;
    SpawnMenuFrame paint(const RadioControls&,const RadioContext&,const std::string& font)const;
};
unsigned vehicleSpottedCall(int type,int category);
}
