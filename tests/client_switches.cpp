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
    CHECK(s.all().size()==8);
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
int main(){
#define RUN(test) current=#test;test()
    RUN(everythingStartsOn);
    RUN(theLogNamesWhatIsOff);
    RUN(keysHaveNames);
    std::cout<<"client switch tests passed"<<std::endl;
}
