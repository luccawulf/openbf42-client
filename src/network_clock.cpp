// SPDX-License-Identifier: GPL-3.0-or-later
#include "network_clock.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace bf::net {
void NetworkClock::accepted(uint32_t localMilliseconds,uint32_t serverMilliseconds){
    if(accepted_)throw std::logic_error("Battlefield connection clock accepted twice");
    // _connect 0x276998..0x2769a8: original arithmetic wraps its32-bit offset.
    offset_+=serverMilliseconds-correctedTime(localMilliseconds);
    noteReceived(localMilliseconds);accepted_=true;enableTimeSync(5,200);
}
void NetworkClock::enableTimeSync(uint32_t correctionThreshold,uint32_t initialInterval){
    threshold_=correctionThreshold;initialInterval_=initialInterval;
    syncEnabled_=true;windowReady_=false;sampleIndex_=0;
}
bool NetworkClock::timedOut(uint32_t localMilliseconds)const{
    // Preserve unsigned addition and strict comparison (not >= or abs(delta)).
    return localMilliseconds>uint32_t(lastReceive_+timeout_);
}
bool NetworkClock::pingDue(uint32_t localMilliseconds)const{
    return accepted_&&localMilliseconds>uint32_t(lastPing_+pingInterval());
}
void NetworkClock::markPingAttempt(uint32_t localMilliseconds){
    if(!accepted_)throw std::logic_error("Battlefield ping attempted before acceptance");
    lastPing_=localMilliseconds;
}
int64_t NetworkClock::signedOffsetMilliseconds()const{
    return offset_<=uint32_t(std::numeric_limits<int32_t>::max())?int64_t(offset_):int64_t(offset_)-0x100000000LL;
}
uint32_t NetworkClock::correctedTime(uint32_t localMilliseconds)const{
    // getTime converts signed offset to double, adds elapsed milliseconds,
    // then calls PPC's saturating unsigned conversion0x7a4420. Millisecond
    // inputs are already truncated; adding an integer offset preserves that.
    const int64_t corrected=int64_t(localMilliseconds)+signedOffsetMilliseconds();
    if(corrected<0)return 0;
    if(corrected>=0x100000000LL)return std::numeric_limits<uint32_t>::max();
    return uint32_t(corrected);
}
bool NetworkClock::updateTimeSync(uint32_t rtt,uint32_t serverReplyTime,uint32_t correctedLocalNow){
    if(!syncEnabled_)return false;
    if(rtt!=0&&rtt<1000){
        samples_[sampleIndex_++]=rtt;
        if(sampleIndex_==samples_.size()){sampleIndex_=0;windowReady_=true;}
    }
    if(!windowReady_)return false;
    auto sorted=samples_;std::sort(sorted.begin(),sorted.end());
    window_={sorted[10],sorted[15],sorted[26]};
    if(rtt>window_.sorted10)return false;
    const uint32_t adjustment=(rtt>>1)+serverReplyTime-correctedLocalNow;
    // Original cmplw at0x2781a0 compares unsigned delta to threshold. Small
    // negative errors therefore wrap and are applied; do not use abs(error).
    if(adjustment<=threshold_)return false;
    offset_+=adjustment;return true;
}
std::optional<NetworkConnectionProfile> originalConnectionProfile(int type){
    static constexpr std::array<NetworkConnectionProfile,6> profiles{{
        {10,4,160,260,200,200},{10,4,160,260,200,200},{0,10,160,350,200,200},
        {0,20,320,400,200,200},{0,20,320,512,200,200},{0,20,320,640,200,200}
    }};
    if(type==6)return {};
    if(type<0||type>=int(profiles.size()))throw std::invalid_argument("Invalid Battlefield connection profile");
    return profiles[size_t(type)];
}
void PeerSnapshotClock::observe(uint32_t frame){
    if(!latest_||frame>*latest_)latest_=frame;
}
float PeerSnapshotClock::advance(float worldMs,double fps,uint32_t lag,uint32_t lead){
    if(!latest_)return worldMs;
    const auto frame=*latest_;
    // RotationalBundle holds the most recent angle past the end of its
    // sample ring. A missing tick followed by two frames otherwise turns
    // the passenger twice as far on the next tick. Advance at simulation
    // rate inside the profile's interpolation window, never beyond delivery.
    const double earliest=double(frame)-double(lag)*fps/1000.;
    carrierFrame_=carrierFrame_?std::clamp(*carrierFrame_+1.,earliest,double(frame)):double(frame);
    if(!cursor_)cursor_=frame;
    else if(sampled_==latest_){
        // No packet this tick. Keep the normal bounded extrapolation path.
        if(*cursor_!=UINT32_MAX)++*cursor_;
    }else if(*cursor_>frame){
        // A late packet must not reverse the display clock. After a genuine
        // interruption the old extrapolation has expired, so re-anchor.
        if(double(*cursor_-frame)*1000.0>double(lead)*fps)cursor_=frame;
    }else if(*cursor_<frame){
        // Advance once per simulation step, not once per packet. Multiple
        // arrivals in the same step provide one new endpoint.
        cursor_=std::max(*cursor_+1,*sampled_);
    }
    sampled_=frame;
    // Networkable::predict subtracts the profile's interpolation time. Keep
    // its original target whenever it is already behind the delivery cursor.
    return std::min(worldMs,float(1000.0*(double(*cursor_)/fps))+float(lag));
}
float PeerSnapshotClock::carrierTime(float peerMs,double fps,uint32_t interpolationMs)const{
    if(!carrierFrame_)return peerMs;
    return std::min(peerMs,float(1000.*(*carrierFrame_/fps))+float(interpolationMs));
}
NetworkSendCadence::NetworkSendCadence(int32_t commandRate):rate_(commandRate){setCommandRate(commandRate);}
void NetworkSendCadence::setCommandRate(int32_t commandRate){
    if(commandRate<0)throw std::invalid_argument("Battlefield command rate must not be negative");
    rate_=commandRate;
}
bool NetworkSendCadence::advance(float elapsedSeconds,int simulationFrameCount,int connectionType){
    if(!std::isfinite(elapsedSeconds))
        throw std::invalid_argument("Invalid Battlefield network update delta");
    remaining_-=elapsedSeconds;
    if(remaining_<=0||(simulationFrameCount>0&&connectionType!=0)){
        remaining_=rate_==0?std::numeric_limits<float>::infinity():1.0f/static_cast<float>(rate_);return true;
    }
    return false;
}
}
