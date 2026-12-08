// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's timeline of a BattleView recording: Skandia's NDJSON format v5, written by
// bf42plus (a player's view, about 10 samples a second) and by the server recorder (the whole
// battlefield, 30 a second). See features/server-replay-recorder/README.md in sila-skandia/bfstats
// (MIT). Header-only so the tests build with any compiler.
#pragma once
#include "replay_json.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bf::replay {
struct Pose {float x=0,y=0,z=0,qx=0,qy=0,qz=0,qw=1;};
enum class Kind:int {Soldier=0,Ground=1,Air=2,Sea=3};
// health: hit points over the most the object can have, 0..1; -1 when the recording does not say.
// model: index into Recording::modelKeys() (0.22.6), -1 when none.
// hp: the absolute hit points (0.22.7, for the game's damage stages), -1 when unknown.
// entered: a player ever sat in this object, as its driver, crew or soldier (0.22.7); an unentered one is a
// parked vehicle, a ship, an unmanned gun, or something else with hit points (a bridge) that has no model.
// camera (0.22.9): a player's spectator camera (BF1942's MultiPlayerFreeCamera) while they look through it, dead or
// waiting to spawn; drawn as a camera, never as a vehicle, and gone once they spawn.
struct Marker {uint32_t object=0;Pose pose;int team=0;Kind kind=Kind::Ground;int pid=-1;bool occupied=false;float health=-1;int model=-1;float hp=-1;bool entered=false;bool camera=false;};
struct Flag {uint32_t id=0;std::string name;float x=0,y=0,z=0;int team=-1;};
// object: the firing object's net id (the `f` record's id, 0.22.7); w: the weapon template.
struct Shot {double t=0;int pid=-1;float x=0,y=0,z=0,dx=0,dy=0,dz=0;uint32_t object=0;std::string weapon;};
// A player drawn at t: the object they are shown on and their place among its crew (0 first).
struct Rider {int pid=-1;uint32_t object=0;int order=0;};
// A vehicle's moving part at t (0.22.7, the server recorder's `jn` and `j`): a RotationalBundle (turret, gun
// mount, ...) by its template name as recorded, where it sits in its root object's frame (BF metres; placed
// when the recording says) and its rotation relative to the root (BF's quaternion; valid once one is known).
struct PartPose {int32_t id=0;std::string name;float x=0,y=0,z=0;bool placed=false;float qx=0,qy=0,qz=0,qw=1;bool valid=false;};
// A soldier's body at t (0.22.7, `st`, the server recorder's and bf42plus's): its lower and upper animation
// states as the recording numbers them (its `anim` table names them), the aim pitch and torso twist (BFSoldier's
// look pitch and yaw, degrees, the engine's own: the client is sent the same two), the held item (the kit's
// 1-based item index, -1 unknown) and the state bits (0x10 parachute open, 0x20 zoomed, the low four the
// movement directions). t: the record's time; lowerSince, upperSince: when each state began in this body's
// life; born: when the life began. Only valid inside the body's life and from its first record.
struct SoldierState {bool valid=false;int lower=-1,upper=-1,item=-1,bits=0;float pitch=0,twist=0;double t=0,lowerSince=0,upperSince=0,born=0;};

// Scoring (0.22.5), as the game does it (PlayerScoreState::event): points per event come from the
// round's mode script (the engine's PlayerScoreWeights; these are its defaults).
struct ScoreWeights {int death=-1,kill=3,teamKill=-3,flagCapture=20,attack=5,defence=5,objective=5,objectiveTeamKill=-15;};
struct PlayerScore {int pid=-1,team=0;std::string name;int kills=0,deaths=0,captures=0,attacks=0,defences=0,objectives=0,teamKills=0,objectiveTeamKills=0,total=0;};
struct TeamScore {int kills=0,deaths=0,captures=0,attacks=0,defences=0,objectives=0,teamKills=0,objectiveTeamKills=0,total=0,players=0;};
struct Scoreboard {std::vector<PlayerScore> players;std::array<TeamScore,3> teams{};}; // teams[1], teams[2]
enum class LogKind:int {Chat=0,Server=1,Kill=2,TeamKill=3,Capture=4,Objective=5,Radio=6};
struct LogLine {double t=0;LogKind kind=LogKind::Chat;int pid=-1,team=0;std::string text;};
// Effects on the table: an explosion (grenade, mine, charge, shell), a destroyed vehicle, cannon smoke.
enum class EffectKind:int {Explosion=0,BigExplosion=1,Muzzle=2};
struct Effect {double t=0;EffectKind kind=EffectKind::Explosion;float x=0,y=0,z=0,dx=0,dy=0,dz=0;};
struct Header {int version=0;double hz=10;std::string game="bf1942",mod,level,mode;double duration=0;};

namespace detail {
inline std::string lower(std::string_view text){
    std::string out(text);
    for(auto& c:out)c=char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
inline bool containsAny(const std::string& name,std::initializer_list<const char*> words){
    for(const char* w:words)if(name.find(w)!=std::string::npos)return true;
    return false;
}
inline Pose slerp(const Pose& a,const Pose& b,float f){
    Pose p;
    p.x=a.x+(b.x-a.x)*f;p.y=a.y+(b.y-a.y)*f;p.z=a.z+(b.z-a.z)*f;
    float bx=b.qx,by=b.qy,bz=b.qz,bw=b.qw;
    float dot=a.qx*bx+a.qy*by+a.qz*bz+a.qw*bw;
    if(dot<0){dot=-dot;bx=-bx;by=-by;bz=-bz;bw=-bw;} // the shorter way round
    float wa,wb;
    if(dot>0.9995f){wa=1-f;wb=f;}
    else{
        const float angle=std::acos(std::min(dot,1.0f)),s=std::sin(angle);
        wa=std::sin((1-f)*angle)/s;wb=std::sin(f*angle)/s;
    }
    p.qx=a.qx*wa+bx*wb;p.qy=a.qy*wa+by*wb;p.qz=a.qz*wa+bz*wb;p.qw=a.qw*wa+bw*wb;
    const float n=std::sqrt(p.qx*p.qx+p.qy*p.qy+p.qz*p.qz+p.qw*p.qw);
    if(n>0){p.qx/=n;p.qy/=n;p.qz/=n;p.qw/=n;}else{p.qx=p.qy=p.qz=0;p.qw=1;}
    return p;
}
inline bool finiteNumbers(const JsonValue& array,size_t count){
    if(array.type!=JsonValue::Type::Array||array.items.size()<count)return false;
    for(size_t k=0;k<count;++k)if(!array.items[k].isNumber()||!std::isfinite(array.items[k].number))return false;
    return true;
}
}

// What a template is drawn as. A soldier is recognised by name, or by evidence from the recording
// (BFV's are USArmyA2, VietcongB2 ...): a player's own body that was never entered as a vehicle,
// or an object with soldier animation records.
inline Kind kindForTemplate(std::string_view tmpl,bool soldierEvidence){
    const auto name=detail::lower(tmpl);
    if(soldierEvidence||name.find("soldier")!=std::string::npos)return Kind::Soldier;
    if(detail::containsAny(name,{"bf109","spitfire","mustang","p51","zero","corsair","stuka","b17","ju88","il2","yak",
        "lancaster","mosquito","mitchell","b25","aichi","kate","betty","sbd","dauntless","avenger","me262","ho229","fw190",
        "a6m","plane","heli","uh1","mig"}))return Kind::Air;
    if(detail::containsAny(name,{"carrier","destroyer","sub","uboat","lcvp","higgins","boat","ship","yamato","battleship",
        "landing","ptboat","bismarck","prinz"}))return Kind::Sea;
    return Kind::Ground;
}

namespace detail {
inline bool explosiveName(const std::string& lowerName){
    return containsAny(lowerName,{"grenade","mine","exppack","dynamite","satchel","charge","tnt","shell","bomb","rocket","mortar",
        "artiller","torpedo","bazooka","panzerschreck","piat","cannon","flak","howitzer"});
}
inline bool muzzleName(const std::string& lowerName){
    if(containsAny(lowerName,{"coaxial","mg"}))return false;
    return containsAny(lowerName,{"gunbarrel","cannon","flak","artiller","mortar","howitzer","bazooka","panzerschreck","piat","rocket"});
}
// Objects that are not parked vehicles even with hit points (a kit is known by its pickup instead).
inline bool neverVehicleName(const std::string& lowerName){
    return containsAny(lowerName,{"projectile","camera","flag","controlpoint","spawnpoint","parachute"});
}
// A player's own camera (0.22.9): BF1942's MultiPlayerFreeCamera and the like, not a gun "WithCamera" (Yamato's turrets).
inline bool cameraName(const std::string& lowerName){
    return lowerName.find("camera")!=std::string::npos&&lowerName.find("withcamera")==std::string::npos;
}
}

class Recording {
    struct Life {
        uint32_t id=0;std::string tmpl;double open=0,close=std::numeric_limits<double>::infinity();
        std::vector<double> times;std::vector<Pose> poses;
        // onFoot: some player's row had vehicle == root. A driver's row looks the same, so a vehicle is
        // known by being entered (enterVehicle) or by holding another seat (vehicle != root).
        bool onFoot=false,vehicle=false,animated=false;
        // 0.22.7, more evidence: driven, a player left their body for it and came back to that body (a single
        // seat: fighters, guns); parts, it has moving parts or an engine (jn, j, g); kitted, a player on foot
        // in it picked a kit up; seat, it was a seat of the root seatOf. classify() decides soldier and drawn
        // (a vehicle on the table, crewed or not) from all of it once the recording is read.
        bool driven=false,parts=false,kitted=false,seat=false,soldier=false,drawn=false;
        // camera (0.22.9): a player's spectator camera, by its name or as a createPlayer's camNetId. A player sits in
        // it while dead or waiting to spawn (their row names it as both vehicle and root), which made it look like a
        // body or a vehicle someone used: a box that stayed in the air where the death view left it.
        bool camera=false;
        uint32_t seatOf=0;
        float maxHp=0;std::vector<std::pair<double,float>> hp; // hit points over time
        bool entered() const {return vehicle||driven||onFoot;}
    };
    // A moving part of a root (`jn` names it on first sight, `j` turns it on change), and an engine (`g`).
    struct PartTrack {uint32_t root=0;int32_t id=0;std::string name;float x=0,y=0,z=0;bool placed=false;double since=0;
                      std::vector<float> times;std::vector<std::array<float,4>> rotations;
                      size_t life=std::numeric_limits<size_t>::max();}; // its root's life (classify)
    struct EngineTrack {int32_t id=-1;double since=0;std::vector<std::pair<float,float>> revs;}; // (t, revs)
    struct Seat {double t=0;bool present=true;int team=0;uint32_t vehicle=0,root=0;};
    struct FlagTrack {uint32_t id=0;std::string name;float x=0,y=0,z=0;double since=0;std::vector<std::pair<double,int>> teams;};
    Header header_;
    std::vector<Life> lives_;
    std::map<uint32_t,std::vector<size_t>> livesById_; // in opening order
    std::map<int,std::vector<Seat>> seats_;            // by pid, in time order
    std::map<int,std::string> names_;
    std::vector<FlagTrack> flags_;
    std::vector<std::pair<double,std::pair<int,int>>> tickets_;
    std::vector<Shot> shots_;
    size_t skipped_=0;
    struct ScoreEvent {double t=0;int kind=0,pid=-1,victim=-1;std::string weapon;bool counts=true;};
    struct RadioEvent {double t=0;int pid=-1,msg=0;bool global=true;std::string text;};
    std::vector<ScoreEvent> scores_;
    std::vector<LogLine> chats_;
    std::vector<RadioEvent> radios_;
    std::vector<Effect> effects_;
    std::map<int,std::vector<std::pair<double,int>>> teamChanges_; // setTeam and createPlayer, in time order
    std::map<int,std::vector<std::pair<double,std::string>>> nameChanges_; // createPlayer: a freed pid can be someone new
    std::map<int,std::vector<std::pair<double,bool>>> presence_;  // joined (createPlayer) and left (destroyPlayer)
    std::vector<std::pair<double,uint32_t>> cameras_;              // createPlayer's camNetId: a player's spectator camera
    std::map<int,std::vector<std::pair<double,std::string>>> kits_; // pickupKit: the kit object's template
    std::vector<std::string> modelKeys_;
    std::map<std::string,int> modelIndex_;
    struct Flight {std::string tmpl;bool placed=false;float x=0,y=0,z=0;};
    std::map<uint32_t,Flight> flights_; // the server recorder's projectiles (pn/pj/pd)
    int status_=1;
    std::vector<PartTrack> partTracks_;
    std::map<std::pair<uint32_t,int32_t>,size_t> partIndex_; // (root, part id)
    std::map<uint32_t,std::vector<size_t>> partsByRoot_;
    std::map<uint32_t,std::vector<EngineTrack>> engines_;     // by root
    std::set<std::string> kitTemplates_;                      // lower case, from pickupKit
    bool stances_=false;                                      // st records: every soldier has them
    // Soldiers' bodies (0.22.7): each `st` entry by soldier id in time order, with when its states began in
    // that body's life (finishBodies); and the `anim` table, the state names by the recording's numbers.
    struct BodySample {double t=0;int lower=-1,upper=-1,item=-1,bits=0;float pitch=0,twist=0;double lowerSince=0,upperSince=0;};
    std::map<uint32_t,std::vector<BodySample>> bodies_;
    std::vector<std::string> animNames_;

    PartTrack& partTrack(uint32_t root,int32_t id,double t){
        const auto key=std::make_pair(root,id);
        if(auto found=partIndex_.find(key);found!=partIndex_.end())return partTracks_[found->second];
        PartTrack track;track.root=root;track.id=id;track.since=t;
        partTracks_.push_back(std::move(track));
        partIndex_.emplace(key,partTracks_.size()-1);partsByRoot_[root].push_back(partTracks_.size()-1);
        return partTracks_.back();
    }
    // The life of root a part seen first at `since` belongs to: the one open then, else one opening within the
    // next second (a part's first sight may come before its root's `o`; Skandia's viewer allows a second).
    size_t partLife(uint32_t root,double since) const {
        if(const size_t open=lifeIndexAt(root,since);open<lives_.size())return open;
        auto found=livesById_.find(root);
        if(found==livesById_.end())return lives_.size();
        for(const size_t index:found->second)if(lives_[index].open>=since&&lives_[index].open-1<=since)return index;
        return lives_.size();
    }

    size_t* openLife(uint32_t id){
        auto found=livesById_.find(id);
        if(found==livesById_.end()||found->second.empty())return nullptr;
        size_t& last=found->second.back();
        return std::isinf(lives_[last].close)?&last:nullptr;
    }
    size_t startLife(uint32_t id,double t,std::string tmpl){
        if(auto* open=openLife(id))lives_[*open].close=t;
        Life life;life.id=id;life.open=t;life.tmpl=std::move(tmpl);
        lives_.push_back(std::move(life));
        livesById_[id].push_back(lives_.size()-1);
        return lives_.size()-1;
    }
    // The life of `id` that holds `t`, if any (its index; lives_.size() when none).
    size_t lifeIndexAt(uint32_t id,double t) const {
        auto found=livesById_.find(id);
        if(found==livesById_.end())return lives_.size();
        for(auto it=found->second.rbegin();it!=found->second.rend();++it){
            const Life& life=lives_[*it];
            if(t>=life.open&&t<life.close)return *it;
            if(t>=life.open)return lives_.size();
        }
        return lives_.size();
    }
    const Life* lifeAt(uint32_t id,double t) const {
        const size_t index=lifeIndexAt(id,t);
        return index<lives_.size()?&lives_[index]:nullptr;
    }
    bool poseAt(const Life& life,double t,Pose& out) const {
        if(life.times.empty()||t<life.times.front())return false;
        const auto after=std::upper_bound(life.times.begin(),life.times.end(),t);
        if(after==life.times.end()){out=life.poses.back();return true;}
        const size_t b=size_t(after-life.times.begin()),a=b-1;
        const double period=1.0/header_.hz,start=life.times[a],end=life.times[b];
        double f;
        if(end-start>2.5*period){ // written only on change: it stood still until the last period
            if(t<end-period){out=life.poses[a];return true;}
            f=(t-(end-period))/period;
        }else f=(t-start)/(end-start);
        out=detail::slerp(life.poses[a],life.poses[b],float(std::clamp(f,0.0,1.0)));
        return true;
    }
    void read(const JsonValue& r){
        const std::string k=r.str("k");
        const double t=r.num("t");
        if(k!="h")header_.duration=std::max(header_.duration,t);
        if(k=="h"){
            header_.version=int(r.num("v"));
            const double hz=r.num("hz",10);header_.hz=hz>0?hz:10;
            if(auto game=r.str("game");!game.empty())header_.game=game;
            if(auto mod=r.str("mod");!mod.empty())header_.mod=mod;
        }else if(k=="e")readEvent(r,t);
        else if(k=="o"){
            if(const auto* id=r.get("id");id&&id->isNumber()){
                const size_t index=startLife(uint32_t(id->number),t,r.str("tmpl"));
                lives_[index].maxHp=float(r.num("maxhp",0));
            }
        }else if(k=="s"){
            const auto* list=r.get("o");if(!list||list->type!=JsonValue::Type::Array)return;
            for(const auto& entry:list->items){
                if(!detail::finiteNumbers(entry,8))continue;
                const auto& v=entry.items;const uint32_t id=uint32_t(v[0].number);
                size_t* open=openLife(id);
                const size_t index=open?*open:startLife(id,t,"");
                Life& life=lives_[index];
                const Pose p{float(v[1].number),float(v[2].number),float(v[3].number),float(v[4].number),float(v[5].number),float(v[6].number),float(v[7].number)};
                if(!life.times.empty()&&t<=life.times.back()){life.poses.back()=p;continue;}
                life.times.push_back(t);life.poses.push_back(p);
            }
        }else if(k=="d"){
            if(const auto* id=r.get("id");id&&id->isNumber())if(auto* open=openLife(uint32_t(id->number))){
                Life& life=lives_[*open];life.close=t;
                // A networked grenade, mine or charge is gone: it went off where it last was.
                const auto name=detail::lower(life.tmpl);
                if(!life.poses.empty()&&name.find("projectile")!=std::string::npos&&detail::explosiveName(name)){
                    const Pose& p=life.poses.back();
                    effects_.push_back({t,EffectKind::Explosion,p.x,p.y,p.z});
                }
            }
        }else if(k=="a"){
            const auto* list=r.get("a");if(!list||list->type!=JsonValue::Type::Array)return;
            for(const auto& entry:list->items){
                if(!detail::finiteNumbers(entry,2)||entry.items[0].number<0)continue;
                if(auto* open=openLife(uint32_t(entry.items[0].number)))lives_[*open].hp.push_back({t,float(entry.items[1].number)});
            }
        }else if(k=="pn"){
            const auto* list=r.get("o");if(!list||list->type!=JsonValue::Type::Array)return;
            for(const auto& entry:list->items)
                if(entry.items.size()>=2&&entry.items[0].isNumber()&&entry.items[1].type==JsonValue::Type::String)
                    flights_[uint32_t(entry.items[0].number)].tmpl=entry.items[1].text;
        }else if(k=="pj"){
            const auto* list=r.get("o");if(!list||list->type!=JsonValue::Type::Array)return;
            for(const auto& entry:list->items){
                if(!detail::finiteNumbers(entry,4))continue;
                auto& f=flights_[uint32_t(entry.items[0].number)];
                f.placed=true;f.x=float(entry.items[1].number);f.y=float(entry.items[2].number);f.z=float(entry.items[3].number);
            }
        }else if(k=="pd"){
            const auto* list=r.get("o");if(!list||list->type!=JsonValue::Type::Array)return;
            for(const auto& entry:list->items){
                if(!entry.isNumber())continue;
                auto found=flights_.find(uint32_t(entry.number));if(found==flights_.end())continue;
                if(found->second.placed&&detail::explosiveName(detail::lower(found->second.tmpl)))
                    effects_.push_back({t,EffectKind::Explosion,found->second.x,found->second.y,found->second.z});
                flights_.erase(found);
            }
        }else if(k=="chat"){
            LogLine line;line.t=t;line.pid=int(r.num("pid",-1));line.team=int(r.num("team",0));line.text=r.str("text");
            line.kind=line.pid<0?LogKind::Server:LogKind::Chat;
            if(!line.text.empty())chats_.push_back(std::move(line));
        }else if(k=="p"){
            const auto* list=r.get("p");if(!list||list->type!=JsonValue::Type::Array)return;
            for(const auto& entry:list->items){
                if(!detail::finiteNumbers(entry,3))continue;
                const auto& v=entry.items;
                Seat seat;seat.t=t;seat.team=int(v[1].number);seat.vehicle=uint32_t(v[2].number);
                seat.root=entry.items.size()>=4&&v[3].isNumber()&&v[3].number>=0?uint32_t(v[3].number):seat.vehicle;
                seats_[int(v[0].number)].push_back(seat);
                if(seat.vehicle==seat.root){if(auto* open=openLife(seat.vehicle))lives_[*open].onFoot=true;}
                else{
                    if(auto* open=openLife(seat.root))lives_[*open].vehicle=true;
                    if(auto* open=openLife(seat.vehicle)){lives_[*open].seat=true;lives_[*open].seatOf=seat.root;}
                }
            }
        }else if(k=="jn"||k=="j"){ // moving parts (0.22.7): [[root, part, "template", x, y, z]], [[root, part, qx, qy, qz, qw]]
            if(header_.version==4)return; // a v4 recorder keyed every part 0: they cannot be told apart
            const auto* list=r.get("o");if(!list||list->type!=JsonValue::Type::Array)return;
            for(const auto& entry:list->items){
                if(!detail::finiteNumbers(entry,2)||entry.items[0].number<0||entry.items[0].number>=4294967296.0)continue;
                const auto& v=entry.items;
                const uint32_t root=uint32_t(v[0].number);const int32_t id=int32_t(v[1].number);
                if(k=="jn"){
                    if(v.size()<3||v[2].type!=JsonValue::Type::String)continue;
                    auto& track=partTrack(root,id,t);
                    track.name=v[2].text;track.since=std::min(track.since,t);
                    if(v.size()>=6&&v[3].isNumber()&&v[4].isNumber()&&v[5].isNumber()&&
                       std::isfinite(v[3].number)&&std::isfinite(v[4].number)&&std::isfinite(v[5].number)){
                        track.placed=true;track.x=float(v[3].number);track.y=float(v[4].number);track.z=float(v[5].number);
                    }
                    continue;
                }
                if(!detail::finiteNumbers(entry,6))continue;
                std::array<float,4> q{float(v[2].number),float(v[3].number),float(v[4].number),float(v[5].number)};
                const float n=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);
                if(!(n>1e-6f)||!std::isfinite(n))continue;
                for(auto& c:q)c/=n;
                auto& track=partTrack(root,id,t);
                if(!track.times.empty()&&float(t)<=track.times.back()){track.rotations.back()=q;continue;}
                track.times.push_back(float(t));track.rotations.push_back(q);
            }
        }else if(k=="g"){ // an engine (0.22.7): [[root, revs, throttle, flags, gear, part]]
            const auto* list=r.get("o");if(!list||list->type!=JsonValue::Type::Array)return;
            for(const auto& entry:list->items){
                if(!detail::finiteNumbers(entry,2)||entry.items[0].number<0||entry.items[0].number>=4294967296.0)continue;
                const auto& v=entry.items;
                const int32_t id=v.size()>=6&&v[5].isNumber()&&std::isfinite(v[5].number)?int32_t(v[5].number):-1;
                auto& tracks=engines_[uint32_t(v[0].number)];
                auto found=std::find_if(tracks.begin(),tracks.end(),[&](const EngineTrack& e){return e.id==id;});
                if(found==tracks.end()){EngineTrack e;e.id=id;e.since=t;tracks.push_back(e);found=tracks.end()-1;}
                if(!found->revs.empty()&&float(t)<=found->revs.back().first)found->revs.back().second=float(v[1].number);
                else found->revs.push_back({float(t),float(v[1].number)});
            }
        }else if(k=="st"){ // soldier animation states: [[id, lower, upper, pitch, twist, item, bits], ...]
            stances_=true;
            for(const auto& field:r.fields){
                if(field.second.type!=JsonValue::Type::Array)continue;
                for(const auto& entry:field.second.items){
                    if(entry.items.empty()||!entry.items[0].isNumber()||!(entry.items[0].number>=0&&entry.items[0].number<4294967296.0))continue;
                    const uint32_t id=uint32_t(entry.items[0].number);
                    if(auto* open=openLife(id))lives_[*open].animated=true;
                    if(!detail::finiteNumbers(entry,3))continue;
                    // A value that is not a number is left as the engine starts it: a level aim, no item, no bits.
                    const auto& v=entry.items;
                    auto number=[&](size_t i,double fallback){return i<v.size()&&v[i].isNumber()&&std::isfinite(v[i].number)?v[i].number:fallback;};
                    auto whole=[](double x,int fallback){return x>=-2147483648.0&&x<2147483648.0?int(x):fallback;};
                    BodySample s;s.t=t;s.lower=whole(v[1].number,-1);s.upper=whole(v[2].number,-1);
                    s.pitch=float(number(3,0));s.twist=float(number(4,0));s.item=whole(number(5,-1),-1);s.bits=whole(number(6,0),0);
                    auto& list=bodies_[id];
                    if(!list.empty()&&t<=list.back().t){list.back()=s;continue;}
                    list.push_back(s);
                }
            }
        }else if(k=="anim"){ // the animation state table, once a file: [[index, name, flags, ...], ...]
            const auto* list=r.get("states");if(!list||list->type!=JsonValue::Type::Array)return;
            for(const auto& entry:list->items){
                if(entry.items.size()<2||!entry.items[0].isNumber()||entry.items[1].type!=JsonValue::Type::String)continue;
                const double index=entry.items[0].number;
                if(!(index>=0&&index<double(1<<20)))continue;
                if(animNames_.size()<=size_t(index))animNames_.resize(size_t(index)+1);
                animNames_[size_t(index)]=entry.items[1].text;
            }
        }else if(k=="cp"){
            const uint32_t id=uint32_t(r.num("id"));
            const int team=int(r.num("team",-1));
            const auto* pos=r.get("pos");
            if(detail::finiteNumbers(pos?*pos:JsonValue{},3)){
                FlagTrack flag;flag.id=id;flag.name=r.str("name");flag.since=t;
                flag.x=float(pos->items[0].number);flag.y=float(pos->items[1].number);flag.z=float(pos->items[2].number);
                flag.teams.push_back({t,team});
                flags_.push_back(std::move(flag));
            }else for(auto& flag:flags_)if(flag.id==id)flag.teams.push_back({t,team});
        }else if(k=="tk"){
            const auto* v=r.get("v");
            if(v&&detail::finiteNumbers(*v,2))tickets_.push_back({t,{int(v->items[0].number),int(v->items[1].number)}});
        }else if(k=="f"){
            const auto* p=r.get("p");const auto* d=r.get("d");
            if(!p||!d||!detail::finiteNumbers(*p,3)||!detail::finiteNumbers(*d,3))return;
            Shot shot;shot.t=t;shot.pid=int(r.num("pid",-1));
            const double firer=r.num("id",-1);if(firer>=0&&firer<4294967296.0)shot.object=uint32_t(firer);
            shot.weapon=r.str("w");
            shot.x=float(p->items[0].number);shot.y=float(p->items[1].number);shot.z=float(p->items[2].number);
            shot.dx=float(d->items[0].number);shot.dy=float(d->items[1].number);shot.dz=float(d->items[2].number);
            shots_.push_back(shot);
            if(detail::muzzleName(detail::lower(r.str("w"))))effects_.push_back({t,EffectKind::Muzzle,shot.x,shot.y,shot.z,shot.dx,shot.dy,shot.dz});
        }
    }
    void readEvent(const JsonValue& r,double t){
        const std::string e=r.str("e");
        if(e=="setLevel"){
            const std::string path=r.str("level");
            std::vector<std::string> parts;std::string part;
            for(char c:path){if(c=='/'||c=='\\'){if(!part.empty())parts.push_back(part);part.clear();}else part+=c;}
            if(!part.empty())parts.push_back(part);
            if(!parts.empty())header_.level=detail::lower(parts.back());
            if(header_.mod.empty()&&parts.size()>=2)header_.mod=parts.front();
            header_.mode=r.str("mode");
        }else if(e=="serverInfo"){
            if(auto mod=r.str("mod");!mod.empty())header_.mod=mod;
        }else if(e=="createPlayer"){
            const int pid=int(r.num("pid",-1));names_[pid]=r.str("name");
            teamChanges_[pid].push_back({t,int(r.num("team",0))});
            nameChanges_[pid].push_back({t,r.str("name")});
            presence_[pid].push_back({t,true});
            if(const double camera=r.num("camNetId",-1);camera>0&&camera<4294967296.0)cameras_.push_back({t,uint32_t(camera)});
        }else if(e=="setTeam"){
            teamChanges_[int(r.num("pid",-1))].push_back({t,int(r.num("team",0))});
        }else if(e=="gameStatus"){
            status_=int(r.num("status",1));
        }else if(e=="score"){
            ScoreEvent score;score.t=t;score.kind=int(r.num("kind",-1));score.pid=int(r.num("pid",-1));score.victim=int(r.num("victim",-1));
            score.weapon=r.str("weaponName");score.counts=status_!=2&&status_!=5; // not after the round is over
            scores_.push_back(std::move(score));
        }else if(e=="radio"){
            RadioEvent radio;radio.t=t;radio.pid=int(r.num("pid",-1));radio.msg=int(r.num("msg",0));radio.global=r.num("global",1)!=0;
            radios_.push_back(radio);
        }else if(e=="pickupKit"){
            const double id=r.num("netId",-1);
            if(id>=0&&id<4294967296.0)if(auto* open=openLife(uint32_t(id)))
                if(!lives_[*open].tmpl.empty()){
                    kits_[int(r.num("pid",-1))].push_back({t,lives_[*open].tmpl});
                    kitTemplates_.insert(detail::lower(lives_[*open].tmpl));
                }
        }else if(e=="enterVehicle"){
            const double id=r.num("netId",-1);
            if(id>=0&&id<4294967296.0)if(auto* open=openLife(uint32_t(id)))lives_[*open].vehicle=true;
        }else if(e=="destroyPlayer"){
            const int pid=int(r.num("pid",-1));
            auto& list=seats_[pid];Seat gone;gone.t=t;gone.present=false;list.push_back(gone);
            presence_[pid].push_back({t,false});
        }
    }
    // Soldier or vehicle (0.22.7). A driver's row looks like a soldier's (vehicle == root), so a lone pilot
    // or gunner who never sent enterVehicle looked like a man on foot. The evidence, strongest first: soldier
    // animation records; being entered, crewed, driven (left the body for it and came back) or having moving
    // parts; the name; a kit picked up in it; what other objects of its template were; and in a server
    // recording, which gives every soldier st records, having none.
    bool decideSoldier(const Life& life,const std::set<std::string>& soldierTemplates,const std::set<std::string>& vehicleTemplates) const {
        if(life.camera)return false;
        if(life.animated)return true;
        if(life.vehicle||life.driven||life.parts)return false;
        const auto name=detail::lower(life.tmpl);
        if(name.empty())return life.onFoot;
        const Kind byName=kindForTemplate(name,false);
        if(byName==Kind::Soldier)return true;
        if(byName!=Kind::Ground)return false; // a known plane or ship
        if(life.kitted||soldierTemplates.count(name))return true;
        if(vehicleTemplates.count(name))return false;
        if(stances_)return false;
        return life.onFoot;
    }
    void classify(){
        // Spectator cameras first (0.22.9): nothing below may take one for a body or a vehicle.
        for(auto& life:lives_)if(detail::cameraName(detail::lower(life.tmpl)))life.camera=true;
        for(const auto& [when,id]:cameras_)if(const size_t life=lifeIndexAt(id,when);life<lives_.size())lives_[life].camera=true;
        // A player who goes from their body X to another object Y and back to the same X was in a vehicle.
        for(const auto& [pid,list]:seats_){
            (void)pid;
            std::vector<size_t> visits; // the lives each player's on-foot rows name, repeats merged
            for(const auto& s:list){
                if(!s.present){visits.clear();continue;}
                if(s.vehicle!=s.root)continue;
                const size_t life=lifeIndexAt(s.root,s.t);
                if(life>=lives_.size())continue;
                if(visits.empty()||visits.back()!=life)visits.push_back(life);
            }
            for(size_t i=1;i+1<visits.size();++i)if(visits[i-1]==visits[i+1])lives_[visits[i]].driven=true;
        }
        for(auto& track:partTracks_){
            track.life=partLife(track.root,track.since);
            if(track.life<lives_.size())lives_[track.life].parts=true;
        }
        for(const auto& [root,tracks]:engines_)for(const auto& e:tracks)
            if(const size_t life=partLife(root,e.since);life<lives_.size())lives_[life].parts=true;
        // A kit picked up while on foot in an object: a soldier.
        for(const auto& [pid,list]:kits_){
            auto found=seats_.find(pid);if(found==seats_.end())continue;
            for(const auto& [when,kit]:list){
                (void)kit;
                const Seat* seat=nullptr;
                for(const auto& s:found->second){if(s.t>when)break;seat=&s;}
                if(!seat||!seat->present||seat->vehicle!=seat->root)continue;
                if(const size_t life=lifeIndexAt(seat->root,when);life<lives_.size())lives_[life].kitted=true;
            }
        }
        std::set<std::string> soldierTemplates,vehicleTemplates;
        for(const auto& life:lives_){
            const auto name=detail::lower(life.tmpl);if(name.empty())continue;
            if(life.animated||life.kitted)soldierTemplates.insert(name);
            if(life.vehicle||life.driven||life.parts)vehicleTemplates.insert(name);
        }
        std::set<std::string> soldiers;
        for(auto& life:lives_){
            life.soldier=decideSoldier(life,soldierTemplates,vehicleTemplates);
            if(life.soldier&&!life.tmpl.empty())soldiers.insert(detail::lower(life.tmpl));
        }
        // On the table as a vehicle: one somebody used, or an unentered object with hit points that is not a
        // soldier, kit, projectile, camera or flag (parked vehicles, ships, unmanned guns; also bridges and
        // other things with hit points, which have no model and are left off by the table).
        for(auto& life:lives_){
            const auto name=detail::lower(life.tmpl);
            const bool used=life.vehicle||life.driven||life.parts||(life.onFoot&&!name.empty());
            const bool parked=life.maxHp>0&&!name.empty()&&!soldiers.count(name)&&!kitTemplates_.count(name)&&!detail::neverVehicleName(name);
            life.drawn=!life.soldier&&!life.camera&&(used||parked); // a camera shows only while its player is in it
        }
    }
    // When each body record's lower and upper states began: the earliest record of its run of the same state
    // in the same life (a reused id is a new body; its first record starts every state).
    void finishBodies(){
        for(auto& [id,list]:bodies_){
            std::stable_sort(list.begin(),list.end(),[](const BodySample& a,const BodySample& b){return a.t<b.t;});
            size_t previousLife=lives_.size();
            for(size_t i=0;i<list.size();++i){
                auto& s=list[i];
                const size_t life=lifeIndexAt(id,s.t);
                const bool fresh=i==0||life!=previousLife;
                s.lowerSince=!fresh&&list[i-1].lower==s.lower?list[i-1].lowerSince:s.t;
                s.upperSince=!fresh&&list[i-1].upper==s.upper?list[i-1].upperSince:s.t;
                previousLife=life;
            }
        }
    }
    static Kind kindOf(const Life& life){
        if(life.soldier)return Kind::Soldier;
        const Kind kind=kindForTemplate(life.tmpl,false);
        return kind==Kind::Soldier?Kind::Ground:kind;
    }
    bool rotationAt(const PartTrack& track,double t,std::array<float,4>& q) const {
        if(track.times.empty()||t<double(track.times.front()))return false;
        const auto after=std::upper_bound(track.times.begin(),track.times.end(),t,[](double v,float s){return v<double(s);});
        if(after==track.times.end()){q=track.rotations.back();return true;}
        const size_t b=size_t(after-track.times.begin()),a=b-1;
        const double period=1.0/header_.hz,start=track.times[a],end=track.times[b];
        double f;
        if(end-start>2.5*period){ // written on change only: it held still until the last period
            if(t<end-period){q=track.rotations[a];return true;}
            f=(t-(end-period))/period;
        }else f=(t-start)/(end-start);
        Pose pa,pb;
        pa.qx=track.rotations[a][0];pa.qy=track.rotations[a][1];pa.qz=track.rotations[a][2];pa.qw=track.rotations[a][3];
        pb.qx=track.rotations[b][0];pb.qy=track.rotations[b][1];pb.qz=track.rotations[b][2];pb.qw=track.rotations[b][3];
        const Pose p=detail::slerp(pa,pb,float(std::clamp(f,0.0,1.0)));
        q={p.qx,p.qy,p.qz,p.qw};
        return true;
    }
public:
    static Recording parse(std::string_view ndjson){
        Recording rec;
        size_t start=0;
        while(start<ndjson.size()){
            size_t end=ndjson.find('\n',start);if(end==std::string_view::npos)end=ndjson.size();
            auto line=ndjson.substr(start,end-start);start=end+1;
            while(!line.empty()&&(line.back()=='\r'||line.back()==' '))line.remove_suffix(1);
            if(line.empty())continue;
            JsonValue record;
            if(!parseJson(line,record)||record.type!=JsonValue::Type::Object){++rec.skipped_;continue;}
            rec.read(record);
        }
        for(auto& entry:rec.seats_)std::stable_sort(entry.second.begin(),entry.second.end(),[](const Seat& a,const Seat& b){return a.t<b.t;});
        std::stable_sort(rec.shots_.begin(),rec.shots_.end(),[](const Shot& a,const Shot& b){return a.t<b.t;});
        rec.classify();
        rec.finishBodies();
        // A vehicle whose hit points reach zero blows up where it is.
        for(const auto& life:rec.lives_){
            if(!life.drawn)continue;
            float before=-1; // unknown until the first sample: a wreck first seen at 0 does not blow up
            for(const auto& [when,hp]:life.hp){
                Pose pose;
                if(before>0&&hp<=0&&rec.poseAt(life,when,pose))rec.effects_.push_back({when,EffectKind::BigExplosion,pose.x,pose.y,pose.z});
                before=hp;
            }
        }
        std::stable_sort(rec.effects_.begin(),rec.effects_.end(),[](const Effect& a,const Effect& b){return a.t<b.t;});
        rec.listModels();
        return rec;
    }
    const Header& header() const {return header_;}
    size_t skippedLines() const {return skipped_;}
    std::string playerName(int pid) const {auto found=names_.find(pid);return found==names_.end()?std::string():found->second;}

    static float hpAt(const Life& life,double t){
        float hp=-1;
        for(const auto& [when,value]:life.hp){if(when>t)break;hp=value;}
        return hp;
    }
    static float healthAt(const Life& life,double t){
        if(life.maxHp<=0)return -1;
        float hp=-1;
        for(const auto& [when,value]:life.hp){if(when>t)break;hp=value;}
        return hp<0?-1:std::clamp(hp/life.maxHp,0.0f,1.0f);
    }
    // The latest of a time-ordered list at or before t (binary search: the scoreboard asks this a lot).
    template<class T> static const std::pair<double,T>* latestAt(const std::vector<std::pair<double,T>>& list,double t){
        auto after=std::upper_bound(list.begin(),list.end(),t,[](double v,const std::pair<double,T>& e){return v<e.first;});
        return after==list.begin()?nullptr:&*(after-1);
    }
    int teamAt(int pid,double t) const {
        int team=0;double latest=-1;
        if(auto found=teamChanges_.find(pid);found!=teamChanges_.end())
            if(const auto* change=latestAt(found->second,t)){latest=change->first;team=change->second;}
        if(auto found=seats_.find(pid);found!=seats_.end()){
            const auto& list=found->second;
            auto after=std::upper_bound(list.begin(),list.end(),t,[](double v,const Seat& s){return v<s.t;});
            while(after!=list.begin()){
                --after;
                if(!after->present)continue;
                if(after->t>=latest)team=after->team;
                break;
            }
        }
        return team;
    }
    // Who had this pid at t (a freed pid can be given to someone new); the first name before any.
    std::string nameAt(int pid,double t) const {
        auto found=nameChanges_.find(pid);
        if(found==nameChanges_.end()||found->second.empty())return playerName(pid);
        const auto* change=latestAt(found->second,t);
        return change?change->second:found->second.front().second;
    }
    bool presentAt(int pid,double t) const {
        auto found=presence_.find(pid);
        if(found==presence_.end())return true;
        const auto* change=latestAt(found->second,t);
        return change?change->second:false;
    }
    // When the player holding this pid at t joined: their own counters start there.
    double joinedAt(int pid,double t) const {
        auto found=presence_.find(pid);if(found==presence_.end())return -1;
        double since=-1;
        for(const auto& [when,joined]:found->second){if(when>t)break;if(joined)since=when;}
        return since;
    }
    std::string nameOr(int pid,double t,const char* fallback) const {auto n=nameAt(pid,t);return n.empty()?std::string(fallback):n;}
    // The models a recording needs: every object drawn as a vehicle (0.22.7: parked ones too), and every
    // soldier template with each kit it carried (and without one).
    static std::string vehicleKey(const std::string& tmpl){return "vehicle:"+detail::lower(tmpl);}
    static std::string soldierKey(const std::string& tmpl,const std::string& kit){return "soldier:"+detail::lower(tmpl)+":"+detail::lower(kit);}
    void addModelKey(const std::string& key){
        if(modelIndex_.emplace(key,int(modelKeys_.size())).second)modelKeys_.push_back(key);
    }
    void listModels(){
        for(const auto& life:lives_){
            if(life.tmpl.empty())continue;
            if(life.drawn)addModelKey(vehicleKey(life.tmpl));
            else if(life.soldier)addModelKey(soldierKey(life.tmpl,""));
        }
        // Every soldier body a player uses, with every kit that player picks up: a kit is often picked up
        // before the new body's first sample, so pairing by time would miss it.
        for(const auto& [pid,list]:kits_){
            auto found=seats_.find(pid);if(found==seats_.end())continue;
            std::vector<std::string> bodies;
            for(const auto& seat:found->second){
                if(!seat.present||seat.vehicle!=seat.root)continue;
                const Life* life=lifeAt(seat.root,seat.t);
                if(!life||life->tmpl.empty()||!life->soldier)continue;
                if(std::find(bodies.begin(),bodies.end(),life->tmpl)==bodies.end())bodies.push_back(life->tmpl);
            }
            for(const auto& body:bodies)for(const auto& [when,kit]:list)addModelKey(soldierKey(body,kit));
        }
    }
    int modelFor(const Life& life,int pid,double t) const {
        if(life.tmpl.empty()||life.camera)return -1;
        const auto key=life.soldier?soldierKey(life.tmpl,kitAt(pid,t)):vehicleKey(life.tmpl);
        auto found=modelIndex_.find(key);
        if(found!=modelIndex_.end())return found->second;
        if(key.rfind("soldier:",0)==0){found=modelIndex_.find(soldierKey(life.tmpl,""));if(found!=modelIndex_.end())return found->second;}
        return -1;
    }
    // Where a player is drawn at t: their hull if it has been seen, else what they control.
    const Life* drawnLife(const std::vector<Seat>& list,double t,Pose& pose,const Seat*& seatOut) const {
        const Seat* seat=nullptr;
        for(const auto& s:list){if(s.t>t)break;seat=&s;}
        seatOut=seat;
        if(!seat||!seat->present)return nullptr;
        const Life* life=lifeAt(seat->root,t);
        if(life&&poseAt(*life,t,pose))return life;
        life=lifeAt(seat->vehicle,t);
        return life&&poseAt(*life,t,pose)?life:nullptr;
    }
public:
    std::vector<Marker> markersAt(double t) const {
        std::vector<Marker> out;
        std::vector<const Life*> drawn;
        for(const auto& [pid,list]:seats_){ // pids in ascending order: the lowest keeps a shared hull
            Pose pose;const Seat* seat=nullptr;
            const Life* life=drawnLife(list,t,pose,seat);
            if(!life)continue;
            if(std::find(drawn.begin(),drawn.end(),life)!=drawn.end())continue;
            drawn.push_back(life);
            if(life->camera){
                // Not yet placed: the game keeps a new camera at the map's corner (0, 1, 0) until it is used.
                if(std::fabs(pose.x)<1&&std::fabs(pose.z)<1)continue;
                Marker m;m.object=life->id;m.pose=pose;m.team=seat->team;m.kind=Kind::Ground;m.pid=pid;m.occupied=true;m.camera=true;
                out.push_back(m);continue;
            }
            out.push_back({life->id,pose,seat->team,kindOf(*life),pid,true,healthAt(*life,t),modelFor(*life,pid,t),hpAt(*life,t),life->entered()});
        }
        for(const auto& life:lives_){
            if(!life.drawn||t<life.open||t>=life.close)continue;
            if(std::find(drawn.begin(),drawn.end(),&life)!=drawn.end())continue;
            Pose pose;if(!poseAt(life,t,pose))continue;
            if(life.seat&&life.seatOf!=life.id){ // a seat is drawn as part of its root's model while the root shows
                Pose root;const Life* holder=lifeAt(life.seatOf,t);
                if(holder&&holder->drawn&&poseAt(*holder,t,root))continue;
            }
            out.push_back({life.id,pose,0,kindOf(life),-1,false,healthAt(life,t),modelFor(life,-1,t),hpAt(life,t),life.entered()});
        }
        return out;
    }
    std::vector<Rider> ridersAt(double t) const {
        std::vector<Rider> out;
        std::map<const Life*,int> crew;
        for(const auto& [pid,list]:seats_){
            Pose pose;const Seat* seat=nullptr;
            const Life* life=drawnLife(list,t,pose,seat);
            if(!life)continue;
            out.push_back({pid,life->id,crew[life]++});
        }
        return out;
    }
    // The scoreboard at t: the game's counters and points, ranked as the game ranks them
    // (points, then kills, then fewer deaths).
    Scoreboard scoreboardAt(double t,const ScoreWeights& w) const {
        Scoreboard board;
        std::map<int,PlayerScore> players;
        std::map<int,double> since; // each pid's current holder joined then
        for(const auto& [pid,name]:names_){
            PlayerScore p;p.pid=pid;p.name=nameAt(pid,t);players[pid]=p;since[pid]=joinedAt(pid,t);
        }
        PlayerScore earlier; // counters of a pid's earlier holder: they count for the team only
        for(const auto& e:scores_){
            if(e.t>t)break;
            if(!e.counts)continue;
            const int team=teamAt(e.pid,e.t);
            if(team<1||team>2)continue;
            auto current=since.find(e.pid);
            auto& p=current!=since.end()&&e.t<current->second?earlier:players[e.pid];
            if(&p!=&earlier)p.pid=e.pid;
            int* counter=nullptr;int* teamCounter=nullptr;int weight=0;
            auto& ts=board.teams[size_t(team)];
            switch(e.kind){
            case 0:counter=&p.captures;teamCounter=&ts.captures;weight=w.flagCapture;break;
            case 1:counter=&p.attacks;teamCounter=&ts.attacks;weight=w.attack;break;
            case 2:counter=&p.defences;teamCounter=&ts.defences;weight=w.defence;break;
            case 3:counter=&p.kills;teamCounter=&ts.kills;weight=w.kill;break;
            case 4:case 5:counter=&p.deaths;teamCounter=&ts.deaths;weight=w.death;break;
            case 6:counter=&p.teamKills;teamCounter=&ts.teamKills;weight=w.teamKill;break;
            case 8:counter=&p.objectives;teamCounter=&ts.objectives;weight=w.objective;break;
            case 9:counter=&p.objectiveTeamKills;teamCounter=&ts.objectiveTeamKills;weight=w.objectiveTeamKill;break;
            default:continue; // 7: spawned
            }
            ++*counter;++*teamCounter;p.total+=weight;ts.total+=weight;
        }
        for(auto& [pid,p]:players){
            p.team=teamAt(pid,t);
            if(p.team<1||p.team>2||!presentAt(pid,t))continue; // a player who left is off the board
            ++board.teams[size_t(p.team)].players;
            board.players.push_back(p);
        }
        std::stable_sort(board.players.begin(),board.players.end(),[](const PlayerScore& a,const PlayerScore& b){
            if(a.total!=b.total)return a.total>b.total;
            if(a.kills!=b.kills)return a.kills>b.kills;
            return a.deaths<b.deaths;
        });
        return board;
    }
    // The battle log's last n lines up to t: chat, kills, captures, objectives and radio, oldest first.
    std::vector<LogLine> logAt(double t,size_t n) const {
        std::vector<LogLine> lines;
        for(const auto& c:chats_)if(c.t<=t)lines.push_back(c);
        for(const auto& e:scores_){
            if(e.t>t||!e.counts)continue;
            LogLine line;line.t=e.t;line.pid=e.pid;line.team=teamAt(e.pid,e.t);
            const auto who=nameOr(e.pid,e.t,"Someone");
            if(e.kind==3){line.kind=LogKind::Kill;line.text=who+" killed "+nameOr(e.victim,e.t,"someone")+(e.weapon.empty()?"":" ("+e.weapon+")");}
            else if(e.kind==6){line.kind=LogKind::TeamKill;line.text=who+" team-killed "+nameOr(e.victim,e.t,"a teammate");}
            else if(e.kind==0){line.kind=LogKind::Capture;line.text=who+" captured a flag";}
            else if(e.kind==8){line.kind=LogKind::Objective;line.text=who+" completed an objective";}
            else continue;
            lines.push_back(std::move(line));
        }
        for(const auto& r:radios_){
            if(r.t>t)continue;
            LogLine line;line.t=r.t;line.pid=r.pid;line.team=teamAt(r.pid,r.t);line.kind=LogKind::Radio;
            line.text=nameOr(r.pid,r.t,"Someone")+": "+(r.text.empty()?"radio message "+std::to_string(r.msg):r.text);
            lines.push_back(std::move(line));
        }
        std::stable_sort(lines.begin(),lines.end(),[](const LogLine& a,const LogLine& b){return a.t<b.t;});
        if(lines.size()>n)lines.erase(lines.begin(),lines.end()-std::ptrdiff_t(n));
        return lines;
    }
    // The radio calls, in order, for the bridge to word them; their text then shows in the log and on tags.
    struct RadioCall {double t;int pid,msg;bool global;};
    std::vector<RadioCall> radioCalls() const {
        std::vector<RadioCall> out;
        for(const auto& r:radios_)out.push_back({r.t,r.pid,r.msg,r.global});
        return out;
    }
    void setRadioText(size_t index,std::string text){if(index<radios_.size())radios_[index].text=std::move(text);}
    // Each player who used the radio in (t - window, t], with what they said (the latest call).
    std::vector<std::pair<int,std::string>> radioSaidAt(double t,double window) const {
        std::map<int,std::string> said;
        for(const auto& r:radios_)
            if(r.t>t-window&&r.t<=t)said[r.pid]=r.text.empty()?"radio message "+std::to_string(r.msg):r.text;
        return {said.begin(),said.end()};
    }
    // Effects that start in [t0, t1).
    std::vector<Effect> effectsBetween(double t0,double t1) const {
        auto first=std::lower_bound(effects_.begin(),effects_.end(),t0,[](const Effect& e,double v){return e.t<v;});
        std::vector<Effect> out;
        for(auto it=first;it!=effects_.end()&&it->t<t1;++it)out.push_back(*it);
        return out;
    }
    // Where a player is drawn at t, and their team then (for the radio's grid square and wording).
    bool playerPoseAt(int pid,double t,Pose& pose) const {
        auto found=seats_.find(pid);if(found==seats_.end())return false;
        const Seat* seat=nullptr;
        return drawnLife(found->second,t,pose,seat)!=nullptr;
    }
    int playerTeamAt(int pid,double t) const {return teamAt(pid,t);}
    // Where a player sits at t (0.22.9, the camera window): the object he controls (a seat of its own, the vehicle he
    // drives, or his body on foot) and its root. False when he is not on the battlefield then.
    bool playerSeatAt(int pid,double t,uint32_t& seat,uint32_t& root) const {
        auto found=seats_.find(pid);if(found==seats_.end())return false;
        const Seat* last=nullptr;
        for(const auto& s:found->second){if(s.t>t)break;last=&s;}
        if(!last||!last->present)return false;
        seat=last->vehicle;root=last->root;
        return true;
    }
    // The template an object was made from at t (as recorded), "" when it has no life then.
    std::string templateAt(uint32_t id,double t) const {
        const Life* life=lifeAt(id,t);
        return life?life->tmpl:std::string();
    }
    // The kit a player carries at t (its template, e.g. GB_Assault), "" when none is known.
    std::string kitAt(int pid,double t) const {
        auto found=kits_.find(pid);if(found==kits_.end())return {};
        const auto* kit=latestAt(found->second,t);
        return kit?kit->second:std::string();
    }
    const std::vector<std::string>& modelKeys() const {return modelKeys_;}
    // An object's pose at t, and its velocity (metres a second, from its samples around t), for the
    // effects and projectiles (0.22.7). False when the object has no pose then.
    bool objectPoseAt(uint32_t id,double t,Pose& pose) const {
        const Life* life=lifeAt(id,t);
        return life&&poseAt(*life,t,pose);
    }
    bool objectVelocityAt(uint32_t id,double t,float& vx,float& vy,float& vz) const {
        const Life* life=lifeAt(id,t);Pose a,b;
        const double dt=1.0/header_.hz;
        if(!life||!poseAt(*life,std::max(life->open,t-dt),a)||!poseAt(*life,t,b))return false;
        const double span=t-std::max(life->open,t-dt);
        if(span<=0){vx=vy=vz=0;return true;}
        vx=float((b.x-a.x)/span);vy=float((b.y-a.y)/span);vz=float((b.z-a.z)/span);
        return true;
    }
    // A root object's moving parts at t (0.22.7): those of its life then (a reused id brings new parts), each
    // with its rotation relative to the root eased between samples as poses are; valid once one is recorded.
    std::vector<PartPose> partsAt(uint32_t root,double t) const {
        std::vector<PartPose> out;
        const size_t life=lifeIndexAt(root,t);
        auto found=partsByRoot_.find(root);
        if(life>=lives_.size()||found==partsByRoot_.end())return out;
        for(const size_t index:found->second){
            const PartTrack& track=partTracks_[index];
            if(track.life!=life)continue;
            PartPose p;p.id=track.id;p.name=track.name;p.x=track.x;p.y=track.y;p.z=track.z;p.placed=track.placed;
            std::array<float,4> q{0,0,0,1};
            p.valid=rotationAt(track,t,q);
            p.qx=q[0];p.qy=q[1];p.qz=q[2];p.qw=q[3];
            out.push_back(std::move(p));
        }
        return out;
    }
    // The revs of a root's engines at t (`g`; PhysicsEngine's, about -1..1.2), the one turning fastest when it
    // has several; NaN when the recording has none for its life then.
    float revsAt(uint32_t root,double t) const {
        const Life* life=lifeAt(root,t);
        auto found=engines_.find(root);
        if(!life||found==engines_.end())return std::numeric_limits<float>::quiet_NaN();
        bool any=false;float best=0;
        for(const auto& engine:found->second){
            auto after=std::upper_bound(engine.revs.begin(),engine.revs.end(),t,
                [](double v,const std::pair<float,float>& s){return v<double(s.first);});
            if(after==engine.revs.begin())continue;
            const auto& sample=*(after-1);
            if(double(sample.first)<life->open-1)continue; // an earlier life's
            if(!any||std::fabs(sample.second)>std::fabs(best)){best=sample.second;any=true;}
        }
        return any?best:std::numeric_limits<float>::quiet_NaN();
    }
    // A soldier body's recorded state at t (0.22.7, `st`): the latest record at or before t of the body's life
    // then, its aim eased into the next record over the last sample period (records are written on change, so
    // a longer gap held still until then), as poses are. Not valid before the life's first record.
    SoldierState soldierStateAt(uint32_t id,double t) const {
        SoldierState out;
        const size_t life=lifeIndexAt(id,t);
        auto found=bodies_.find(id);
        if(life>=lives_.size()||found==bodies_.end())return out;
        const auto& list=found->second;
        auto after=std::upper_bound(list.begin(),list.end(),t,[](double v,const BodySample& s){return v<s.t;});
        if(after==list.begin())return out;
        const BodySample& s=*(after-1);
        const Life& body=lives_[life];
        if(s.t<body.open)return out; // an earlier body's on this id
        out.valid=true;out.lower=s.lower;out.upper=s.upper;out.item=s.item;out.bits=s.bits;out.pitch=s.pitch;out.twist=s.twist;
        out.t=s.t;out.lowerSince=s.lowerSince;out.upperSince=s.upperSince;out.born=body.open;
        if(after!=list.end()&&after->t<body.close){
            const double period=1.0/header_.hz,start=std::max(s.t,after->t-period);
            if(t>start&&after->t>start){
                const double k=std::clamp((t-start)/(after->t-start),0.0,1.0);
                out.pitch=float(s.pitch+(after->pitch-s.pitch)*k);out.twist=float(s.twist+(after->twist-s.twist)*k);
            }
        }
        return out;
    }
    // The recording's animation state table (`anim`), by its own numbers; "" where it names none. Empty when
    // the file has none (older recordings, and a recorder that refused a mod's large table).
    const std::vector<std::string>& animationStateNames() const {return animNames_;}
    bool hasSoldierStates() const {return !bodies_.empty();}
    const std::vector<Shot>& shots() const {return shots_;}
    // Every player the round names, by pid.
    std::vector<std::pair<int,std::string>> players() const {return {names_.begin(),names_.end()};}
    // One entry per control point (0.22.9 review): a restarted round sends its points again with their places, and
    // the latest of them stands (the two disagreeing made the table swap a flag's cloth twice a frame).
    std::vector<Flag> flagsAt(double t) const {
        std::vector<Flag> out;
        for(const auto& flag:flags_){
            if(t<flag.since)continue;
            int team=-1;for(const auto& [when,who]:flag.teams){if(when>t)break;team=who;}
            const Flag latest{flag.id,flag.name,flag.x,flag.y,flag.z,team};
            auto same=std::find_if(out.begin(),out.end(),[&](const Flag& f){return f.id==flag.id;});
            if(same!=out.end())*same=latest;else out.push_back(latest); // flags_ is in time order
        }
        return out;
    }
    std::pair<int,int> ticketsAt(double t) const {
        std::pair<int,int> result{-1,-1};
        for(const auto& [when,value]:tickets_){if(when>t)break;result=value;}
        return result;
    }
    // Shots fired in [t0, t1).
    std::vector<Shot> shotsBetween(double t0,double t1) const {
        auto first=std::lower_bound(shots_.begin(),shots_.end(),t0,[](const Shot& s,double v){return s.t<v;});
        std::vector<Shot> out;
        for(auto it=first;it!=shots_.end()&&it->t<t1;++it)out.push_back(*it);
        return out;
    }
};
}
