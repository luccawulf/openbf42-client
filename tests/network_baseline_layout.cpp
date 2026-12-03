// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Isrc tests/network_baseline_layout.cpp
#include "network_baseline_layout.hpp"
#include <cstdlib>
#include <iostream>

static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

// The DC AH-64 in an online game: its body, then rotor and engine parts, then another body.
static void partsBeforeABodyMoveItsBaseline(){
    const auto offsets=bf::net::controlBaselineOffsets({100,24,16,100});
    CHECK(offsets.size()==4);CHECK(offsets[0]==0);CHECK(offsets[1]==100);CHECK(offsets[2]==124);CHECK(offsets[3]==140);
}
static void aSoldierAloneStartsAtZero(){
    const auto offsets=bf::net::controlBaselineOffsets({72});CHECK(offsets.size()==1&&offsets[0]==0);
}
static void nothingHasNoPlaces(){CHECK(bf::net::controlBaselineOffsets({}).empty());}
int main(){
#define RUN(test) current=#test;test()
    RUN(partsBeforeABodyMoveItsBaseline);
    RUN(aSoldierAloneStartsAtZero);
    RUN(nothingHasNoPlaces);
    std::cout<<"3 baseline layout tests passed"<<std::endl;
}
