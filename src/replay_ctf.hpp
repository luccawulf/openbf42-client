// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's Capture the Flag timeline (0.22.7): where each team's flag is at any moment of a
// BattleView recording (home, carried by a player, or dropped), and the took/dropped/returned/captured
// lines for the battle log.
//
// A recording knows a CTF flag as a networked object named after its nation (GermanFlag, BrittishFlag,
// AmericanFlag...): an `o` and `s` while it stands or lies somewhere, a `d` while a player carries it
// (it hangs from him). bf42plus client files also keep the game's flag-holder event 0x1E as
// {"e":"raw","type":30,"raw":"<taken><pid>"} (01 taken, 00 dropped); server files drop it, so the
// score events (kind 1 took, 0 captured, 2 returned) and the carrier's death carry the story there.
// Skandia's BattleView recorder writes the files; this reader only reads them.
#pragma once
#include "replay_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace bf::replay {
enum class CtfState:int {Home=0,Carried=1,Dropped=2};
enum class CtfEvent:int {Took=0,Dropped=1,Returned=2,Captured=3};
// One team's flag at a moment. `placed` says x,y,z are where it is (BF metres); a carried flag, or a
// dropped one the file has not placed yet, hangs from `carrier` / lies where `lastCarrier` was at `since`.
struct CtfFlag {
    int team=0;                 // whose flag it is (1 Axis, 2 Allies)
    std::string tmpl,nation;    // GermanFlag, "ger"
    CtfState state=CtfState::Home;
    int carrier=-1,lastCarrier=-1;
    double since=0;             // when it got to this state
    float x=0,y=0,z=0;bool placed=false;
};
struct CtfLine {double t=0;CtfEvent kind=CtfEvent::Took;int pid=-1,flagTeam=0;};

class CtfTimeline {
    struct Sample {double t;float x,y,z;};
    struct Change {double t;CtfState state;int carrier;};
    struct Track {
        std::string tmpl,nation;int team=0;
        std::vector<uint32_t> ids;          // every net id this flag has had
        std::vector<Sample> samples;
        std::vector<Change> changes;        // in time order; Home before the first
        bool hasHome=false;float hx=0,hy=0,hz=0;
        CtfState state() const {return changes.empty()?CtfState::Home:changes.back().state;}
        int carrier() const {return changes.empty()?-1:changes.back().carrier;}
    };
    std::string mode_;
    std::vector<Track> tracks_;
    std::vector<CtfLine> lines_;
    std::map<int,std::vector<std::pair<double,int>>> teams_;
    std::map<uint32_t,size_t> live_; // net id -> track while it stands somewhere

    static std::string lower(std::string_view s){std::string o(s);for(auto& c:o)c=char(std::tolower(static_cast<unsigned char>(c)));return o;}
    int teamOf(int pid,double t) const {
        auto f=teams_.find(pid);if(f==teams_.end())return 0;
        int team=0;for(const auto& [at,v]:f->second){if(at>t)break;team=v;}
        return team;
    }
    Track* trackCarriedBy(int pid){
        for(auto& k:tracks_)if(k.state()==CtfState::Carried&&k.carrier()==pid)return &k;
        return nullptr;
    }
    Track* trackOfTeam(int team){
        for(auto& k:tracks_)if(k.team==team)return &k;
        return nullptr;
    }
    void change(Track& k,double t,CtfState state,int carrier){k.changes.push_back({t,state,carrier});}
    void line(double t,CtfEvent kind,int pid,const Track& k){lines_.push_back({t,kind,pid,k.team});}

    void took(int pid,double t){
        if(pid<0||trackCarriedBy(pid))return; // the raw event and the score say it twice
        const int side=teamOf(pid,t);
        // The other team's flag; then one no name has tied to a team yet; one never takes his own.
        Track* pick=nullptr;
        for(int pass=0;pass<2&&!pick;++pass)for(auto& k:tracks_){
            if(k.state()==CtfState::Carried)continue;
            if(pass==0?!(side!=0&&k.team==3-side):(k.team!=0&&k.team==side))continue;
            pick=&k;break;
        }
        if(!pick)return;
        if(pick->team==0&&side!=0)pick->team=3-side;
        change(*pick,t,CtfState::Carried,pid);line(t,CtfEvent::Took,pid,*pick);
    }
    void dropped(int pid,double t){
        Track* k=trackCarriedBy(pid);if(!k)return;
        change(*k,t,CtfState::Dropped,-1);line(t,CtfEvent::Dropped,pid,*k);
    }
    void captured(int pid,double t){
        Track* k=trackCarriedBy(pid);
        if(!k){const int side=teamOf(pid,t);if(side!=0)k=trackOfTeam(3-side);}
        if(!k)return;
        change(*k,t,CtfState::Home,-1);line(t,CtfEvent::Captured,pid,*k);
    }
    void returned(int pid,double t){
        const int side=teamOf(pid,t);Track* k=side!=0?trackOfTeam(side):nullptr;
        if(!k)return;
        if(k->state()!=CtfState::Home){change(*k,t,CtfState::Home,-1);line(t,CtfEvent::Returned,pid,*k);return;}
        // It went home on its own just before (the file placed it there first): name who returned it.
        for(auto it=lines_.rbegin();it!=lines_.rend();++it)
            if(it->flagTeam==k->team&&it->kind==CtfEvent::Returned&&it->pid<0&&t-it->t<=1.5){it->pid=pid;break;}
    }
    void placedAt(Track& k,double t,float x,float y,float z){
        k.samples.push_back({t,x,y,z});
        if(!k.hasHome){k.hasHome=true;k.hx=x;k.hy=y;k.hz=z;return;}
        // A dropped flag that sits back at its base: it went home after its time-out.
        if(k.state()==CtfState::Dropped&&t>k.changes.back().t+0.5){
            const float dx=x-k.hx,dy=y-k.hy,dz=z-k.hz;
            if(dx*dx+dy*dy+dz*dz<9){change(k,t,CtfState::Home,-1);line(t,CtfEvent::Returned,-1,k);}
        }
    }

    void readEvent(const JsonValue& r,double t){
        const std::string e=r.str("e");
        if(e=="setLevel")mode_=r.str("mode");
        else if(e=="createPlayer"||e=="setTeam")teams_[int(r.num("pid",-1))].push_back({t,int(r.num("team",0))});
        else if(e=="raw"&&int(r.num("type",-1))==30){
            const std::string hex=r.str("raw");
            if(hex.size()<4)return;
            const auto byte=[&](size_t at){
                int v=0;
                for(size_t i=at;i<at+2;++i){const char c=hex[i];v<<=4;
                    if(c>='0'&&c<='9')v|=c-'0';else if(c>='a'&&c<='f')v|=c-'a'+10;else if(c>='A'&&c<='F')v|=c-'A'+10;else return -1;}
                return v;
            };
            const int taken=byte(0),pid=byte(2);
            if(taken<0||pid<0)return;
            if(taken)took(pid,t);else dropped(pid,t);
        }else if(e=="score"){
            const int kind=int(r.num("kind",-1)),pid=int(r.num("pid",-1)),victim=int(r.num("victim",-1));
            if(kind==1)took(pid,t);
            else if(kind==0)captured(pid,t);
            else if(kind==2)returned(pid,t);
            else if(kind==4||kind==5)dropped(pid,t);
            else if(kind==3||kind==6)dropped(victim,t);
        }else if(e=="destroyPlayer")dropped(int(r.num("pid",-1)),t);
    }
    void read(const JsonValue& r){
        const std::string k=r.str("k");const double t=r.num("t",0);
        if(k=="e"){readEvent(r,t);return;}
        if(k=="o"){
            const std::string tmpl=r.str("tmpl");if(!isFlagTemplate(tmpl))return;
            const double id=r.num("id",-1);if(id<0||id>=4294967296.0)return;
            size_t index=tracks_.size();
            for(size_t i=0;i<tracks_.size();++i)if(lower(tracks_[i].tmpl)==lower(tmpl)){index=i;break;}
            if(index==tracks_.size()){
                Track track;track.tmpl=tmpl;track.nation=nationOf(tmpl);track.team=teamOfNation(track.nation);
                tracks_.push_back(std::move(track));
            }
            const int team=int(r.num("team",-1));if(team==1||team==2)tracks_[index].team=team;
            tracks_[index].ids.push_back(uint32_t(id));live_[uint32_t(id)]=index;
        }else if(k=="d"){
            const double id=r.num("id",-1);if(id>=0&&id<4294967296.0)live_.erase(uint32_t(id));
        }else if(k=="s"){
            const auto* list=r.get("o");if(!list||list->type!=JsonValue::Type::Array)return;
            for(const auto& entry:list->items){
                if(entry.type!=JsonValue::Type::Array||entry.items.size()<4)continue;
                bool numbers=true;for(size_t i=0;i<4;++i)numbers=numbers&&entry.items[i].isNumber()&&std::isfinite(entry.items[i].number);
                if(!numbers||entry.items[0].number<0||entry.items[0].number>=4294967296.0)continue;
                auto found=live_.find(uint32_t(entry.items[0].number));if(found==live_.end())continue;
                placedAt(tracks_[found->second],t,float(entry.items[1].number),float(entry.items[2].number),float(entry.items[3].number));
            }
        }
    }
    // A cheap test so the big sample lines are only parsed when one names a flag.
    bool mentionsFlag(std::string_view line) const {
        for(const auto& [id,index]:live_){
            (void)index;const std::string key="["+std::to_string(id)+",";
            if(line.find(key)!=std::string_view::npos)return true;
        }
        return false;
    }

public:
    static bool isFlagTemplate(std::string_view tmpl){
        const auto n=lower(tmpl);
        return n.size()>4&&n.compare(n.size()-4,4,"flag")==0&&n.rfind("animated",0)!=0;
    }
    // The menu textures' nation suffix (flag_<nation>, Icon_flag_<nation>), "" when the name says none.
    static std::string nationOf(std::string_view tmpl){
        const auto n=lower(tmpl);
        if(n.find("brit")!=std::string::npos)return "brit";
        if(n.find("russ")!=std::string::npos||n.find("sov")!=std::string::npos)return "rus";
        if(n.find("ger")!=std::string::npos)return "ger";
        if(n.find("jap")!=std::string::npos)return "jp";
        if(n.find("ital")!=std::string::npos)return "ita";
        if(n.find("americ")!=std::string::npos||n.rfind("us",0)==0)return "us";
        return {};
    }
    static int teamOfNation(const std::string& nation){
        if(nation=="ger"||nation=="jp"||nation=="ita")return 1;
        if(nation=="us"||nation=="brit"||nation=="rus")return 2;
        return 0;
    }

    static CtfTimeline parse(std::string_view ndjson){
        CtfTimeline ctf;
        size_t start=0;
        while(start<ndjson.size()){
            size_t end=ndjson.find('\n',start);if(end==std::string_view::npos)end=ndjson.size();
            auto line=ndjson.substr(start,end-start);start=end+1;
            if(line.find("\"k\":\"s\"")!=std::string_view::npos){
                if(ctf.live_.empty()||!ctf.mentionsFlag(line))continue;
            }else if(line.find("\"k\":\"o\"")!=std::string_view::npos){
                if(line.find("lag\"")==std::string_view::npos&&line.find("LAG\"")==std::string_view::npos)continue;
            }else if(line.find("\"k\":\"d\"")!=std::string_view::npos){
                if(ctf.live_.empty())continue;
            }else if(line.find("\"k\":\"e\"")==std::string_view::npos)continue;
            JsonValue r;
            if(parseJson(line,r)&&r.type==JsonValue::Type::Object)ctf.read(r);
        }
        // A flag the name and the round never tied to a team takes the team no other flag has.
        for(auto& k:ctf.tracks_)if(k.team==0){
            bool one=false,two=false;
            for(const auto& o:ctf.tracks_){one=one||o.team==1;two=two||o.team==2;}
            k.team=!one?1:!two?2:0;
        }
        return ctf;
    }
    bool active() const {return lower(mode_).find("ctf")!=std::string::npos&&!tracks_.empty();}

    std::vector<CtfFlag> flagsAt(double t) const {
        std::vector<CtfFlag> out;
        if(!active())return out;
        for(const auto& k:tracks_){
            if(k.team==0)continue;
            CtfFlag f;f.team=k.team;f.tmpl=k.tmpl;f.nation=k.nation;
            const Change* now=nullptr;
            for(const auto& c:k.changes){if(c.t>t)break;now=&c;}
            if(now){f.state=now->state;f.carrier=now->carrier;f.since=now->t;}
            if(f.state==CtfState::Home){
                if(!k.hasHome||(k.samples.front().t>t&&!now))continue; // not in the round yet
                f.x=k.hx;f.y=k.hy;f.z=k.hz;f.placed=true;
            }else if(f.state==CtfState::Dropped){
                // Who dropped it: the carrier before.
                for(const auto& c:k.changes){if(c.t>f.since)break;if(c.state==CtfState::Carried)f.lastCarrier=c.carrier;}
                const Sample* at=nullptr;
                for(const auto& s:k.samples){if(s.t<f.since)continue;if(s.t>t)break;at=&s;}
                if(!at){ // the file places it a moment later: use that spot from the start
                    double next=1e300;for(const auto& c:k.changes)if(c.t>f.since){next=c.t;break;}
                    for(const auto& s:k.samples)if(s.t>=f.since&&s.t<next&&s.t-f.since<=5){at=&s;break;}
                }
                if(at){f.x=at->x;f.y=at->y;f.z=at->z;f.placed=true;}
            }
            out.push_back(std::move(f));
        }
        return out;
    }
    // The team whose flag the player carries at t, 0 when none.
    int carrierOf(int pid,double t) const {
        for(const auto& f:flagsAt(t))if(f.state==CtfState::Carried&&f.carrier==pid)return f.team;
        return 0;
    }
    std::vector<CtfLine> linesUpTo(double t) const {
        std::vector<CtfLine> out;
        if(!active())return out;
        for(const auto& l:lines_)if(l.t<=t)out.push_back(l);
        return out;
    }
};
}
