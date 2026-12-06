// SPDX-License-Identifier: GPL-3.0-or-later
// The movement scales live prediction used for each input, reused when a correction replays it (0.19.1).
#include "predicted_scales.hpp"
#include <cstdio>
#include <cstdlib>
static const char* current="";
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s: %s (line %d)\n",current,#x,__LINE__);std::exit(1);}}while(0)
static void aReplayedInputTurnsAsItWasPredicted(){
    bf::PredictedScales s;s.record(10,{1,.5f,1});s.record(11,{.8f,.25f,.8f});
    CHECK(s.find(10)&&(*s.find(10))[1]==.5f);CHECK(s.find(11)&&(*s.find(11))[1]==.25f);
    CHECK(!s.find(12)); // never predicted: the caller keeps its own
}
static void confirmedInputsAreForgotten(){
    bf::PredictedScales s;for(uint32_t i=1;i<=5;++i)s.record(i,{1,float(i),1});
    s.forgetThrough(3);CHECK(!s.find(3)&&!s.find(1));CHECK(s.find(4)&&(*s.find(4))[1]==4);
    s.forgetThrough(0xfffffff0u);CHECK(s.find(4)); // a sequence far behind (wrapped) forgets nothing newer
}
static void theHistoryStaysSmall(){
    bf::PredictedScales s;for(uint32_t i=0;i<1000;++i)s.record(i,{1,1,1});
    CHECK(!s.find(0));CHECK(s.find(999));
}
static void aResetForgetsEverything(){bf::PredictedScales s;s.record(7,{1,.5f,1});s.clear();CHECK(!s.find(7));}
int main(){
#define RUN(test) current=#test;test()
    RUN(aReplayedInputTurnsAsItWasPredicted);
    RUN(confirmedInputsAreForgotten);
    RUN(theHistoryStaysSmall);
    RUN(aResetForgetsEverything);
    std::printf("predicted scale tests passed\n");
}
