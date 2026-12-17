// SPDX-License-Identifier: GPL-3.0-or-later
#include "match_demo.hpp"
#include <type_traits>
namespace bf::demo {
namespace {
constexpr uint32_t maximumRecord=16u<<20;
struct Sink { static constexpr bool read=false;Bytes bytes;uint8_t version=2;
    void raw(void* p,size_t n){demand(n<=maximumRecord-bytes.size(),"Match replay record too large");auto b=static_cast<uint8_t*>(p);bytes.insert(bytes.end(),b,b+n);}
};
struct Source {static constexpr bool read=true;bf::Reader data;
    uint8_t version=2;
    size_t allocationLeft=64u<<20;
    void allocate(size_t count,size_t width){
        demand(count<=allocationLeft/width,"Excessive match replay memory request");
        allocationLeft-=count*width;
    }
    void raw(void* p,size_t n){data.need(n);std::memcpy(p,data.bytes.data()+data.p,n);data.p+=n;}
};
template<class A,class T> auto io(A& a,T& v)->std::enable_if_t<std::is_arithmetic_v<T>||std::is_enum_v<T>>{
    // Format v1 is little-endian IEEE754, on the supported ARM64 target.
    static_assert(__BYTE_ORDER__==__ORDER_LITTLE_ENDIAN__);
    if constexpr(std::is_same_v<T,bool>){uint8_t b=v?1:0;a.raw(&b,1);demand(b<=1,"Invalid replay boolean");v=b!=0;}
    else {a.raw(&v,sizeof(v));if constexpr(std::is_floating_point_v<T>)demand(std::isfinite(v),"Nonfinite match replay value");}
}
template<class A,class... T>void fields(A& a,T&... values);
template<class A,class T>void io(A& a,std::optional<T>& v){bool present=v.has_value();io(a,present);if constexpr(A::read){if(present)v.emplace();else v.reset();}if(present)fields(a,*v);}
template<class A,class T,size_t N>void io(A& a,std::array<T,N>& v){for(auto& x:v)fields(a,x);}
template<class A,class T>void io(A& a,std::vector<T>& v){
    uint32_t n=uint32_t(v.size());io(a,n);
    constexpr uint32_t max=std::is_same_v<T,uint8_t>?maximumRecord:65536;
    demand(n<=max,"Invalid replay list size");
    if constexpr(A::read){a.data.need(n);a.allocate(n,sizeof(T));v.resize(n);}
    if constexpr(std::is_same_v<T,uint8_t>){if(n)a.raw(v.data(),n);}else for(auto& x:v)fields(a,x);
}
template<class A>void io(A& a,std::string& s){uint32_t n=uint32_t(s.size());io(a,n);demand(n<=4096,"Invalid replay text size");if constexpr(A::read){a.data.need(n);a.allocate(n,1);s.resize(n);}if(n)a.raw(s.data(),n);}
template<class A>void io(A& a,V3& v){for(int i=0;i<3;++i){float f=v[i];io(a,f);v[i]=f;}}
template<class A>void io(A& a,M4& m){for(auto& c:m.columns)for(int i=0;i<4;++i){float f=c[i];io(a,f);c[i]=f;}}
#define DEMO_FIELDS(Type,...) template<class A> void io(A& a,Type& v){fields(a,__VA_ARGS__);}
DEMO_FIELDS(FrontMatchSettings,v.team,v.players,v.botSkill,v.teamRatio,v.ticketLossPerDeath,v.cpuPercent,v.ticketRatio,v.friendlyFire,v.spawnTime,v.spawnDelay,v.startDelay,v.timeLimit,v.cooperative,v.versusAI)
DEMO_FIELDS(AiPlayerInput,v.enabled)
template<class A>void input(A& a,AiPlayerInput& v){
    io(a,v);demand((v.enabled>>55)==0,"Invalid replay action mask");for(int i=0;i<55;++i)if(v.enabled&(uint64_t(1)<<i))io(a,v.values[i]);
}
DEMO_FIELDS(SoldierPreviewInput,v.forward,v.strafe,v.mouseX,v.mouseY,v.walk,v.jump,v.crouch,v.prone,v.parachute,v.fire,v.alternateFire,v.recoilX,v.recoilY,v.equipmentActions,v.equipmentAcceleration,v.overrideAirMovement)
DEMO_FIELDS(AircraftInput,v.throttle,v.yaw,v.pitch,v.roll)
template<class A>void io(A& a,VehicleTurretInput& v){fields(a,v.throttle,v.yaw,v.pitch,v.roll,v.lookX,v.lookY,v.fire,v.alternateFire);input(a,v.packet);}
DEMO_FIELDS(RoyaleAsk,v.what,v.which,v.count,v.thing)
template<class A>void io(A& a,JeepLiveInput& v){
    fields(a,v.soldier,v.use,v.freeLook,v.fire,v.altFire,v.reload,v.seat,v.aircraft,v.landSea,v.nextItem,v.previousItem,v.usePressed,v.cancelPilotUse,v.pickup);
    if(a.version>=9)io(a,v.royale);
}
using namespace bf::net;
DEMO_FIELDS(SetLevelEvent,v.levelPath,v.gameStartup,v.timeAllowedOutsideWorld,v.maxNameTagDistance,v.maxNameTagDistanceScope,v.conFileCheckResult,v.team1Tickets,v.team2Tickets,v.minimumPlayers,v.timeLimit,v.gamePlayMode)
DEMO_FIELDS(ServerGameRulesEvent,v.soldierFriendlyFireRatio,v.externalViews,v.allowNoseCam,v.ticketRatioOrRounds,v.timeLimit,v.worldTime,v.crosshairCenterPoint)
DEMO_FIELDS(ServerSpecialGameEvent,v.kind)
DEMO_FIELDS(ServerChatFragment,v.first,v.teamOnly,v.anonymous,v.serverNotice,v.sender,v.totalBytes,v.bytes)
DEMO_FIELDS(ServerRadioMessageEvent,v.message,v.broadcast,v.sender)
DEMO_FIELDS(ServerVoteEvent,v.target,v.votesCast,v.votesAgainst,v.votesNeeded,v.voter,v.seconds,v.status,v.kind)
DEMO_FIELDS(ServerContentEvent,v.gameId,v.modId,v.mapId)
DEMO_FIELDS(ServerNameEvent,v.name)
DEMO_FIELDS(ServerMapEvent,v.addToMapList,v.gamePlayMode,v.mapName,v.modName)
DEMO_FIELDS(ServerResetMapEvent,v.highestNetworkId)
DEMO_FIELDS(ServerWelcomeMessageEvent,v.index,v.message)
DEMO_FIELDS(ServerTimerSyncEvent,v.timeLimit,v.secondWord)
DEMO_FIELDS(ServerHitFromPosEvent,v.sector,v.strength)
DEMO_FIELDS(ServerTriggerObjectSpawnerEvent,v.objectId)
DEMO_FIELDS(ServerControlPointCapturedEvent,v.fields)
DEMO_FIELDS(ServerSimulationEvent,v.active,v.worldTimeSeconds)
DEMO_FIELDS(ServerUpdateRateEvent,v.rate)
template<class A>void io(A& a,ServerGameStatusEvent& v){io(a,v.status);if constexpr(A::read)v.restart.reset();}
DEMO_FIELDS(ServerScoreMessageEvent::Detail,v.otherPlayerId,v.objectTemplateId,v.extra)
DEMO_FIELDS(ServerScoreMessageEvent,v.reason,v.playerId,v.detail)
DEMO_FIELDS(ServerWeaponStatisticsEvent::Entry,v.templateId,v.count)
DEMO_FIELDS(ServerWeaponStatisticsEvent,v.kind,v.lastIndex,v.playerId,v.entries)
DEMO_FIELDS(ServerDatabaseCompleteEvent,v.spawnPointManagerId,v.scoreManagerId)
DEMO_FIELDS(ServerSetTeamEvent,v.team,v.playerId)
DEMO_FIELDS(ServerCreateObjectEvent::Transform,v.position,v.rotation)
DEMO_FIELDS(ServerCreateObjectEvent,v.templateId,v.networkId,v.transform)
DEMO_FIELDS(ServerCreatePlayerEvent,v.team,v.spawnGroup,v.remote,v.playerId,v.networkId,v.defaultVehicleId,v.defaultCameraId,v.kitId,v.isAI,v.name)
DEMO_FIELDS(ServerSetPlayerNameEvent,v.name,v.playerId)
DEMO_FIELDS(ServerSetVehicleEvent,v.playerId,v.vehicleId,v.makeDefault)
DEMO_FIELDS(ServerExitVehicleEvent,v.playerId,v.exitPlayer)
DEMO_FIELDS(ServerTemporaryCameraEvent,v.networkId)
DEMO_FIELDS(ServerHandlePickupEvent,v.playerId,v.itemNetworkId)
DEMO_FIELDS(ServerFlagHolderEvent,v.holding,v.playerId)
DEMO_FIELDS(ServerCreateMultipleObjectsEvent,v.templateId,v.firstNetworkId,v.count)
DEMO_FIELDS(ServerDestroyPlayerEvent,v.playerId)
DEMO_FIELDS(ServerDestroyObjectEvent,v.networkId)
template<class A>void io(A&,ServerChallengeEvent&){throw std::runtime_error("Authentication is outside a match replay");}
template<class A>void io(A&,ServerSessionIdEvent&){throw std::runtime_error("Session identifiers are outside a match replay");}
template<size_t I=0>void selectEvent(StartupEvent& event,unsigned index){
    if constexpr(I<std::variant_size_v<StartupEvent>){if(index==I)event.emplace<I>();else selectEvent<I+1>(event,index);}
    else throw std::runtime_error("Invalid replay event type");
}
template<class A>void io(A& a,StartupEvent& v){uint8_t tag=uint8_t(v.index());io(a,tag);if constexpr(A::read)selectEvent(v,tag);std::visit([&](auto& e){fields(a,e);},v);}
template<class A>void io(A& a,NetworkGhostPayload& v){fields(a,v.bytes,v.bitCount);demand(v.bitCount<=v.bytes.size()*8,"Invalid replay ghost size");}
DEMO_FIELDS(NetworkGhostControl,v.inputSequence,v.feedbackFlag,v.compressionOrigin,v.networkId,v.delta,v.baselineIndex,v.state)
DEMO_FIELDS(NetworkGhostRecord,v.action,v.networkId,v.initial,v.state)
DEMO_FIELDS(NetworkGhostBatch,v.simulationFrame,v.control,v.records,v.bitCount)
DEMO_FIELDS(StartupReceiveResult,v.events,v.ghosts)
DEMO_FIELDS(WeatherStart,v.weather,v.changing,v.seed,v.seconds,v.wet,v.snow,v.sea,v.rise,v.swell,v.clock)
template<class A>void io(A& a,Header& v){
    fields(a,v.mod,v.map,v.playerName,v.settings,v.bots,v.seed,v.remote,v.rules,v.status);
    if(a.version>=3){
        fields(a,v.restartGroup,v.settings.eagleCaptureTheFlag);
        if(a.version>=4)fields(a,v.settings.captureTheFlag,v.settings.scoreLimit,
                              v.settings.soldierSplashRatio,v.settings.vehicleSplashRatio);
        if(a.version>=5)io(a,v.weather);
        if(a.version>=6)io(a,v.settings.royale);
        return;
    }
    // A same-map restart can retain a deployment group before its first tick.
    if constexpr(A::read){if(a.data.p<a.data.bytes.size())v.restartGroup.emplace();}
    if(v.restartGroup)io(a,*v.restartGroup);
}
DEMO_FIELDS(Action,v.kind,v.x,v.y,v.value)
DEMO_FIELDS(PlayerHit,v.inputCount,v.amount,v.place,v.who.player,v.who.weaponKnown,v.who.canTeamKill,v.who.weaponTemplate,v.who.delivery,v.collision)
DEMO_FIELDS(HostedTickTimes,v.aiBudget,v.weaponTime)
DEMO_FIELDS(HostedState,v.alive,v.independentRoot,v.hitpoints,v.position,v.times,v.hits)
template<class A>void io(A& a,Frame& v){
    fields(a,v.seconds,v.focused,v.menu,v.score,v.map,v.actions,v.hosted);
    uint32_t n=uint32_t(v.online.size());io(a,n);demand(n<=1024,"Excessive replay action count");
    if constexpr(A::read){a.allocate(n,sizeof(AiPlayerInput));v.online.resize(n);}
    for(auto& i:v.online)input(a,i);
    fields(a,v.packets,v.serverTime,v.inFramePackets,v.inFrameTime,v.camera,v.fov);
    if constexpr(A::read){if(a.data.p<a.data.bytes.size())fields(a,v.remoteTicks,v.player);}
    else fields(a,v.remoteTicks,v.player);
    demand(v.seconds>=0&&v.seconds<86400&&v.fov>0&&v.fov<3.14f,"Invalid replay timing or camera");
}
#undef DEMO_FIELDS
template<class A,class... T>void fields(A& a,T&... v){(io(a,v),...);}
template<class T>void write(std::ofstream& f,T& value,uint8_t version=2){Sink s;s.version=version;io(s,value);uint32_t n=uint32_t(s.bytes.size());f.write(reinterpret_cast<const char*>(&n),4);f.write(reinterpret_cast<const char*>(s.bytes.data()),n);demand(bool(f),"Unable to write match replay");}
template<class T>bool read(std::ifstream& f,T& value,bool* incompleteTail=nullptr,uint8_t version=2){
    uint32_t n=0;f.read(reinterpret_cast<char*>(&n),sizeof(n));
    if(!f&&f.eof()&&!f.bad()){
        if(f.gcount()==0)return false;
        if(incompleteTail){*incompleteTail=true;return false;}
    }
    demand(f&&n&&n<=maximumRecord,"Invalid match replay record length");
    Bytes bytes(n);f.read(reinterpret_cast<char*>(bytes.data()),n);
    if(!f&&f.eof()&&!f.bad()&&incompleteTail){*incompleteTail=true;return false;}
    demand(bool(f),"Incomplete match replay record");
    Source s{{bytes},version};io(s,value);demand(s.data.p==n,"Unexpected match replay data");return true;
}
constexpr char magic[]="OBF42DEMO";
}
Writer::Writer(const std::filesystem::path& path,Header h):file(path,std::ios::binary){
    demand(bool(file),"Cannot create match replay");file.write(magic,sizeof(magic)-1);
    const bool extended=h.settings.captureTheFlag||h.settings.cooperative||h.settings.soldierSplashRatio!=1||h.settings.vehicleSplashRatio!=1;
    const uint8_t version=h.settings.royale?9:h.weather?5:extended?4:h.settings.eagleCaptureTheFlag?3:2;
    file.put(version);write(file,h,version);file.flush();
}
void Writer::append(Frame& f){write(file,f);}
Reader::Reader(const std::filesystem::path& p):file(p,std::ios::binary){
    char m[sizeof(magic)-1];file.read(m,sizeof(m));demand(file&&std::memcmp(m,magic,sizeof(m))==0,"Unrecognized match replay");
    version=uint8_t(file.get());demand(version>=1&&version<=9,"Unsupported match replay version");
    demand(read(file,header,nullptr,version),"Missing replay header");
    // Since the plane (7), and since knives, cars and the longer zone (8), the same inputs make another match.
    demand(!header.settings.royale||version>=9,"This Battle Royale was recorded by an older version of the app");
    auto validId=[](const std::string& id){return !id.empty()&&id.size()<=255&&id!="."&&id!=".."&&
        id.find_first_of("/\\:")==std::string::npos&&std::all_of(id.begin(),id.end(),[](unsigned char c){return c>=32&&c!=127;});};
    demand(validId(header.mod)&&validId(header.map),"Invalid replay map or mod");
    demand(header.bots<256&&header.settings.players<=256&&(header.settings.team==1||header.settings.team==2),"Invalid match replay settings");
    if(header.weather){
        const auto& w=*header.weather;
        demand(w.weather<=4&&w.seconds>=0&&w.seconds<864000&&w.wet>=0&&w.wet<=1&&w.snow>=0&&w.snow<=1&&w.rise>=0&&w.rise<=10&&w.swell>=0&&w.swell<=5&&w.clock>=0,"Invalid match replay weather");
    }
}
bool Reader::next(Frame& f){
    f=Frame{};if(!read(file,f,&incompleteTail))return false;
    if(version>=2){
        demand(header.remote?f.remoteTicks.has_value()&&!f.player:f.player.has_value()&&!f.remoteTicks,
            "Missing recorded match state");
        if(f.remoteTicks)demand(*f.remoteTicks<=10&&f.online.size()<=*f.remoteTicks,"Invalid recorded network tick count");
        if(f.player){
            demand(f.player->times.size()<=f.hosted.size()+1,"Invalid recorded AI clock count");
            uint32_t previous=0;
            for(const auto& hit:f.player->hits){
                demand(hit.inputCount>=previous&&hit.inputCount<=f.hosted.size(),"Invalid recorded damage order");
                previous=hit.inputCount;
            }
        }
    }
    return true;
}
}
