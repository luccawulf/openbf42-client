// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace bf::net {
struct NetworkRttWindow {
    uint32_t sorted10{},sorted15{},sorted26{};
};

// Recovered NetClient millisecond timing. Inputs are elapsed local time since
// the first connect attempt reset its clock, not time since the accept arrived.
// Socket state/dispatch and calling this from the original update order remain
// the connection owner's responsibility; no OS clock or network access here.
class NetworkClock {
public:
    explicit NetworkClock(uint32_t receiveTimeoutMilliseconds=30000):timeout_(receiveTimeoutMilliseconds){}
    void accepted(uint32_t localMilliseconds,uint32_t serverMilliseconds);
    void noteReceived(uint32_t localMilliseconds){lastReceive_=localMilliseconds;}
    bool timedOut(uint32_t localMilliseconds)const;
    bool pingDue(uint32_t localMilliseconds)const;
    // Retail stores this timestamp before attempting the socket send.
    void markPingAttempt(uint32_t localMilliseconds);
    uint32_t correctedTime(uint32_t localMilliseconds)const;
    // Exact updateTimeSync(rtt,serverReplyTime,correctedLocalNow) inputs. The
    // caller obtains RTT by unsigned subtraction of the echoed local time.
    bool updateTimeSync(uint32_t roundTripMilliseconds,uint32_t serverReplyTime,
                        uint32_t correctedLocalNow);
    void enableTimeSync(uint32_t correctionThreshold,uint32_t initialInterval);
    uint32_t pingInterval()const{return syncEnabled_&&!windowReady_?(initialInterval_<3000?initialInterval_:3000):3000;}
    uint32_t lastReceiveTime()const{return lastReceive_;}
    uint32_t lastPingTime()const{return lastPing_;}
    uint32_t receiveTimeout()const{return timeout_;}
    uint32_t offsetBits()const{return offset_;}
    int64_t signedOffsetMilliseconds()const;
    bool sampleWindowReady()const{return windowReady_;}
    size_t sampleWriteIndex()const{return sampleIndex_;}
    const NetworkRttWindow& rttWindow()const{return window_;}
private:
    uint32_t timeout_,lastReceive_{},lastPing_{},offset_{};
    uint32_t threshold_{5},initialInterval_{200};
    bool accepted_{},syncEnabled_{},windowReady_{};
    size_t sampleIndex_{};
    std::array<uint32_t,32> samples_{};
    NetworkRttWindow window_{};
};

struct NetworkConnectionProfile {
    int32_t commandRate{},serverUpdateRate{},clientPacketBytes{},profileWord3{};
    uint32_t interpolationMs{},extrapolationMs{};
};
// Original six-entry g_connectionTypes table. Type6 is explicitly ignored by
// GameClient::setConnectionType; other invalid indices are rejected natively.
std::optional<NetworkConnectionProfile> originalConnectionProfile(int type);

// One server timeline per remote world. Numbered inputs replayed for the
// local controller are not extra elapsed ticks for the other players.
class PeerSnapshotClock {
    std::optional<uint32_t> latest_,sampled_,cursor_;
    std::optional<double> carrierFrame_;
public:
    void observe(uint32_t serverFrame);
    float advance(float worldMs,double fps,uint32_t interpolationMs,uint32_t extrapolationMs);
    // A remote parent carrying the local camera needs both position and
    // rotation bracketed by received states. Sampling never advances the clock.
    float carrierTime(float peerMs,double fps,uint32_t interpolationMs)const;
};

// GameClient::processGameStateAndSendPackets's frame-delta gate. Its constructor
// starts due immediately at20Hz, then connect applies the selected profile.
// Socket flushing itself is NOT gated by this timer. This class schedules
// construction/queueing of messages. Rate0 relies on the simulation-frame gate.
class NetworkSendCadence {
public:
    explicit NetworkSendCadence(int32_t commandRate=20);
    bool advance(float elapsedSeconds,int simulationFrameCount=0,int connectionType=0);
    void setCommandRate(int32_t commandRate);
    int32_t commandRate()const{return rate_;}
    float remainingSeconds()const{return remaining_;}
private:
    int32_t rate_;
    float remaining_{};
};
}
