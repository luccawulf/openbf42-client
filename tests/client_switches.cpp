// SPDX-License-Identifier: GPL-3.0-or-later
// The console's test switches and key names (0.18.0).
// clang++ -std=c++17 -Isrc tests/client_switches.cpp
#include "client_switches.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

// Every effect on to start with; the log names the ones turned off, or none.
static void everythingStartsOn(){
    ClientSwitches s;CHECK(s.offList().empty());
    for(const auto& sw:s.all())CHECK(*sw.value);
    CHECK(s.all().size()==15); // the storm sea's parts (0.24.1)
}
static void theLogNamesWhatIsOff(){
    ClientSwitches s;s.cloudHoles=false;s.rain=false;CHECK(s.offList()=="cloudHoles,rain");
    CHECK(s.find("openbf42.wetLook")==&s.wetLook);CHECK(s.find("OPENBF42.SUNRAYS")==&s.sunRays);CHECK(!s.find("openbf42.nothing"));
}
// Keys a console line can be bound to, by name, as the Mac's key codes the game reads.
static void keysHaveNames(){
    CHECK(consoleKeyCode("F9")==101u);CHECK(consoleKeyCode("f12")==111u);CHECK(consoleKeyCode("P")==35u);CHECK(consoleKeyCode("kp5")==87u);
    CHECK(consoleKeyCode("1")==18u);CHECK(!consoleKeyCode("F13"));CHECK(!consoleKeyCode(""));
    CHECK(consoleKeyName(101)=="F9");CHECK(consoleKeyName(35)=="P");CHECK(consoleKeyName(9999).empty());
}
// Only keys the game leaves free can be bound: F9 to F12 and the number pad (as the 0.18.0 notes say).
static void onlyFreeKeysCanBeBound(){
    CHECK(bindableKey("F9"));CHECK(bindableKey("f12"));CHECK(bindableKey("KP0"));CHECK(bindableKey("kp9"));
    CHECK(!bindableKey("P"));CHECK(!bindableKey("F1"));CHECK(!bindableKey("F8"));CHECK(!bindableKey("1"));CHECK(!bindableKey(""));
}
// 0.19.0: the ray-traced reflections can be turned off while playing, for measuring.
static void theReflectionsSwitchIsListed(){bf::ClientSwitches s;bool* r=s.find("openbf42.Reflections");CHECK(r&&*r);*r=false;CHECK(s.offList()=="reflections");}
int main(){
#define RUN(test) current=#test;test()
    RUN(theReflectionsSwitchIsListed);
    RUN(everythingStartsOn);
    RUN(theLogNamesWhatIsOff);
    RUN(keysHaveNames);
    RUN(onlyFreeKeysCanBeBound);
    std::cout<<"client switch tests passed"<<std::endl;
}
