// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <numeric>

namespace bf {
// Presentation callbacks may arrive after the monitor was toggled off. Each
// session owns its history for the lifetime of its outstanding drawables.
class FrameMonitor {
public:
    static constexpr size_t capacity=120;
    struct Sample {
        std::array<double,capacity> ms{};
        size_t count=0;
        double fps=0,p95=0,gpu=0;
        bool displayed=false;
    };
    void present(double time){std::lock_guard<std::mutex> lock(mutex);displayed.record(time);}
    void submit(double time){std::lock_guard<std::mutex> lock(mutex);submitted.record(time);}
    void complete(double start,double end){
        std::lock_guard<std::mutex> lock(mutex);
        if(std::isfinite(start)&&std::isfinite(end)&&start>0&&end>start&&end>lastCompletion){
            gpu=(end-start)*1000;lastCompletion=end;
        }
    }
    Sample sample() const {
        Sample s;
        {
            std::lock_guard<std::mutex> lock(mutex);
            // The compositor can return zero presentedTime for drawables it never
            // displayed. Show explicitly labeled submission cadence in that case.
            s.displayed=displayed.count&&displayed.previous>=submitted.previous-1.;
            const auto& history=s.displayed?displayed:submitted;
            s.count=history.count;s.gpu=gpu;
            for(size_t i=0;i<s.count;++i)s.ms[i]=history.ms[(history.next+capacity-s.count+i)%capacity];
        }
        if(s.count){
            auto sorted=s.ms;
            s.fps=1000*s.count/std::accumulate(sorted.begin(),sorted.begin()+s.count,0.);
            const auto rank=(95*s.count+99)/100-1;
            std::nth_element(sorted.begin(),sorted.begin()+rank,sorted.begin()+s.count);
            s.p95=sorted[rank];
        }
        return s;
    }
private:
    struct History {
        std::array<double,capacity> ms{};
        size_t next=0,count=0;
        double previous=0;
        void record(double time){
            if(!std::isfinite(time)||time<=previous)return;
            if(previous>0){
                ms[next]=(time-previous)*1000;
                next=(next+1)%capacity;
                count=std::min(capacity,count+1);
            }
            previous=time;
        }
    };
    mutable std::mutex mutex;
    History displayed,submitted;
    double lastCompletion=0,gpu=0;
};
}
