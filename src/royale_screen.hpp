// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gameplay_map.hpp"
#include "royale.hpp"
#include <cmath>
#include <functional>
#include <string>
#include <vector>
// What a Battle Royale match looks like, from RoyaleView alone (royale.hpp): its words, the circles on the map and the
// wall in the world. The viewer only paints what this gives it.
namespace bf {
inline std::string royaleClock(float seconds){
    const int s=std::max(0,int(std::ceil(seconds)));return std::to_string(s/60)+(s%60<10?":0":":")+std::to_string(s%60);
}
inline std::string royalePlace(int place){
    const char* end=place%100>=11&&place%100<=13?"th":place%10==1?"st":place%10==2?"nd":place%10==3?"rd":"th";
    return std::to_string(place)+end;
}
struct RoyaleWords {std::string alive,circle,notice,hint;bool danger=false;};
// place: the local player's, 0 while he lives; outside: he is past the circle and it hurts.
inline RoyaleWords royaleWords(const RoyaleView& v,int place,bool outside,const std::string& winner,bool won,const std::string& watching,const std::string& kit={}){
    RoyaleWords w;w.alive=std::to_string(v.alive)+(v.alive==1?" player left":" players left");
    switch(v.phase){
        case RoyalePhase::Drop:w.circle="Find a weapon";break;
        case RoyalePhase::Wait:w.circle="The circle closes in "+royaleClock(v.remaining);break;
        case RoyalePhase::Shrink:w.circle="The circle is closing  "+royaleClock(v.remaining);break;
        case RoyalePhase::Closed:w.circle="No more safe ground";break;
        case RoyalePhase::Over:w.circle.clear();break;
    }
    if(v.phase==RoyalePhase::Over)w.notice=won?"You are the last one standing!":winner.empty()?"Nobody is left standing":winner+" is the last one standing";
    else if(place>0)w.notice="You came "+royalePlace(place)+" of "+std::to_string(v.players)+(watching.empty()?"":".  Watching "+watching);
    else if(outside){w.notice="You are outside the circle!";w.danger=true;}
    if(v.phase!=RoyalePhase::Over&&!kit.empty())w.hint="Use: take the "+kit+" kit";
    return w;
}
// A circle on the map: a ring of short bars, cut off at the map's edge by the map's own clip.
inline void royaleMapRing(GameplayMapFrame& frame,const SpawnMenuMap& map,const GameplayMapState& state,bool full,
        const RoyaleCircle& c,std::array<float,4> colour,float width){
    if(c.radius<=0)return;
    constexpr int pieces=72;std::array<V2,pieces> at;
    for(int i=0;i<pieces;++i){
        const float a=float(i)*6.2831853f/pieces;
        at[size_t(i)]=originalGameplayMapMarker(map,state,V3{c.centre.x+std::cos(a)*c.radius,0,c.centre.y+std::sin(a)*c.radius},full);
    }
    const float left=frame.clip[0]-8,top=frame.clip[1]-8,right=left+frame.clip[2]+16,bottom=top+frame.clip[3]+16;
    for(int i=0;i<pieces;++i){
        const V2 a=at[size_t(i)],b=at[size_t((i+1)%pieces)];
        if((a.x<left&&b.x<left)||(a.x>right&&b.x>right)||(a.y<top&&b.y<top)||(a.y>bottom&&b.y>bottom))continue;
        const V2 along=b-a;const float length=std::sqrt(along.x*along.x+along.y*along.y);if(length<.01f)continue;
        const V2 side=V2{-along.y,along.x}*(width*.5f/length);
        GameplayMapDraw d;d.corners={a-side,b-side,b+side,a+side};d.uv={V2{0,0},V2{1,0},V2{1,1},V2{0,1}};d.rgba=colour;
        frame.draws.push_back(std::move(d));
    }
}
// The wall round the safe ground: a see-through curtain, brightest at its foot, that stands on the land. Only the
// part within sight of the eye, in world coordinates, as triangles for the caller's own vertices.
struct RoyaleWallPoint {simd::float3 at;float strength;};
inline std::vector<RoyaleWallPoint> royaleWall(const RoyaleCircle& c,simd::float3 eye,float sight,double clock,
        const std::function<float(float,float)>& ground){
    std::vector<RoyaleWallPoint> out;if(c.radius<.5f)return out;
    const int pieces=std::clamp(int(c.radius*6.2831853f/10),24,256);
    struct Column {simd::float3 foot;float height;bool seen;};std::vector<Column> columns(size_t(pieces)+1);
    for(int i=0;i<=pieces;++i){
        const float a=float(i%pieces)*6.2831853f/float(pieces);const float x=c.centre.x+std::cos(a)*c.radius,z=c.centre.y+std::sin(a)*c.radius;
        const float dx=x-eye.x,dz=z-eye.z;const bool seen=dx*dx+dz*dz<sight*sight;
        columns[size_t(i)]={simd::float3{x,seen?ground(x,z)-1:0,z},90+6*std::sin(float(clock)*.8f+a*9),seen};
    }
    const std::array<std::pair<float,float>,4> bands{{{0.f,.62f},{.06f,.34f},{.4f,.2f},{1.f,0.f}}};
    for(int i=0;i<pieces;++i){
        const auto& l=columns[size_t(i)];const auto& r=columns[size_t(i)+1];if(!l.seen||!r.seen)continue;
        for(size_t b=0;b+1<bands.size();++b){
            const auto point=[&](const Column& side,size_t n){return RoyaleWallPoint{side.foot+simd::float3{0,side.height*bands[n].first,0},bands[n].second};};
            const auto lb=point(l,b),rb=point(r,b),lt=point(l,b+1),rt=point(r,b+1);
            out.insert(out.end(),{lb,rb,rt,lb,rt,lt});
        }
    }
    return out;
}
}
