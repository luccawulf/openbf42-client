// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's timeline of a BattleView recording: Skandia's NDJSON format v5, written by
// bf42plus (a player's view, about 10 samples a second) and by the server recorder (the whole
// battlefield, 30 a second). See features/server-replay-recorder/README.md in sila-skandia/bfstats
// (MIT). Header-only so the tests build with any compiler.
#pragma once
#include "replay_json.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bf::replay {
struct Pose {float x=0,y=0,z=0,qx=0,qy=0,qz=0,qw=1;};
enum class Kind:int {Soldier=0,Ground=1,Air=2,Sea=3};
struct Marker {uint32_t object=0;Pose pose;int team=0;Kind kind=Kind::Ground;int pid=-1;bool occupied=false;};
struct Flag {uint32_t id=0;std::string name;float x=0,y=0,z=0;int team=-1;};
struct Shot {double t=0;int pid=-1;float x=0,y=0,z=0,dx=0,dy=0,dz=0;};
// A player drawn at t: the object they are shown on and their place among its crew (0 first).
struct Rider {int pid=-1;uint32_t object=0;int order=0;};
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
        "landing","ptboat"}))return Kind::Sea;
    return Kind::Ground;
}

class Recording {
    struct Life {
        uint32_t id=0;std::string tmpl;double open=0,close=std::numeric_limits<double>::infinity();
        std::vector<double> times;std::vector<Pose> poses;
        // onFoot: some player's row had vehicle == root. A driver's row looks the same, so a vehicle is
        // known by being entered (enterVehicle) or by holding another seat (vehicle != root).
        bool onFoot=false,vehicle=false,animated=false;
        bool soldierEvidence() const {return animated||(onFoot&&!vehicle);}
    };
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
    // The life of `id` that holds `t`, if any.
    const Life* lifeAt(uint32_t id,double t) const {
        auto found=livesById_.find(id);
        if(found==livesById_.end())return nullptr;
        for(auto it=found->second.rbegin();it!=found->second.rend();++it){
            const Life& life=lives_[*it];
            if(t>=life.open&&t<life.close)return &life;
            if(t>=life.open)return nullptr;
        }
        return nullptr;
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
            if(const auto* id=r.get("id");id&&id->isNumber())startLife(uint32_t(id->number),t,r.str("tmpl"));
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
            if(const auto* id=r.get("id");id&&id->isNumber())if(auto* open=openLife(uint32_t(id->number)))lives_[*open].close=t;
        }else if(k=="p"){
            const auto* list=r.get("p");if(!list||list->type!=JsonValue::Type::Array)return;
            for(const auto& entry:list->items){
                if(!detail::finiteNumbers(entry,3))continue;
                const auto& v=entry.items;
                Seat seat;seat.t=t;seat.team=int(v[1].number);seat.vehicle=uint32_t(v[2].number);
                seat.root=entry.items.size()>=4&&v[3].isNumber()&&v[3].number>=0?uint32_t(v[3].number):seat.vehicle;
                seats_[int(v[0].number)].push_back(seat);
                if(seat.vehicle==seat.root){if(auto* open=openLife(seat.vehicle))lives_[*open].onFoot=true;}
                else if(auto* open=openLife(seat.root))lives_[*open].vehicle=true;
            }
        }else if(k=="st"){ // the server recorder's soldier animation states: [[id, ...], ...]
            for(const auto& field:r.fields){
                if(field.second.type!=JsonValue::Type::Array)continue;
                for(const auto& entry:field.second.items)
                    if(!entry.items.empty()&&entry.items[0].isNumber()&&entry.items[0].number>=0&&entry.items[0].number<4294967296.0)
                        if(auto* open=openLife(uint32_t(entry.items[0].number)))lives_[*open].animated=true;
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
            shot.x=float(p->items[0].number);shot.y=float(p->items[1].number);shot.z=float(p->items[2].number);
            shot.dx=float(d->items[0].number);shot.dy=float(d->items[1].number);shot.dz=float(d->items[2].number);
            shots_.push_back(shot);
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
        }else if(e=="enterVehicle"){
            const double id=r.num("netId",-1);
            if(id>=0&&id<4294967296.0)if(auto* open=openLife(uint32_t(id)))lives_[*open].vehicle=true;
        }else if(e=="destroyPlayer"){
            const int pid=int(r.num("pid",-1));
            auto& list=seats_[pid];Seat gone;gone.t=t;gone.present=false;list.push_back(gone);
        }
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
        return rec;
    }
    const Header& header() const {return header_;}
    size_t skippedLines() const {return skipped_;}
    std::string playerName(int pid) const {auto found=names_.find(pid);return found==names_.end()?std::string():found->second;}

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
            out.push_back({life->id,pose,seat->team,kindForTemplate(life->tmpl,life->soldierEvidence()),pid,true});
        }
        for(const auto& life:lives_){
            if(!life.vehicle||t<life.open||t>=life.close)continue;
            if(std::find(drawn.begin(),drawn.end(),&life)!=drawn.end())continue;
            Pose pose;if(!poseAt(life,t,pose))continue;
            out.push_back({life.id,pose,0,kindForTemplate(life.tmpl,life.soldierEvidence()),-1,false});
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
    // Every player the round names, by pid.
    std::vector<std::pair<int,std::string>> players() const {return {names_.begin(),names_.end()};}
    std::vector<Flag> flagsAt(double t) const {
        std::vector<Flag> out;
        for(const auto& flag:flags_){
            if(t<flag.since)continue;
            int team=-1;for(const auto& [when,who]:flag.teams){if(when>t)break;team=who;}
            out.push_back({flag.id,flag.name,flag.x,flag.y,flag.z,team});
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
