// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "map_collectibles.hpp"
#include "player_score.hpp"
#include <sstream>

namespace bf {
class EagleCtf {
public:
    struct FlagWave {
        struct Point {V3 position,normal;};
        std::vector<std::vector<Point>> frames;
        std::vector<std::vector<size_t>> indices;
        std::vector<Point> posed;
        uint64_t created=0,lastTick=0;
        float seconds=0;
        void load(const Bytes& bytes,const Mesh& mesh){
            Reader in{bytes};
            const auto points=in.u32(),count=in.u32();seconds=in.f32();
            demand(points&&points<=1024&&count&&count<=4096&&seconds>0,"Invalid CE flag animation");
            in.need(size_t(points)*(12+24*count));
            const auto vector=[&]()->V3{return {in.f32(),in.f32(),in.f32()};};
            std::vector<V3> rest(points);for(auto& v:rest)v=vector();
            for(const auto& part:mesh.parts){
                auto& mapped=indices.emplace_back();
                for(const auto& v:part.vertices){
                    const auto it=std::min_element(rest.begin(),rest.end(),[&](V3 a,V3 b){
                        return simd_distance_squared(a,v.position)<simd_distance_squared(b,v.position);
                    });
                    demand(simd_distance_squared(*it,v.position)<1.e-7f,"CE flag animation misses its mesh");
                    mapped.push_back(size_t(it-rest.begin()));
                }
            }
            for(unsigned i=0;i<count;++i){
                auto& frame=frames.emplace_back(points);
                for(auto& p:frame){p.position=vector();p.normal=vector();}
            }
            demand(in.p==bytes.size(),"Unexpected trailing flag animation data");
            reset(0);
        }
        void reset(uint64_t tick){created=lastTick=tick;posed=frames.front();}
        void advance(uint64_t tick){
            if(tick<lastTick)reset(tick);
            while(lastTick<tick){
                ++lastTick;
                const double phase=std::fmod(double(lastTick-created)/(36.4*seconds),1.)*frames.size();
                const size_t a=size_t(phase),b=(a+1)%frames.size();
                for(size_t i=0;i<posed.size();++i){
                    const auto& p=frames[a][i];const auto& q=frames[b][i];
                    const auto target=p.position+(q.position-p.position)*float(phase-a);
                    // The scripted animation callback at 48d0de supplies the 0.7 blend.
                    posed[i].position+=.7f*(target-posed[i].position);
                    posed[i].normal=p.normal+(q.normal-p.normal)*float(phase-a);
                }
            }
        }
        void sample(MeshPart& part,size_t index)const{
            for(size_t i=0;i<part.vertices.size();++i){
                const auto& p=posed[indices[index][i]];
                part.vertices[i].position=p.position;part.vertices[i].normal=p.normal;
            }
        }
    };
    struct Flag {
        std::optional<FlagWave> wave;
        size_t instance=SIZE_MAX;
        GeometryBounds trigger{},base{};
        int takeScore=0,captureScore=0,carrier=-1;
    };
    enum class Action {Take,Return,Capture};
    struct Event {Action action;int flagTeam,player,points;};
    struct MapIcon {
        int team;
        bool followsFlag;
        std::array<float,8> sprite; // u0,v0,u1,v1,width,height,pivotX,pivotY
    };
    std::vector<MapIcon> mapIcons;
    void loadMapIcons(const std::string& data){
        std::istringstream in(data);MapIcon icon{};
        while(in>>icon.team){
            demand((icon.team==1||icon.team==2)&&bool(in>>icon.followsFlag),"Invalid CE objective map icon");
            for(auto& value:icon.sprite)demand(bool(in>>value)&&std::isfinite(value),"Invalid CE marker dimensions");
            mapIcons.push_back(icon);
        }
    }
    std::array<Flag,3> flags{};
    int fragLimit=0,scoreLimit=0,timeLimitMinutes=0;
    std::array<int,3> objectivePoints{};
    bool playing=false;
    std::optional<int> roundResult(const std::array<PlayerScoreTotals,3>& totals,uint64_t tick)const{
        if(!playing)return {};
        std::array<int64_t,3> scores{};
        for(int team:{2,1}){
            const auto& counts=totals[team].count;
            const auto frags=counts[PlayerScoreTotals::Kills];
            scores[team]=int64_t(frags)*3-counts[PlayerScoreTotals::Deaths]+objectivePoints[team];
            if((fragLimit>0&&frags>=fragLimit)||(scoreLimit>0&&scores[team]>=scoreLimit))return team;
        }
        if(timeLimitMinutes>0&&tick>=uint64_t(timeLimitMinutes)*2184){
            if(scores[1]==scores[2])return 0;
            return scores[1]>scores[2]?1:2;
        }
        return {};
    }
    std::map<std::string,std::string> dialogue;
    static std::string cue(const Event& event){
        // The installed scripts name the flag that was stolen/returned.
        const bool blue=event.flagTeam==2;
        if(event.action==Action::Take)return blue?"sbrhas":"srbhas";
        if(event.action==Action::Return)return blue?"sbrlost":"srblost";
        return blue?"srbcaptu":"sbrcaptu";
    }
    explicit EagleCtf(const std::string& profile,Scene& scene){
        std::istringstream in(profile);std::string name;int team;
        while(in>>name>>team){
            demand(team==1||team==2,"Invalid CE flag team");
            Flag& flag=flags[team];std::array<float,6> corners;
            demand(flag.instance==SIZE_MAX&&bool(in>>flag.takeScore>>flag.captureScore),"Invalid CE flag base");
            for(auto& component:corners)demand(bool(in>>component)&&std::isfinite(component),"Invalid CE flag bounds");
            GeometryBounds base{{corners[0],corners[1],corners[2]},{corners[3],corners[4],corners[5]}};
            for(size_t i=0;i<scene.instances.size();++i){
                auto& instance=scene.instances[i];if(canonical(instance.object)!=name)continue;
                demand(flag.instance==SIZE_MAX,"Duplicate CE flag project");flag.instance=i;
                flag.trigger=MapCollectibles::sweptBox(scene.meshes.at(instance.mesh).bounds,instance.matrix,{0,0,0});
                flag.base=MapCollectibles::sweptBox(base,instance.matrix,{0,0,0});
                instance.moving=true;
            }
        }
        demand(flags[1].instance!=SIZE_MAX&&flags[2].instance!=SIZE_MAX,"Missing CE flag project");
    }
    void reset(bool active){
        playing=active;objectivePoints={};
        for(auto& flag:flags){flag.carrier=-1;if(flag.wave)flag.wave->reset(0);}
    }
    const FlagWave* wave(size_t instance)const{
        for(int side:{1,2})if(flags[side].instance==instance&&flags[side].wave)return &*flags[side].wave;
        return nullptr;
    }
    bool hidden(size_t instance)const{
        for(int team:{1,2})if(flags[team].instance==instance)return !playing||flags[team].carrier>=0;
        return false;
    }
    std::optional<Event> update(int player,int team,bool alive,bool onFoot,const std::optional<GeometryBounds>& actor){
        if(!playing||player<0||team<1||team>2)return {};
        for(int side:{1,2})if(flags[side].carrier==player&&(!alive||side==team)){
            flags[side].carrier=-1;return Event{Action::Return,side,player,0};
        }
        if(!alive||!actor)return {};
        const auto touches=[&](const GeometryBounds& box){
            return simd_all(actor->minimum<=box.maximum)&&simd_all(actor->maximum>=box.minimum);
        };
        auto& enemy=flags[3-team];const auto& own=flags[team];
        if(enemy.carrier==player&&own.carrier<0&&touches(own.base)){
            objectivePoints[team]+=enemy.captureScore;
            enemy.carrier=-1;return Event{Action::Capture,3-team,player,enemy.captureScore};
        }
        if(onFoot&&enemy.carrier<0&&touches(enemy.trigger)){
            objectivePoints[team]+=enemy.takeScore;
            enemy.carrier=player;return Event{Action::Take,3-team,player,enemy.takeScore};
        }
        return {};
    }
};
}
