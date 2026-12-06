// SPDX-License-Identifier: GPL-3.0-or-later
// Which map layout and name an online game mode uses (0.20.0, online CTF).
#include "game_mode_names.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
static const char* current="";
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s: %s (line %d)\n",current,#x,__LINE__);std::exit(1);}}while(0)
static void aCtfServerUsesTheCtfLayout(){
    CHECK(bf::onlineModeDirectory("Ctf.con")=="Ctf");CHECK(bf::onlineModeDirectory("ctf.con")=="Ctf");
    CHECK(bf::onlineModeDirectory("GameTypes/Ctf.con")=="Ctf");CHECK(bf::onlineModeDirectory("GameTypes\\CTF.CON")=="Ctf");
}
static void everyOtherServerKeepsTheConquestLayout(){ // unchanged from 0.19
    CHECK(bf::onlineModeDirectory("Conquest.con")=="Conquest");CHECK(bf::onlineModeDirectory("Coop.con")=="Conquest");
    CHECK(bf::onlineModeDirectory("tdm.con")=="Conquest");CHECK(bf::onlineModeDirectory("")=="Conquest");
}
static void theCombatAreaComesFromTheModeScript(){
    CHECK(bf::onlineModeScriptName("GameTypes/Ctf.con")=="ctf.con");CHECK(bf::onlineModeScriptName("Conquest.con")=="conquest.con");
    CHECK(bf::onlineModeScriptName("Coop.con")=="conquest.con");CHECK(bf::onlineModeScriptName("")=="conquest.con");
}
static void eachModeHasItsOwnName(){
    CHECK(!std::strcmp(bf::gameModeLexiconKey(1),"CTF"));CHECK(!std::strcmp(bf::gameModeLexiconKey(2),"CONQUEST"));
    CHECK(!std::strcmp(bf::gameModeLexiconKey(4),"COOP"));CHECK(!std::strcmp(bf::gameModeLexiconKey(0),"CONQUEST"));
    CHECK(!std::strcmp(bf::gameModeLexiconKey(99),"CONQUEST"));
}
int main(){
#define RUN(test) current=#test;test()
    RUN(aCtfServerUsesTheCtfLayout);
    RUN(everyOtherServerKeepsTheConquestLayout);
    RUN(theCombatAreaComesFromTheModeScript);
    RUN(eachModeHasItsOwnName);
    std::printf("game mode name tests passed\n");
}
