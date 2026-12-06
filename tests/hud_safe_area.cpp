// SPDX-License-Identifier: GPL-3.0-or-later
// The game's 800x600 menus and HUD on any screen, and the HUD's sides kept off a notch (0.18.0).
// clang++ -std=c++17 -Isrc tests/hud_safe_area.cpp
#include "../src/ui_viewport.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b){return std::fabs(a-b)<1e-3f;}

// A 4:3 iPad has no gutter; a wide iPhone's HUD sides reach its edges, but stop at its notch.
static void theHudsSidesStopAtTheNotch(){
    CHECK(near(bf::UiViewport(2224,1668).rightGutter(),0));
    const bf::UiViewport wide(2796,1290);const float full=wide.rightGutter();CHECK(full>200);
    bf::UiViewport notched(2796,1290);notched.edgeInset=177; // 59 points at 3x
    CHECK(near(notched.rightGutter(),full-177/notched.scale));
    bf::UiViewport tight(2224,1668);tight.edgeInset=50;CHECK(near(tight.rightGutter(),0)); // never below none
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theHudsSidesStopAtTheNotch);
    std::cout<<"ui viewport tests passed"<<std::endl;
}
