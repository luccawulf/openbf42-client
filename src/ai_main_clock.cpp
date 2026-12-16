// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_main_clock.hpp"
#include "binary.hpp"
#include <mach/mach_time.h>
namespace bf {
AiMainClock::AiMainClock(AiPerformanceCounter performance):performance_(std::move(performance)){
    demand(performance_.counter&&performance_.frequency,"AI clock requires actual performance counter/frequency providers");
    beginAction();
}
void AiMainClock::tick(float seconds){time_=float(time_+seconds);delta_=seconds;}
void AiMainClock::resetGameTime(){time_=0;}
void AiMainClock::beginAction(){
    origin_=performance_.counter();frequency_=performance_.frequency();
    demand(frequency_!=0,"Native guard: AI performance counter frequency is zero");
}
double AiMainClock::updateTime()const{
    const uint64_t now=performance_.counter();
    // Retail subfc/subfe is a 64-bit subtraction before separate conversions
    // of the elapsed ticks and frequency to double, followed by fdiv.
    const double elapsed=double(now-origin_)/double(frequency_);
    return replayBudgetSample?replayBudgetSample(elapsed):elapsed;
}
AiPerformanceCounter nativeAiPerformanceCounter(){
    mach_timebase_info_data_t base{};
    demand(mach_timebase_info(&base)==KERN_SUCCESS&&base.numer&&base.denom,"Native AI counter has no valid mach timebase");
    // Supported Apple Silicon clocks expose an integral tick frequency. Do
    // not silently truncate a hypothetical fractional native frequency.
    const uint64_t numerator=1000000000ull*uint64_t(base.denom);
    demand(numerator%base.numer==0,"Native AI counter frequency is not integral");
    const uint64_t frequency=numerator/base.numer;
    return {[]{return mach_absolute_time();},[frequency]{return frequency;}};
}
}
