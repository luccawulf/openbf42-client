// SPDX-License-Identifier: GPL-3.0-or-later
// The original Item network state that CTF flags use (0.20.0).
#include "item_network_sample.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
static const char* current="";
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s: %s (line %d)\n",current,#x,__LINE__);std::exit(1);}}while(0)
struct Bits {
    std::vector<bool> bits;size_t at=0;
    void put(uint32_t value,unsigned count){for(unsigned i=0;i<count;++i)bits.push_back((value>>i)&1);}
    void putFloat(float f){uint32_t raw;std::memcpy(&raw,&f,4);put(raw,32);}
    uint32_t readUnsigned(unsigned count){uint32_t v=0;for(unsigned i=0;i<count;++i)if(bits.at(at++))v|=1u<<i;return v;}
    bool readBool(){return readUnsigned(1)!=0;}
};
static void anEmptyUpdateChangesNothing(){
    Bits b;b.put(0,5);bf::ItemNetworkSample s;s.owner=4;
    CHECK(bf::readItemNetworkSample(b,s)==0);CHECK(b.at==5);CHECK(s.owner==4);CHECK(s.enabled);
}
static void theFullStateReadsInTheOriginalsOrder(){ // ItemNetworkable receive 0x55da80
    Bits b;b.put(31,5);b.putFloat(1283.18f);b.putFloat(107.5f);b.putFloat(-8.25f);
    b.put(7,32);b.put(0x12345678,32);b.put(0,1);b.put(2,32);
    bf::ItemNetworkSample s;CHECK(bf::readItemNetworkSample(b,s)==31);CHECK(b.at==5+96+32+32+1+32);
    CHECK(s.position[0]==1283.18f&&s.position[1]==107.5f&&s.position[2]==-8.25f);
    CHECK(s.owner==7);CHECK(s.value==0x12345678);CHECK(!s.enabled);CHECK(s.team==2);
}
static void aFreeFlagHasNoCarrier(){ // the owner is a raw 32-bit -1
    Bits b;b.put(2,5);b.put(0xffffffffu,32);bf::ItemNetworkSample s;s.owner=3;
    CHECK(bf::readItemNetworkSample(b,s)==2);CHECK(s.owner==-1);
}
static void onlyTheMarkedFieldsAreRead(){
    Bits b;b.put(8|16,5);b.put(1,1);b.put(1,32);bf::ItemNetworkSample s;s.owner=9;s.position={1,2,3};
    CHECK(bf::readItemNetworkSample(b,s)==24);CHECK(s.enabled);CHECK(s.team==1);CHECK(s.owner==9);CHECK(s.position[2]==3);
    CHECK(b.at==5+1+32);
}
static void aBrokenPositionIsRejected(){
    Bits b;b.put(1,5);b.put(0x7fc00000u,32);b.putFloat(0);b.putFloat(0);bf::ItemNetworkSample s;
    CHECK(!bf::itemNetworkPositionValid([&]{bf::readItemNetworkSample(b,s);return s;}()));
    bf::ItemNetworkSample fine;CHECK(bf::itemNetworkPositionValid(fine));
}
static void aReleasedFlagWithoutAPositionGoesBackToItsLastNetworkedPlace(){
    // A capture: the server returns the flag to its pole, which it never left on
    // the server, so the update carries only the owner (seen on a live server, 0.20.0).
    CHECK(bf::itemReleasedWithoutPosition(2,7,-1));
    CHECK(!bf::itemReleasedWithoutPosition(2|1,7,-1)); // a drop sends where it fell
    CHECK(!bf::itemReleasedWithoutPosition(2,-1,-1));  // it was not carried
    CHECK(!bf::itemReleasedWithoutPosition(2,-1,4));   // a pickup
    CHECK(!bf::itemReleasedWithoutPosition(8,7,7));    // no owner news
}
int main(){
#define RUN(test) current=#test;test()
    RUN(anEmptyUpdateChangesNothing);
    RUN(theFullStateReadsInTheOriginalsOrder);
    RUN(aFreeFlagHasNoCarrier);
    RUN(onlyTheMarkedFieldsAreRead);
    RUN(aBrokenPositionIsRejected);
    RUN(aReleasedFlagWithoutAPositionGoesBackToItsLastNetworkedPlace);
    std::printf("item network sample tests passed\n");
}
