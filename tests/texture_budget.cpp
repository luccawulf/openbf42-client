// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Isrc tests/texture_budget.cpp
// The safety net: docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md
#include "texture_budget.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
constexpr uint64_t MB=1ull<<20;

static void plentyOfMemoryKeepsTheLimit(){
    TextureBudget budget(1024);CHECK(budget.limitFor(2000*MB)==1024);CHECK(budget.limitFor(601*MB)==1024);CHECK(budget.steps()==0);
}
static void lowMemoryHalvesOnceThenWaitsForHalfTheReserve(){
    TextureBudget budget(4096);
    CHECK(budget.limitFor(500*MB)==2048);CHECK(budget.steps()==1);
    CHECK(budget.limitFor(400*MB)==2048);CHECK(budget.limitFor(301*MB)==2048);
    CHECK(budget.limitFor(250*MB)==1024);CHECK(budget.steps()==2);CHECK(budget.limit()==1024);
}
static void neverBelow512(){
    TextureBudget budget(1024);
    CHECK(budget.limitFor(500*MB)==512);CHECK(budget.limitFor(100*MB)==512);CHECK(budget.limitFor(0)==512);CHECK(budget.steps()==1);
}
static void noLimitStaysNoLimit(){TextureBudget budget(0);CHECK(budget.limitFor(0)==0);CHECK(budget.steps()==0);}
static void aLevelThatStartsLowStepsWithoutLooping(){
    TextureBudget budget(1024);
    CHECK(budget.limitFor(10*MB)==512);CHECK(budget.steps()==1);CHECK(budget.limitFor(10*MB)==512);CHECK(budget.steps()==1);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(plentyOfMemoryKeepsTheLimit);
    RUN(lowMemoryHalvesOnceThenWaitsForHalfTheReserve);
    RUN(neverBelow512);
    RUN(noLimitStaysNoLimit);
    RUN(aLevelThatStartsLowStepsWithoutLooping);
    std::cout<<"texture budget tests passed"<<std::endl;
}
