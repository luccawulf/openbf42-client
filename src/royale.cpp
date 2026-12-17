// SPDX-License-Identifier: GPL-3.0-or-later
#include "royale.hpp"
#include "binary.hpp"
#include <algorithm>
#include <cmath>
#include <set>
namespace bf {
const std::vector<RoyaleStage>& RoyaleMatch::usualStages(){
    // For ground two kilometres across. A man runs four metres a second, so the first two closings can be walked.
    static const std::vector<RoyaleStage> stages{
        {75,100,.62f,.010f},{55,75,.40f,.015f},{45,55,.25f,.025f},{35,40,.14f,.040f},
        {28,30,.07f,.060f},{20,25,.03f,.090f},{15,25,.0f,.140f}};
    return stages;
}
float RoyaleMatch::uniform(){ // splitmix, so a seed means the same on every machine
    random_+=0x9e3779b9u;uint32_t z=random_;z=(z^(z>>16))*0x21f0aaadu;z=(z^(z>>15))*0x735a2d97u;z^=z>>15;
    return float(z>>8)/16777216.f;
}
simd::float2 RoyaleMatch::placeInside(const RoyaleCircle& outer,float radius){
    // The new circle lies inside the old one, around somewhere one can stand. Nearer its edge than its middle, or
    // every match would end in the centre of the map.
    const float reach=std::max(0.f,outer.radius-radius);
    simd::float2 best=outer.centre;float bestMiss=1e30f;
    for(int tries=0;tries<400;++tries){
        const auto at=land_[size_t(uniform()*float(land_.size()))%land_.size()];
        const float away=simd::distance(at,outer.centre);
        if(away<=reach&&(away>=reach*.25f||tries>200))return at;
        const float miss=away>reach?away-reach:reach*.25f-away;
        if(miss<bestMiss){bestMiss=miss;best=at;}
    }
    if(const float away=simd::distance(best,outer.centre);away>reach&&away>0)best=outer.centre+(best-outer.centre)*(reach/away);
    return best;
}
RoyaleMatch::RoyaleMatch(RoyaleGround ground,uint32_t seed,size_t players,std::vector<RoyaleStage> stages)
    :stages_(std::move(stages)),land_(std::move(ground.land)),placing_(players,0),seen_(players,false),random_(seed){
    demand(!land_.empty()&&players>0&&!stages_.empty(),"Battle Royale needs land, players and stages");
    auto low=land_[0],high=land_[0];
    for(const auto p:land_){low=simd::min(low,p);high=simd::max(high,p);}
    RoyaleCircle all;all.centre=(low+high)/2;
    for(const auto p:land_)all.radius=std::max(all.radius,simd::distance(p,all.centre));
    all.radius+=40;
    // Sizes are shares of the ground's half width, and smaller ground is crossed sooner.
    const float half=std::max(60.f,std::max(high.x-low.x,high.y-low.y)/2),pace=std::clamp(half/1024,.55f,1.5f);
    for(auto& stage:stages_){stage.wait*=pace;stage.shrink*=pace;}
    circles_.push_back(all);
    for(const auto& stage:stages_){
        const float radius=std::min(circles_.back().radius*.8f,stage.size*half);
        circles_.push_back({placeInside(circles_.back(),radius),radius});
    }
    view_.players=view_.alive=uint16_t(players);view_.stages=uint8_t(stages_.size());view_.circle=all;
    enter(RoyalePhase::Drop,dropSeconds_);
}
void RoyaleMatch::enter(RoyalePhase phase,float seconds){
    view_.phase=phase;view_.remaining=view_.lasts=seconds;
    view_.shrink=view_.stage&&phase!=RoyalePhase::Closed?stages_[std::min<size_t>(view_.stage,stages_.size())-1].shrink:0;
    view_.hurt=view_.stage?stages_[std::min<size_t>(view_.stage,stages_.size())-1].hurt:0;
    view_.announced=phase==RoyalePhase::Wait||phase==RoyalePhase::Shrink;
    view_.next=view_.announced?circles_[view_.stage]:RoyaleCircle{};
}
void RoyaleMatch::step(float seconds,const std::vector<RoyalePlayer>& players){
    demand(players.size()==placing_.size(),"A Battle Royale match keeps its players");
    if(view_.phase==RoyalePhase::Over)return;
    // Who fell since the last step. Those who fall together share the better place.
    std::set<int> standing;size_t alive=0;bool dropping=false;
    for(size_t i=0;i<players.size();++i){
        if(players[i].alive)seen_[i]=true;
        if(!seen_[i])dropping=true;
        if(players[i].alive||!seen_[i]){++alive;standing.insert(players[i].side);}
    }
    for(size_t i=0;i<players.size();++i)if(seen_[i]&&!players[i].alive&&!placing_[i])placing_[i]=int(alive)+1;
    view_.alive=uint16_t(alive);
    if(!dropping&&standing.size()<=1&&players.size()>1){
        for(size_t i=0;i<players.size();++i)if(players[i].alive)placing_[i]=1;
        view_.winner=standing.empty()?0:*standing.begin();view_.phase=RoyalePhase::Over;view_.remaining=0;view_.announced=false;
        return;
    }
    if(view_.phase==RoyalePhase::Closed)return;
    view_.remaining-=seconds;
    if(view_.phase==RoyalePhase::Shrink){
        const auto& from=circles_[view_.stage-1];const auto& to=circles_[view_.stage];
        const float done=std::clamp(1-view_.remaining/std::max(.01f,stages_[view_.stage-1].shrink),0.f,1.f);
        view_.circle={from.centre+(to.centre-from.centre)*done,from.radius+(to.radius-from.radius)*done};
    }
    if(view_.remaining>0)return;
    if(view_.phase==RoyalePhase::Wait)enter(RoyalePhase::Shrink,stages_[view_.stage-1].shrink);
    else if(view_.stage<stages_.size()){
        view_.circle=circles_[view_.stage];++view_.stage;
        enter(RoyalePhase::Wait,stages_[view_.stage-1].wait);
    }else{view_.circle=circles_.back();enter(RoyalePhase::Closed,0);}
}
float RoyaleMatch::hurtAt(simd::float2 place)const{
    return view_.phase==RoyalePhase::Drop||view_.phase==RoyalePhase::Over||view_.circle.holds(place)?0:view_.hurt;
}
float RoyaleMatch::secondsToGoal()const{
    if(view_.phase==RoyalePhase::Wait)return view_.remaining+stages_[view_.stage-1].shrink;
    return view_.phase==RoyalePhase::Shrink?view_.remaining:0;
}
float RoyaleMatch::storm()const{
    if(view_.phase==RoyalePhase::Drop)return 0;
    return std::clamp((float(view_.stage)-(view_.phase==RoyalePhase::Wait?1.f:.5f))/float(stages_.size()-1),0.f,1.f);
}
std::vector<simd::float2> RoyaleMatch::drops(size_t count){return drops(count,land_);}
std::vector<simd::float2> RoyaleMatch::drops(size_t count,const std::vector<simd::float2>& from){
    demand(!from.empty(),"Battle Royale needs somewhere to come down");
    std::vector<simd::float2> out;out.reserve(count);
    while(out.size()<count){ // of a few random places, the one furthest from everybody else
        simd::float2 best=from[0];float bestRoom=-1;
        for(int i=0;i<12;++i){
            const auto at=from[size_t(uniform()*float(from.size()))%from.size()];float room=1e30f;
            for(const auto other:out)room=std::min(room,simd::distance_squared(at,other));
            if(room>bestRoom){bestRoom=room;best=at;}
        }
        out.push_back(best);
    }
    return out;
}
}
