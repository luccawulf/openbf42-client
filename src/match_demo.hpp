// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "binary.hpp"
#include "front_skirmish.hpp"
#include "jeep_live.hpp"
#include "network_join_content.hpp"
#include <fstream>
#include <memory>

namespace bf::demo {
// The weather a local match was recorded under (0.24.0, iOS), from its first frame on: what it is (weather.hpp's
// plan), how far its clock had run, what lay on the ground, and the sea: whether storms raised it, where it
// stood and the swell's clock. The playback runs the same weather and the same water under the same inputs.
struct WeatherStart {
    uint8_t weather=0;bool changing=false;uint32_t seed=0;double seconds=0;
    float wet=0,snow=0;
    bool sea=false;float rise=0,swell=0,clock=0;
};
struct Header {
    std::string mod,map,playerName;
    FrontMatchSettings settings;
    uint32_t bots=0,seed=0;
    std::optional<int32_t> restartGroup;
    std::optional<net::SetLevelEvent> remote;
    std::optional<net::ServerGameRulesEvent> rules;
    std::optional<uint8_t> status;
    std::optional<WeatherStart> weather; // only where there was any: such a recording is version 5; Battle Royale is 6
};
enum class Gesture:uint8_t {MenuClick,MenuEnter,VehicleCamera,NightToggle,ToggleGear,ToggleHover,MusicToggle,MusicClose,MusicStop,MusicTrack,CycleSupply,UseSupply};
struct Action {Gesture kind{};float x=0,y=0;int32_t value=0;};
struct PlayerHit {
    uint32_t inputCount=0;
    float amount=0;
    V3 place{};
    DamageAttribution who;
    bool collision=false;
};
struct HostedTickTimes {
    std::vector<double> aiBudget,weaponTime;
};
struct HostedState {
    bool alive=false,independentRoot=false;
    float hitpoints=0;
    V3 position{};
    std::vector<HostedTickTimes> times;
    std::vector<PlayerHit> hits;
    HostedTickTimes& recordTimes(size_t index){
        if(index>=times.size())times.resize(index+1);
        return times[index];
    }
};
struct Frame {
    double seconds{};
    bool focused=true,menu=false,score=false,map=false;
    std::vector<Action> actions;
    std::vector<JeepLiveInput> hosted;
    std::vector<AiPlayerInput> online;
    std::vector<net::StartupReceiveResult> packets,inFramePackets;
    uint32_t serverTime=0,inFrameTime=0;
    M4 camera=matrix_identity_float4x4;
    float fov=1;
    std::optional<uint8_t> remoteTicks;
    std::optional<HostedState> player;
};
class Writer {
    std::ofstream file;
public:
    Writer(const std::filesystem::path&,Header);
    void append(Frame&);
};
class Reader {
    std::ifstream file;
public:
    Header header;
    uint8_t version=0;
    bool incompleteTail=false;
    explicit Reader(const std::filesystem::path&);
    bool next(Frame&);
};
}
