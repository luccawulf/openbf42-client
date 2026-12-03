// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Isrc tests/ios_performance.cpp
#include "ai_real_handles.hpp"
#include "frame_buffers.hpp"
#include "frame_share.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <type_traits>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

struct Pool { // hands out numbered buffers and counts how many were made
    int made=0;
    int take(FrameRing<int>& ring,const FrameClock& clock){return ring.next(clock,[&]{return ++made;});}
};

static void aFrameCountsAsFinishedOnlyWhenEveryEarlierOneHas(){
    FrameClock clock;CHECK(clock.current()==1);CHECK(clock.finished()==0);
    const auto first=clock.submit(),second=clock.submit();
    CHECK(first==1);CHECK(second==2);CHECK(clock.current()==3);
    clock.finish(second);CHECK(clock.finished()==0); // frames on another queue can end out of order
    clock.finish(first);CHECK(clock.finished()==2);
}
static void aBufferIsNotRewrittenWhileTheGpuMayReadIt(){
    FrameClock clock;FrameRing<int> ring;Pool pool;
    const int a=pool.take(ring,clock);const auto first=clock.submit();
    const int b=pool.take(ring,clock);CHECK(b!=a);
    clock.submit();
    clock.finish(first); // a was still shown while frame 2 was being prepared
    const int c=pool.take(ring,clock);CHECK(c!=a);CHECK(c!=b);
}
static void aBufferIsReusedOnceItsFramesFinish(){
    FrameClock clock;FrameRing<int> ring;Pool pool;
    for(int i=0;i<100;++i){pool.take(ring,clock);clock.finish(clock.submit());}
    CHECK(pool.made==2);
}
static void threeFramesInFlightSettleOnFourBuffers(){
    FrameClock clock;FrameRing<int> ring;Pool pool;
    for(uint64_t i=1;i<=100;++i){pool.take(ring,clock);clock.submit();if(i>2)clock.finish(i-2);}
    CHECK(pool.made<=4);
}
static void twoUpdatesInOneFrameUseTwoBuffers(){
    FrameClock clock;FrameRing<int> ring;Pool pool;
    const int a=pool.take(ring,clock),b=pool.take(ring,clock);CHECK(a!=b);
}
static void withNothingFreeItMakesANewBufferAndStaysSmall(){
    FrameClock clock;FrameRing<int> ring;Pool pool;int last=0;
    for(int i=0;i<50;++i){const int next=pool.take(ring,clock);CHECK(next!=last);last=next;} // no frame is ever submitted
    CHECK(pool.made==50);CHECK(ring.size()==FrameRing<int>::limit);
}
static void aRingCannotBeCopied(){
    CHECK(!std::is_copy_constructible<FrameRing<int>>::value);CHECK(!std::is_copy_assignable<FrameRing<int>>::value);
    CHECK(std::is_nothrow_move_constructible<FrameRing<int>>::value);CHECK(std::is_nothrow_move_assignable<FrameRing<int>>::value);
}

static void findsAHandleByObjectAndForgetsItWhenErased(){
    RealHandles<int> handles;int a=0,b=0;
    handles.emplace(7,&a);handles.emplace(3,&b);
    CHECK(handles.find(7)==&a);CHECK(handles.find(9)==nullptr);
    uint32_t handle=0;
    CHECK(handles.handleOf(&a,handle)&&handle==7);CHECK(handles.handleOf(&b,handle)&&handle==3);
    handles.erase(7);CHECK(!handles.handleOf(&a,handle));CHECK(handles.find(7)==nullptr);CHECK(handles.handleOf(&b,handle)&&handle==3);
    handles.erase(7);CHECK(!handles.handleOf(nullptr,handle));
}
static void anObjectWithTwoHandlesGivesTheLowest(){ // the old search went through handles in order
    RealHandles<int> handles;int a=0;uint32_t handle=0;
    handles.emplace(8,&a);handles.emplace(2,&a);CHECK(handles.handleOf(&a,handle)&&handle==2);
    handles.erase(2);CHECK(handles.handleOf(&a,handle)&&handle==8);
}
static void aHandleAlreadyInUseKeepsItsObject(){ // std::map::emplace did the same
    RealHandles<int> handles;int a=0,b=0;uint32_t handle=0;
    handles.emplace(5,&a);handles.emplace(5,&b);
    CHECK(handles.find(5)==&a);CHECK(!handles.handleOf(&b,handle));CHECK(handles.handleOf(&a,handle)&&handle==5);
}

static void aSixtiethOfASecondIsExactlyOneFrame(){ // the original values, bit for bit
    displayFrameShare()=1;CHECK(frameBlend(.25f)==.25f);CHECK(frameStep(.3f)==.3f);
}
static void easingTakesTheSameTimeAtAnyFrameRate(){
    for(const float rate:{30.f,60.f,120.f}){
        displayFrameShare()=60/rate;float value=0,moved=0;
        for(int i=0;i<int(rate);++i){value+=(1-value)*frameBlend(.05f);moved+=frameStep(.01f);}
        CHECK(std::fabs(value-.954f)<.002f);CHECK(std::fabs(moved-.6f)<.001f);
    }
    displayFrameShare()=1;
}
static void aLongPauseDoesNotFlingAnythingAway(){
    setDisplayFrame(5);CHECK(displayFrameShare()==4);CHECK(frameBlend(.25f)<1);setDisplayFrame(0);CHECK(displayFrameShare()>0);
    setDisplayFrame(1/120.);CHECK(std::fabs(displayFrameShare()-.5f)<1e-5f);displayFrameShare()=1;
}

int main(){
#define RUN(test) current=#test;test()
    RUN(aFrameCountsAsFinishedOnlyWhenEveryEarlierOneHas);
    RUN(aBufferIsNotRewrittenWhileTheGpuMayReadIt);
    RUN(aBufferIsReusedOnceItsFramesFinish);
    RUN(threeFramesInFlightSettleOnFourBuffers);
    RUN(twoUpdatesInOneFrameUseTwoBuffers);
    RUN(withNothingFreeItMakesANewBufferAndStaysSmall);
    RUN(aRingCannotBeCopied);
    RUN(findsAHandleByObjectAndForgetsItWhenErased);
    RUN(anObjectWithTwoHandlesGivesTheLowest);
    RUN(aHandleAlreadyInUseKeepsItsObject);
    RUN(aSixtiethOfASecondIsExactlyOneFrame);
    RUN(easingTakesTheSameTimeAtAnyFrameRate);
    RUN(aLongPauseDoesNotFlingAnythingAway);
    std::cout<<"13 performance tests passed"<<std::endl;
}
