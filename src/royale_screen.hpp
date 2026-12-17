// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gameplay_map.hpp"
#include "royale.hpp"
#include "spawn_menu.hpp"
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
// What the screen has to know of the player at this machine.
struct RoyaleMe {
    int place=0;                  // the place he finished in, 0 while he lives
    bool alive=true;
    simd::float2 at={0,0};
    int kills=0;
    bool aboard=false,mayJump=false,falling=false; // still in the plane, its door open, through the air
    bool outside(const RoyaleView& v)const{return alive&&v.hurt>0&&v.phase>=RoyalePhase::Wait&&v.phase!=RoyalePhase::Over&&!v.circle.holds(at);}
    // Metres he still has to go to be where the next circle will be.
    float toSafety(const RoyaleView& v)const{
        const auto& c=v.announced&&!v.last?v.next:v.circle;return v.phase<RoyalePhase::Wait?0:std::max(0.f,simd::distance(at,c.centre)-c.radius);
    }
};
struct RoyaleWords {std::string alive,notice,hint;bool danger=false;};
inline RoyaleWords royaleWords(const RoyaleView& v,const RoyaleMe& me,const std::string& winner,bool won,const std::string& watching,const std::string& kit={},int around=0){
    RoyaleWords w;w.alive=std::to_string(v.alive)+(v.alive==1?" player left":" players left");
    if(v.aboard>0&&v.phase<RoyalePhase::Wait)w.alive+="     "+std::to_string(v.aboard)+" in the plane";
    if(me.kills>0)w.alive+="     "+std::to_string(me.kills)+(me.kills==1?" kill":" kills");
    if(v.phase==RoyalePhase::Over)w.notice=won?"You are the last one standing!":winner.empty()?"Nobody is left standing":winner+" is the last one standing";
    else if(me.place>0)w.notice="You came "+royalePlace(me.place)+" of "+std::to_string(v.players)+(watching.empty()?"":".  Watching "+watching);
    else if(me.outside(v)){w.notice="You are outside the blue wall!  Safe ground: "+std::to_string(int(std::ceil(me.toSafety(v))))+" m";w.danger=true;}
    else if(me.aboard)w.notice=me.mayJump?"":"You can jump in a moment";
    else if(me.falling)w.notice="";
    else if(v.phase<RoyalePhase::Wait){if(v.phase==RoyalePhase::Flight||v.lasts-v.remaining<8)w.notice="Look for weapons inside the buildings.  No circle yet";}
    else if(v.phase==RoyalePhase::Wait){ // for a moment when it is news, and again when it gets urgent
        if(v.lasts-v.remaining<7)w.notice=(v.last?"This is the last circle.  It closes completely in ":"The white circle on the map is safe.  The wall moves in ")+royaleClock(v.remaining);
        else if(v.remaining<=10)w.notice="The wall moves in "+std::to_string(int(std::ceil(v.remaining)));
    }else if(v.phase==RoyalePhase::Shrink&&v.lasts-v.remaining<6)w.notice=v.last?"The last circle is closing!":"The wall is moving!  It stops in "+royaleClock(v.remaining);
    if(me.mayJump)w.hint="Use or Jump: leave the plane";
    else if(me.falling)w.hint="Look where you want to land.   Jump: open the parachute";
    else if(v.phase!=RoyalePhase::Over&&!kit.empty())w.hint="Use: take "+kit+(around>1?"          Kit or Tab: all "+std::to_string(around)+" things here":"");
    return w;
}
// The zone's own clock, under the small map or beside the open one: what the wall does next, when and for how long, and
// how far it is to safe ground. 800 by 600 units like every other part of the game's HUD.
inline std::vector<SpawnMenuDraw> royalePanel(const RoyaleView& v,const RoyaleMe& me,const std::array<float,4>& map,const std::string& font){
    std::vector<SpawnMenuDraw> out;if(v.phase==RoyalePhase::Over)return out;
    const bool open=map[2]>300,closed=v.phase==RoyalePhase::Closed,moving=v.phase==RoyalePhase::Shrink;
    const float width=175,x=open?map[0]-width-4:map[0]+map[2]-width,y=open?map[1]:map[1]+map[3]+3;
    const auto box=[&](float l,float t,float w,float h,std::array<float,4> colour){
        SpawnMenuDraw d;d.rectangle={l,t,w,h};d.rgba=colour;out.push_back(std::move(d));
    };
    const auto row=[&](float t,const std::string& first,const std::string& last,std::array<float,4> colour){
        for(const auto* words:{&first,&last}){
            if(words->empty())continue;
            SpawnMenuDraw d;d.kind=SpawnMenuDraw::Kind::Text;d.rectangle={x+6,t,width-12,16};d.style=words==&first?"Style":"RightAlignedStyle";
            d.font=font;d.textOutline=true;d.rgba=colour;d.text=*words;out.push_back(std::move(d));
        }
    };
    const std::array<float,4> white{1,1,1,1},grey{.8f,.85f,.9f,1},blue{.45f,.75f,1,1};
    const bool flight=v.phase==RoyalePhase::Flight,loot=v.phase==RoyalePhase::Loot;
    box(x,y,width,closed?21:flight||loot?50:67,{.03f,.05f,.07f,.72f});
    if(closed){row(y+2,"The zone has closed","",{1,.35f,.25f,1});return out;}
    row(y+2,flight?"Last jump in":loot?"First circle in":v.last?moving?"Last circle closing":"Last circle closes":moving?"Wall is moving":"Wall moves in",royaleClock(v.remaining),moving?blue:white);
    // Waiting, the time left runs out; moving, the wall comes in from the side.
    const float part=std::clamp(v.remaining/std::max(.01f,v.lasts),0.f,1.f);
    box(x+6,y+21,width-12,5,{1,1,1,.22f});
    box(x+6,y+21,(width-12)*(moving?1-part:part),5,moving?std::array<float,4>{.25f,.6f,1,1}:white);
    // The first stage is for the weapons, each circle is one more.
    const std::string stages="/"+std::to_string(v.stages+1);
    if(flight||loot){row(y+31,"Stage 1"+stages,flight?"jump":"loot",grey);return out;}
    row(y+31,"Stage "+std::to_string(v.stage+1)+stages,moving?"":"takes "+royaleClock(v.shrink),grey);
    if(!me.alive)return out;
    const float far=me.toSafety(v);
    if(far>0)row(y+48,"Safe zone",std::to_string(int(std::ceil(far)))+" m",me.outside(v)?std::array<float,4>{1,.35f,.25f,1}:std::array<float,4>{1,.72f,.3f,1});
    else row(y+48,"You are in the safe zone","",{.6f,.95f,.55f,1});
    return out;
}
// Where a place in the world is on the map as it is drawn now, also past its edge (the game's own markers stop there).
inline V2 royaleMapPoint(const SpawnMenuMap& map,const GameplayMapState& state,bool full,simd::float2 p){
    float x=p.x/float(map.mapSize),z=p.y/float(map.mapSize);
    if(map.battleArea){x=(p.x-map.areaMinimum.x)/map.areaSize.x;z=(p.y-map.areaMinimum.y)/map.areaSize.y;}
    const V2 now={map.mapCenter.x*(1-map.expansion)+.5f*map.expansion,map.mapCenter.y*(1-map.expansion)+.5f*map.expansion};
    return map.mapToScreen(V2{x,full?1-z:-z}-(originalGameplayMapCenter(map,state,full)-now));
}
// The zone on the map: blue over the ground that is lost, the wall itself, the circle to come in white, and a line to it
// for whoever is not inside it yet.
inline void royaleMapZone(GameplayMapFrame& frame,const SpawnMenuMap& map,const GameplayMapState& state,bool full,const RoyaleView& v,const RoyaleMe& me){
    if(v.phase==RoyalePhase::Over||(map.expansion>.03f&&map.expansion<.97f))return; // not while it opens
    const float left=frame.clip[0],top=frame.clip[1],right=left+frame.clip[2],bottom=top+frame.clip[3];
    const size_t under=map.expansion<.1f&&!frame.draws.empty()?frame.draws.size()-1:frame.draws.size(); // the frame goes last
    std::vector<GameplayMapDraw> zone;
    const auto quad=[&](V2 a,V2 b,V2 c,V2 d,std::array<float,4> colour){
        if(std::max({a.x,b.x,c.x,d.x})<left||std::min({a.x,b.x,c.x,d.x})>right||std::max({a.y,b.y,c.y,d.y})<top||std::min({a.y,b.y,c.y,d.y})>bottom)return;
        GameplayMapDraw q;q.corners={a,b,c,d};q.uv={V2{0,0},V2{1,0},V2{1,1},V2{0,1}};q.rgba=colour;q.solid=true;zone.push_back(std::move(q));
    };
    const auto line=[&](V2 a,V2 b,float width,std::array<float,4> colour){
        const V2 along=b-a;const float length=std::sqrt(along.x*along.x+along.y*along.y);if(length<.01f)return;
        const V2 side=V2{-along.y,along.x}*(width*.5f/length),more=along*(std::min(.3f*width,length)/length);
        quad(a-side-more,b-side+more,b+side+more,a+side-more,colour);
    };
    constexpr int pieces=96;
    const auto place=[&](const RoyaleCircle& c,float radius,int i){
        const float a=float(i%pieces)*6.2831853f/pieces;
        return royaleMapPoint(map,state,full,c.centre+simd::float2{std::cos(a),std::sin(a)}*radius);
    };
    const auto ring=[&](const RoyaleCircle& c,float width,std::array<float,4> colour){
        if(c.radius>.5f)for(int i=0;i<pieces;++i)line(place(c,c.radius,i),place(c,c.radius,i+1),width,colour);
    };
    if(v.phase==RoyalePhase::Flight){ // the way behind the plane thin, the way ahead bright, and the plane on it
        const auto at=v.flight.at(v.flown),way=simd::normalize(v.flight.velocity());
        const auto spot=[&](simd::float2 p){return royaleMapPoint(map,state,full,p);};
        const float k=full?1.f:.8f;const V2 here=spot(at),ahead=spot(at+way*100)-here;
        line(spot(v.flight.from),here,1.2f*k,{1,1,1,.35f});line(here,spot(v.flight.at(v.flight.closes)),2.4f*k,{1,.85f,.35f,1});
        const float size=std::sqrt(ahead.x*ahead.x+ahead.y*ahead.y);
        if(size>.01f){const V2 nose=ahead*(1/size),wing={-nose.y,nose.x};
            line(here-nose*(9*k),here+nose*(9*k),3.2f*k,{1,1,1,1});line(here-wing*(10*k)+nose*(2*k),here+wing*(10*k)+nose*(2*k),3.2f*k,{1,1,1,1});
            line(here-wing*(4*k)-nose*(8*k),here+wing*(4*k)-nose*(8*k),2.4f*k,{1,1,1,1});}
    }
    if(v.phase>=RoyalePhase::Wait){
        const float world=float(map.mapSize);
        for(int i=0;i<pieces;++i)quad(place(v.circle,v.circle.radius,i),place(v.circle,v.circle.radius,i+1),
            place(v.circle,v.circle.radius+world*2,i+1),place(v.circle,v.circle.radius+world*2,i),{.15f,.4f,1,.3f});
        ring(v.circle,full?3.2f:2.4f,{.3f,.62f,1,1});
        if(v.last){ // where it ends: to be found on the map also when there is no circle any more
            const V2 at=royaleMapPoint(map,state,full,v.circle.centre);const float k=full?1.f:.8f;
            for(const float s:{1.f,-1.f})line(at-V2{5*k,5*k*s},at+V2{5*k,5*k*s},2.2f*k,{1,1,1,1});
            for(int i=0;i<12;++i){
                const auto dot=[&](int n){const float a=float(n)*6.2831853f/12;return at+V2{std::cos(a),std::sin(a)}*(9*k);};
                if(v.circle.radius<12)line(dot(i),dot(i+1),2.f*k,{.3f,.62f,1,1});
            }
        }
        if(v.announced&&!v.last){
            ring(v.next,full?2.4f:2.f,{1,1,1,1});
            if(me.alive&&me.toSafety(v)>0&&v.next.radius>=0){
                const auto away=me.at-v.next.centre;const float far=simd::length(away);
                if(far>.1f)line(royaleMapPoint(map,state,full,me.at),royaleMapPoint(map,state,full,v.next.centre+away*(v.next.radius/far)),full?1.6f:1.3f,{1,1,1,.85f});
            }
        }
    }
    frame.draws.insert(frame.draws.begin()+std::ptrdiff_t(under),zone.begin(),zone.end());
}
// The wall round the safe ground: a see-through curtain as high as a hill, brightest at its foot, that stands on the
// land. One sees it from anywhere on the map, through any fog: what is further than reach (where the picture ends) is
// drawn at that distance instead, in the same direction, so that nothing in the picture stands behind it.
// World coordinates, as triangles for the caller's own vertices.
struct RoyaleWallPoint {simd::float3 at;float strength;};
inline std::vector<RoyaleWallPoint> royaleWall(const RoyaleCircle& c,simd::float3 eye,float reach,double clock,
        const std::function<float(float,float)>& ground){
    std::vector<RoyaleWallPoint> out;if(c.radius<.5f)return out;
    constexpr float high=420;
    const int pieces=std::clamp(int(c.radius*6.2831853f/10),24,256);
    const std::array<std::pair<float,float>,6> bands{{{0.f,.6f},{.015f,.36f},{.1f,.26f},{.3f,.17f},{.65f,.08f},{1.f,0.f}}};
    const auto seen=[&](simd::float3 p){const auto way=p-eye;const float far=simd::length(way);return far>reach?eye+way*(reach/far):p;};
    std::vector<std::array<simd::float3,6>> columns(size_t(pieces)+1);
    // Low walls look right for small circles: never much higher than they are wide.
    const float height=std::min(high,60+c.radius*1.5f);
    for(int i=0;i<=pieces;++i){
        const float a=float(i%pieces)*6.2831853f/float(pieces);const float x=c.centre.x+std::cos(a)*c.radius,z=c.centre.y+std::sin(a)*c.radius;
        const simd::float3 foot{x,ground(x,z)-1,z};const float up=height*(1+.05f*std::sin(float(clock)*.8f+a*9));
        for(size_t b=0;b<bands.size();++b)columns[size_t(i)][b]=seen(foot+simd::float3{0,up*bands[b].first,0});
    }
    for(int i=0;i<pieces;++i){
        const auto& l=columns[size_t(i)];const auto& r=columns[size_t(i)+1];
        for(size_t b=0;b+1<bands.size();++b){
            const RoyaleWallPoint lb{l[b],bands[b].second},rb{r[b],bands[b].second},lt{l[b+1],bands[b+1].second},rt{r[b+1],bands[b+1].second};
            out.insert(out.end(),{lb,rb,rt,lb,rt,lt});
        }
    }
    return out;
}
}
