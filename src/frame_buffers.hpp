// SPDX-License-Identifier: GPL-3.0-or-later
// Lets an animated mesh rewrite a few vertex buffers instead of allocating a new
// one every frame. Plain C++ so it can be tested on any machine.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace bf {
// Numbers the frames sent to the GPU. Frames can finish on any thread and, with
// more than one command queue, in any order.
class FrameClock {
    mutable std::mutex mutex_;
    std::set<uint64_t> running_;
    uint64_t submitted_=0;
public:
    uint64_t current()const{std::lock_guard<std::mutex> lock(mutex_);return submitted_+1;} // the frame being prepared
    uint64_t submit(){std::lock_guard<std::mutex> lock(mutex_);running_.insert(++submitted_);return submitted_;}
    void finish(uint64_t frame){std::lock_guard<std::mutex> lock(mutex_);running_.erase(frame);}
    // The GPU is done with this frame and all earlier ones.
    uint64_t finished()const{std::lock_guard<std::mutex> lock(mutex_);return running_.empty()?submitted_:*running_.begin()-1;}
};
// The buffers of one mesh part. Moving is fine; a copy would share buffers that
// the original goes on to rewrite.
template<class Buffer> class FrameRing {
    struct Slot {Buffer buffer;uint64_t lastFrame;};
    std::vector<Slot> slots_;
    size_t shown_=0;
public:
    static constexpr size_t limit=4; // three frames in flight and the one being prepared
    FrameRing()=default;
    FrameRing(const FrameRing&)=delete;
    FrameRing& operator=(const FrameRing&)=delete;
    FrameRing(FrameRing&&)noexcept=default;
    FrameRing& operator=(FrameRing&&)noexcept=default;
    // A buffer no unfinished frame can read. Without one it creates another; past
    // the limit that replaces the oldest, which Metal keeps alive until it is done.
    template<class Create> Buffer next(const FrameClock& clock,Create create){
        if(!slots_.empty())slots_[shown_].lastFrame=clock.current();
        const auto oldest=std::min_element(slots_.begin(),slots_.end(),[](const Slot& a,const Slot& b){return a.lastFrame<b.lastFrame;});
        if(oldest!=slots_.end()&&oldest->lastFrame<=clock.finished()){shown_=size_t(oldest-slots_.begin());return oldest->buffer;}
        Buffer fresh=create();
        if(slots_.size()<limit){slots_.push_back({fresh,0});shown_=slots_.size()-1;}
        else{shown_=size_t(oldest-slots_.begin());oldest->buffer=fresh;}
        return fresh;
    }
    size_t size()const{return slots_.size();}
};
}
