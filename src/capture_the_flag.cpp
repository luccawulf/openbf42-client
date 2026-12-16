// SPDX-License-Identifier: GPL-3.0-or-later
#include "capture_the_flag.hpp"
#include "console_arguments.hpp"
#include "console_vector.hpp"
#include <algorithm>
#include <cmath>

namespace bf {
void CaptureTheFlag::Base::restore(){
    state=State::Home;world=home;carrier=-1;remaining=returnDelay;
}
CaptureTheFlag::CaptureTheFlag(const ConquestCatalog& level,const VehicleModels& models){
    std::array<bool,3> teams{};
    for(const auto& placement:level.modePlacements){
        const auto found=models.controlPoints.find(placement.name);
        if(found==models.controlPoints.end())continue;
        const auto& root=found->second.model.nodes.front();
        if(root.type!="flagbase")continue;
        Base base;base.name=root.name;base.team=int(root.scalar("team"));base.radius=root.scalar("radius");
        demand(base.team==1||base.team==2,"Invalid FlagBase team");
        teams[base.team]=true;
        base.flag=canonical(root.properties.at("flagtemplate"));
        const auto& flag=models.controlPoints.at(base.flag).model.nodes.front();
        base.flagRadius=flag.scalar("radius");base.returnDelay=flag.scalar("timetorespawn");
        V3 position{},rotation{};
        if(auto location=root.properties.find("setflaglocation");location!=root.properties.end()){
            const auto args=originalConsoleArguments(location->second);
            demand(args.size()==2,"FlagBase requires two flag location vectors");
            position=originalConsoleVector3(args[0]);rotation=originalConsoleVector3(args[1]);
        }
        base.pole=placementTransform(placement.position,placement.rotation);
        // FlagBase::reSpawnFlag adds the authored offset in world axes.
        base.home=placementTransform(placement.position+position,rotation);
        base.restore();bases_.push_back(std::move(base));
    }
    demand(teams[1]&&teams[2],"CTF host script did not place a FlagBase for both teams");
}
int CaptureTheFlag::carriedBy(int id)const{
    for(const auto& base:bases_)if(base.state==Base::State::Carried&&base.carrier==id)return base.team;
    return 0;
}
std::vector<CaptureTheFlag::Event> CaptureTheFlag::update(float dt,const std::vector<Actor>& actors,
        const std::function<float(float,float)>& ground){
    using State=Base::State;
    std::vector<Event> events;
    const auto distance=[](const Actor& actor,V3 origin){
        const auto d=actor.pose.columns[3].xyz-origin;
        return float(std::sqrt(double(std::fma(d.z,d.z,std::fma(d.x,d.x,d.y*d.y)))));
    };
    auto nearest=[&](V3 center,float radius,int team)->const Actor*{
        const Actor* result=nullptr;
        for(const auto& actor:actors)if(actor.alive&&actor.onFoot&&actor.team==team){
            const float separation=distance(actor,center);
            if(separation<radius){radius=separation;result=&actor;}
        }
        return result;
    };
    auto follow=[](Base& flag,const Actor& actor){
        flag.world=actor.pose;
        flag.world.columns[3].xyz+=actor.pose.columns[1].xyz*2.f;
        flag.remaining=flag.returnDelay;
    };
    auto take=[&](Base& flag,const Actor& actor){
        flag.state=State::Carried;flag.carrier=actor.id;follow(flag,actor);
        events.push_back({Action::Stole,actor.id,actor.team});
    };
    for(auto& flag:bases_)if(flag.state==State::Carried){
        auto actor=std::find_if(actors.begin(),actors.end(),[&](const auto& a){return a.id==flag.carrier;});
        if(actor==actors.end()||actor->team==flag.team){flag.restore();continue;}
        if(actor->alive){follow(flag,*actor);continue;}
        // Flag::handleDrop at 0xeffe0 resets the vertical axis. The terrain
        // sample at 0xf0120 is followed by a 1.5-unit vertical offset.
        flag.world=actor->pose;
        auto& m=flag.world.columns;
        m[1].xyz=V3{0,1,0};m[2].xyz=simd_cross(m[0].xyz,m[1].xyz);m[0].xyz=simd_cross(m[1].xyz,m[2].xyz);
        m[3].y=ground(m[3].x,m[3].z)+1.5f;
        flag.carrier=-1;flag.state=State::Dropped;
        events.push_back({Action::Dropped,actor->id,actor->team});
    }
    // Bases are registered before their flags. At a defended home base the
    // carrier scores first, then the nearest opposing soldier can steal.
    for(auto& base:bases_)if(base.state==State::Home){
        const V3 center=base.pole.columns[3].xyz;
        for(const auto& actor:actors)if(actor.alive&&actor.onFoot&&actor.team==base.team&&distance(actor,center)<base.radius){
            for(auto& flag:bases_)if(flag.state==State::Carried&&flag.carrier==actor.id){
                flag.restore();events.push_back({Action::Captured,actor.id,actor.team});
            }
        }
        if(auto* actor=nearest(center,base.radius,3-base.team))if(!carriedBy(actor->id))take(base,*actor);
    }
    for(auto& flag:bases_)if(flag.state==State::Dropped){
        flag.remaining-=dt;
        if(flag.remaining<0){flag.restore();continue;}
        const V3 center=flag.world.columns[3].xyz;
        if(auto* defender=nearest(center,flag.flagRadius,flag.team)){
            flag.restore();events.push_back({Action::Returned,defender->id,defender->team});
        }else if(auto* actor=nearest(center,flag.flagRadius,3-flag.team)){
            if(!carriedBy(actor->id))take(flag,*actor);
        }
    }
    return events;
}
}
