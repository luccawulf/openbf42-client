// SPDX-License-Identifier: GPL-3.0-or-later
// How often far soldiers' skins are bent: clang++ -std=c++17 -Isrc tests/soldier_skin_pace.cpp
#include "soldier_skin_pace.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static float shareAt(float metres){return .9f*1.92f/metres;} // 1.8 m tall in the iPad's usual 55 degree picture

static void closeSoldiersAreBentEveryFrame(){CHECK(soldierSkinInterval(shareAt(5))==1&&soldierSkinInterval(shareAt(25))==1&&soldierSkinInterval(.06f)==1);}
static void fartherOnesLessOften(){
    CHECK(soldierSkinInterval(shareAt(50))==2&&soldierSkinInterval(shareAt(100))==4&&soldierSkinInterval(shareAt(300))==8);
    CHECK(soldierSkinInterval(.0599f)==2&&soldierSkinInterval(.025f)==2&&soldierSkinInterval(.0249f)==4&&soldierSkinInterval(.01f)==4&&soldierSkinInterval(.0099f)==8);
    CHECK(soldierSkinInterval(0)==8); // never less often than every eighth frame
}
static void neverLessOftenWhenCloser(){unsigned last=8;for(float m=1000;m>=1;m*=.95f){const unsigned n=soldierSkinInterval(shareAt(m));CHECK(n<=last);last=n;}}
static void zoomingInMakesHimBigger(){CHECK(soldierSkinInterval(shareAt(100))==4&&soldierSkinInterval(4*shareAt(100))==1);}
static void eachIsBentOnceInHisIntervalAndTheWorkIsSpread(){
    for(const unsigned n:{1u,2u,4u,8u}){
        for(size_t who=0;who<16;++who){int due=0;for(uint64_t f=100;f<100+8;++f)due+=soldierSkinDue(n,f,who);CHECK(due==int(8/n));}
        for(uint64_t f=0;f<8;++f){int due=0;for(size_t who=0;who<16;++who)due+=soldierSkinDue(n,f,who);CHECK(due==int(16/n));}
    }
}
int main(){
    current="close";closeSoldiersAreBentEveryFrame();
    current="farther";fartherOnesLessOften();
    current="monotonic";neverLessOftenWhenCloser();
    current="zoom";zoomingInMakesHimBigger();
    current="spread";eachIsBentOnceInHisIntervalAndTheWorkIsSpread();
    std::cout<<"soldier skin pace: all passed\n";
}
