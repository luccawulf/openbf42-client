// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <functional>
namespace bf {
struct AiPerformanceCounter {
    std::function<uint64_t()> counter,frequency;
};
// Actual IAITimer semantics: game time and last tick are separate float words;
// the CPU-budget clock measures counter seconds from the current action start.
// It is shared by AIMain, both SAI instances and every registered BotMain.
class AiMainClock {
    float time_=0,delta_=0;
    uint64_t origin_=0,frequency_=0;
    AiPerformanceCounter performance_;
public:
    std::function<double(double)> replayBudgetSample;
    explicit AiMainClock(AiPerformanceCounter);
    void tick(float seconds);
    void resetGameTime(); // original leaves the last tick delta untouched
    void beginAction(); // counter query first, then frequency query
    double gameTime()const{return double(time_);}
    double timeIncrease()const{return double(delta_);}
    double updateTime()const;
};
// Native macOS platform counterpart of the retail counter/frequency API.
// Uses the monotonic hardware clock, never render delta or process CPU time.
AiPerformanceCounter nativeAiPerformanceCounter();
}
