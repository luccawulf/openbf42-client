// SPDX-License-Identifier: GPL-3.0-or-later
// Online Capture the Flag messages (0.20.0): event 0x1e and the announcements.
#include "ctf_events.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
static const char* current="";
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s: %s (line %d)\n",current,#x,__LINE__);std::exit(1);}}while(0)
// The client's bit reader, reading values written least significant bit first.
struct Bits {
    std::vector<bool> bits;size_t at=0;
    void put(uint32_t value,unsigned count){for(unsigned i=0;i<count;++i)bits.push_back((value>>i)&1);}
    uint32_t readUnsigned(unsigned count){uint32_t v=0;for(unsigned i=0;i<count;++i)if(bits.at(at++))v|=1u<<i;return v;}
    bool readBool(){return readUnsigned(1)!=0;}
};
static void aTakenFlagNamesItsCarrier(){ // GameEvent 0x1e read 0x4a4770: bool, then 8-bit player
    Bits b;b.put(1,1);b.put(5,8);const auto e=bf::net::readServerFlagEvent(b);
    CHECK(e.taken);CHECK(e.playerId==5);CHECK(b.at==9);
}
static void aDroppedFlagNamesWhoDroppedIt(){
    Bits b;b.put(0,1);b.put(200,8);const auto e=bf::net::readServerFlagEvent(b);
    CHECK(!e.taken);CHECK(e.playerId==200);
}
using bf::CtfAnnouncement;
static void theVoiceLineFollowsThePlayersTeam(){ // switch at 0x6e4393 over CTF.ssc's eight patches
    CHECK(bf::ctfSoundPatch(CtfAnnouncement::Stole,1)==0);CHECK(bf::ctfSoundPatch(CtfAnnouncement::Stole,2)==1);
    CHECK(bf::ctfSoundPatch(CtfAnnouncement::Captured,1)==2);CHECK(bf::ctfSoundPatch(CtfAnnouncement::Captured,2)==3);
    CHECK(bf::ctfSoundPatch(CtfAnnouncement::Returned,1)==4);CHECK(bf::ctfSoundPatch(CtfAnnouncement::Returned,2)==5);
}
static void aDroppedFlagUsesTheOriginalsOrder(){ // 0x493f62: team 1 passes 7, any other team 6
    CHECK(bf::ctfSoundPatch(CtfAnnouncement::Dropped,1)==7);CHECK(bf::ctfSoundPatch(CtfAnnouncement::Dropped,2)==6);
}
static void eachAnnouncementHasTheOriginalText(){
    CHECK(!std::strcmp(bf::ctfLexiconKey(CtfAnnouncement::Stole),"STOLE_THE_FLAG"));
    CHECK(!std::strcmp(bf::ctfLexiconKey(CtfAnnouncement::Captured),"CAPTURED_THE_FLAG"));
    CHECK(!std::strcmp(bf::ctfLexiconKey(CtfAnnouncement::Returned),"RETURNED_THE_FLAG"));
    CHECK(!std::strcmp(bf::ctfLexiconKey(CtfAnnouncement::Dropped),"DROPPED_THE_FLAG"));
}
static void scoreMessagesAnnounceOnlyInCtf(){ // 0x4ad8b2: reason 0 captured, 2 returned
    CHECK(bf::ctfScoreAnnouncement(0,1)==CtfAnnouncement::Captured);
    CHECK(bf::ctfScoreAnnouncement(2,1)==CtfAnnouncement::Returned);
    CHECK(!bf::ctfScoreAnnouncement(3,1));CHECK(!bf::ctfScoreAnnouncement(1,1));
    CHECK(!bf::ctfScoreAnnouncement(0,2));CHECK(!bf::ctfScoreAnnouncement(2,2)); // Conquest is unchanged
    CHECK(!bf::ctfScoreAnnouncement(0,4));
}
static void theFlagEventAnnouncesStoleOrDropped(){
    CHECK(bf::ctfFlagAnnouncement(true)==CtfAnnouncement::Stole);CHECK(bf::ctfFlagAnnouncement(false)==CtfAnnouncement::Dropped);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(aTakenFlagNamesItsCarrier);
    RUN(aDroppedFlagNamesWhoDroppedIt);
    RUN(theVoiceLineFollowsThePlayersTeam);
    RUN(aDroppedFlagUsesTheOriginalsOrder);
    RUN(eachAnnouncementHasTheOriginalText);
    RUN(scoreMessagesAnnounceOnlyInCtf);
    RUN(theFlagEventAnnouncesStoleOrDropped);
    std::printf("CTF event tests passed\n");
}
