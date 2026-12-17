// SPDX-License-Identifier: GPL-3.0-or-later
#include "royale.hpp"
#include "binary.hpp"
#include <algorithm>
#include <cmath>
#include <set>
namespace bf {
const std::vector<RoyaleStage>& RoyaleMatch::usualStages(){
    // For ground two kilometres across. The way such matches go: eight circles, each wait and each closing shorter than
    // the last and the ground outside deadlier, while the wall itself slows down. The eighth still has room for a
    // fight; after a longer pause it closes as well, where it is.
    static const std::vector<RoyaleStage> stages{
        {80,110,.60f,.006f},{65,60,.40f,.009f},{55,50,.26f,.014f},{45,42,.16f,.022f},{35,32,.095f,.035f},
        {30,26,.055f,.055f},{25,22,.032f,.075f},{20,20,.018f,.095f},{50,30,0,.12f}};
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
    const float half=std::max(60.f,std::max(high.x-low.x,high.y-low.y)/2),pace=std::clamp(half/1024,.55f,1.3f);
    for(auto& stage:stages_){stage.wait*=pace;stage.shrink*=pace;}
    circles_.push_back(all);
    for(const auto& stage:stages_){
        if(stage.size<=0){circles_.push_back({circles_.back().centre,0});continue;}
        const float radius=std::min(circles_.back().radius*.8f,std::max(12.f,stage.size*half)); // never too small to fight in
        circles_.push_back({placeInside(circles_.back(),radius),radius});
    }
    view_.players=view_.alive=view_.aboard=uint16_t(players);view_.stages=uint8_t(stages_.size());view_.circle=all;
    lootSeconds_=std::clamp(180*pace,120.f,240.f);
    chart();enter(RoyalePhase::Flight,view_.flight.closes);
}
void RoyaleMatch::enter(RoyalePhase phase,float seconds){
    view_.phase=phase;view_.remaining=view_.lasts=seconds;
    view_.shrink=view_.stage&&phase!=RoyalePhase::Closed?stages_[std::min<size_t>(view_.stage,stages_.size())-1].shrink:0;
    view_.hurt=view_.stage?stages_[std::min<size_t>(view_.stage,stages_.size())-1].hurt:0;
    view_.announced=phase==RoyalePhase::Wait||phase==RoyalePhase::Shrink;
    view_.next=view_.announced?circles_[view_.stage]:RoyaleCircle{};
    view_.last=view_.stage>0&&circles_[view_.stage].radius<=0;
}
void RoyaleMatch::step(float seconds,const std::vector<RoyalePlayer>& players){
    demand(players.size()==placing_.size(),"A Battle Royale match keeps its players");
    if(view_.phase==RoyalePhase::Over)return;
    // Who fell since the last step. Those who fall together share the better place.
    view_.flown=std::min(view_.flown+seconds,view_.flight.seconds);
    std::set<int> standing;size_t alive=0,aboard=0;
    for(size_t i=0;i<players.size();++i){
        if(players[i].alive)seen_[i]=true;
        aboard+=!seen_[i];
        if(players[i].alive||!seen_[i]){++alive;standing.insert(players[i].side);}
    }
    for(size_t i=0;i<players.size();++i)if(seen_[i]&&!players[i].alive&&!placing_[i])placing_[i]=int(alive)+1;
    view_.alive=uint16_t(alive);view_.aboard=uint16_t(aboard);
    if(!aboard&&standing.size()<=1&&players.size()>1){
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
    if(view_.phase==RoyalePhase::Flight)enter(RoyalePhase::Loot,lootSeconds_);
    else if(view_.phase==RoyalePhase::Wait)enter(RoyalePhase::Shrink,stages_[view_.stage-1].shrink);
    else if(view_.stage<stages_.size()){
        view_.circle=circles_[view_.stage];++view_.stage;
        enter(RoyalePhase::Wait,stages_[view_.stage-1].wait);
    }else{view_.circle=circles_.back();enter(RoyalePhase::Closed,0);}
}
float RoyaleMatch::hurtAt(simd::float2 place)const{
    return view_.phase<RoyalePhase::Wait||view_.phase==RoyalePhase::Over||view_.circle.holds(place)?0:view_.hurt;
}
float RoyaleMatch::secondsToGoal()const{
    if(view_.phase==RoyalePhase::Wait)return view_.remaining+stages_[view_.stage-1].shrink;
    return view_.phase==RoyalePhase::Shrink?view_.remaining:0;
}
float RoyaleMatch::storm()const{
    if(view_.phase<RoyalePhase::Wait)return 0;
    return std::clamp((float(view_.stage)-(view_.phase==RoyalePhase::Wait?1.f:.5f))/float(stages_.size()-1),0.f,1.f);
}
void RoyaleMatch::chart(){
    // Over the middle or not far from it, in any direction: of a few ways the one with the most ground under it.
    constexpr float tile=64;const auto& all=circles_.front();const auto origin=all.centre-all.radius-tile;const int side=int((all.radius+tile)*2/tile)+1;
    std::vector<uint8_t> ground(size_t(side)*size_t(side),0);
    for(const auto p:land_){const auto at=(p-origin)/tile;ground[size_t(std::clamp(int(at.y),0,side-1)*side+std::clamp(int(at.x),0,side-1))]=1;}
    const auto over=[&](simd::float2 p){
        const auto at=(p-origin)/tile;return at.x>=0&&at.y>=0&&at.x<float(side)&&at.y<float(side)&&ground[size_t(int(at.y)*side+int(at.x))];
    };
    auto& f=view_.flight;float best=-1;constexpr int samples=160;
    for(int tries=0;tries<10;++tries){
        const float angle=uniform()*6.2831853f;const simd::float2 along{std::cos(angle),std::sin(angle)},across{-along.y,along.x};
        const auto middle=all.centre+across*((uniform()*2-1)*all.radius*.3f);const float reach=all.radius*1.15f+60;
        const auto from=middle-along*reach,to=middle+along*reach;int first=-1,last=-1,count=0;
        for(int i=0;i<=samples;++i)if(over(from+(to-from)*(float(i)/samples))){if(first<0)first=i;last=i;++count;}
        if(float(count)<=best)continue;
        best=float(count);f.from=from;f.to=to;f.seconds=std::clamp(reach*2/52,32.f,64.f);
        // A moment to look round before the first jump; the last one is over the last of the ground.
        f.opens=std::max(4.f,first<0?0:f.seconds*float(first)/samples);f.closes=std::max(f.opens+6,last<0?f.seconds:f.seconds*float(last)/samples);
        f.closes=std::min(f.closes,f.seconds-1);
    }
}
}
