// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Isrc tests/online_join.cpp
#include "network_menu_rules.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf::net;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

static void anUnknownProcessorClockMeansTheLowestTier(){ // iOS and Apple silicon do not report one
    CHECK(profileQuality(0,4096,1)==1);CHECK(profileQuality(0,4096,6)==1);
}
static void theOriginalTiersStayTheSame(){
    CHECK(profileQuality(3000,249,1)==1);CHECK(profileQuality(1000,512,1)==1);CHECK(profileQuality(1001,512,1)==2);
    CHECK(profileQuality(1999,512,1)==2);CHECK(profileQuality(2000,512,1)==3);
    CHECK(profileQuality(1600,512,2)==3); // a second processor counts for a quarter more
}
static void wrappedBriefingTextIsNotACommand(){ // DC_Rundown/Menu/init.con, line 19
    CHECK(!levelMenuCommandNeedsDispatch("opposition"));CHECK(!levelMenuCommandNeedsDispatch("the"));
}
static void levelDescriptionsStayOutOfTheWay(){
    CHECK(!levelMenuCommandNeedsDispatch("game.setmapid"));CHECK(!levelMenuCommandNeedsDispatch("game.setmultiplayerbriefingobjectives"));
}
static void aCommandTheOriginalNeverHadIsSkipped(){ // the_swamp/Menu/init.con, line 33
    CHECK(!levelMenuCommandNeedsDispatch("game.setobjecttemplate"));CHECK(levelMenuCommandNeedsDispatch("objecttemplate.setobjecttemplate"));
}
static void realEngineCommandsAreStillReported(){
    CHECK(levelMenuCommandNeedsDispatch("texturemanager.alternativepath"));CHECK(levelMenuCommandNeedsDispatch("game.setsomethingelse"));
}

int main(){
#define RUN(test) current=#test;test()
    RUN(anUnknownProcessorClockMeansTheLowestTier);
    RUN(theOriginalTiersStayTheSame);
    RUN(wrappedBriefingTextIsNotACommand);
    RUN(levelDescriptionsStayOutOfTheWay);
    RUN(aCommandTheOriginalNeverHadIsSkipped);
    RUN(realEngineCommandsAreStillReported);
    std::cout<<"6 online join tests passed"<<std::endl;
}
