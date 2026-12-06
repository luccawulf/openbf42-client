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
static void aJoiningClientRunsOnlyTheJoinBranch(){ // El_Alamein/Ctf.con, 0.20.1
    const char* script=
        "run Ctf/ObjectSpawns v_arg1\n"
        "if v_arg1 == host\n"
        "rem ----- Host\n"
        "\tobject.create UKbase\n"
        "\tObject.absolutePosition 1694.08/60/804.904\n"
        "else\n"
        "\tobject.create FlagPole\n"
        "\tObject.absolutePosition 1694.08/60/804.904\n"
        "\tObject.rotation 0/0/0\n"
        "endIf\n"
        "object.create Shared\n";
    const auto join=bf::levelScriptJoinBranch(script);
    CHECK(join.find("FlagPole")!=std::string::npos);CHECK(join.find("Object.rotation 0/0/0")!=std::string::npos);
    CHECK(join.find("UKbase")==std::string::npos); // the host's flag bases come from the server
    CHECK(join.find("Shared")!=std::string::npos); // outside the branch both sides run it
    CHECK(bf::levelScriptJoinBranch("If V_ARG1 == HOST\r\nobject.create A\r\nELSE\r\nobject.create B\r\nENDIF\r\n").find("object.create B")!=std::string::npos);
    CHECK(bf::levelScriptJoinBranch("if v_arg1 == host\nobject.create A\nendIf\n").find("object.create A")==std::string::npos);
    CHECK(bf::levelScriptJoinBranch("").empty());
}
int main(){
#define RUN(test) current=#test;test()
    RUN(aJoiningClientRunsOnlyTheJoinBranch);
    RUN(aCtfServerUsesTheCtfLayout);
    RUN(everyOtherServerKeepsTheConquestLayout);
    RUN(theCombatAreaComesFromTheModeScript);
    RUN(eachModeHasItsOwnName);
    std::printf("game mode name tests passed\n");
}
