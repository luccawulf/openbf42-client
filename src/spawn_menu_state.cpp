// SPDX-License-Identifier: GPL-3.0-or-later
#include "spawn_menu_state.hpp"
#include "combat_area.hpp"
#include "binary.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#pragma STDC FP_CONTRACT OFF

namespace bf {
void SpawnMenuMap::configureWorld(int worldSize,const CombatAreaSettings& area){
    // MenuMapNode::onPaint reads Game's active-area enable and rectangle
    // through +0xbc/+0xc4. The projection already supports it; bind the same
    // authored settings used by combat-area damage and radio grid messages.
    demand(worldSize>0,"Invalid minimap world size");
    demand(!area.useActiveArea||(area.size.x>0&&area.size.y>0),"Invalid minimap active area");
    mapSize=worldSize;battleArea=area.useActiveArea;areaMinimum=area.minimum;areaSize=area.size;
}
V3 originalSpawnMenuCentroid(const std::vector<SpawnMenuCentroidPoint>& points){
    V3 sum={0,0,0};int count=0;
    for(const auto& p:points)if(!p.armorCritical){sum+=p.position;++count;}
    if(count>1)sum*=1.f/float(count);
    return sum;
}
void SpawnMenuMap::updateExpansion(float dt,bool fullscreen){
    float decay=float(std::exp(double(float(-9.f*dt))));
    expansion=std::fma(float(fullscreen)-expansion,1.f-decay,expansion);
}
void SpawnMenuMap::updateAngle(V3 viewForward,bool playerAlive,bool staticMap){
    constexpr float pi=3.1415927410125732f,twoPi=6.2831854820251465f;
    auto wrap=[](float radians){
        float turns=radians/twoPi;
        float nearest=float(std::floor(double(.5f+turns)));
        return pi*(2.f*(turns-nearest));
    };
    float first,second;
    if(staticMap){first=second=wrap(mapAngle);}
    else {
        float target=wrap(float(std::atan2(double(viewForward.x),double(viewForward.z))));
        float alternative=target>0?target-twoPi:twoPi+target;
        float rest=1.f-expansion;
        first=wrap(float(target*rest)-mapAngle);
        second=wrap(float(alternative*rest)-mapAngle);
        if(!playerAlive&&expansion<.8f)first=second=0;
    }
    mapAngle+=std::fabs(first)<std::fabs(second)?first:second;
}
void SpawnMenuMap::updateZoom(float dt,float zoomLevel){
    float target=.5f+zoomLevel;
    if(std::fabs(zoomExponent-target)<.01f)zoomExponent=target;
    else zoomExponent=std::fma(target-zoomExponent,1.f-float(std::exp(double(float(-6.f*dt)))),zoomExponent);
}
void SpawnMenuMap::setCameraCenter(V3 camera){
    if(battleArea)mapCenter=V2{(camera.x-areaMinimum.x)*(1.f/areaSize.x),-(camera.z-areaMinimum.y)*(1.f/areaSize.y)};
    else {float inv=1.f/float(mapSize);mapCenter=V2{camera.x*inv,-camera.z*inv};}
}
V2 SpawnMenuMap::position() const {
    float rest=1.f-expansion;
    return V2{400.f+std::fma(-120.f,expansion,(compactPosition.x-400.f)*rest)+horizontalOffset(),
              300.f+std::fma(-270.f,expansion,(compactPosition.y-300.f)*rest)};
}
V2 SpawnMenuMap::size() const {
    float s=std::fma(512.f,expansion,compactSide*(1.f-expansion));
    return V2{s,s};
}
V2 SpawnMenuMap::worldToMap(V3 point) const {
    float inv=1.f/float(mapSize),x=point.x,z=point.z;
    if(battleArea){
        x=(float(mapSize)/areaSize.x)*(x-areaMinimum.x);
        z=(float(mapSize)/areaSize.y)*(z-areaMinimum.y);
    }
    x*=inv;z*=inv;
    return V2{x-float(std::floor(double(x))),-z-float(std::floor(double(-z)))};
}
namespace {
float zoom(const SpawnMenuMap& map){
    return float(std::pow(2.299999952316284,double(map.zoomExponent*(1.f-map.expansion))));
}
V2 center(const SpawnMenuMap& map){
    float rest=1.f-map.expansion,half=.5f*map.expansion;
    return V2{std::fma(map.mapCenter.x,rest,half),std::fma(map.mapCenter.y,rest,half)};
}
}
std::optional<V2> SpawnMenuMap::screenToMap(V2 screen) const {
    V2 extent=size(),half=.5f*extent,d=screen-(position()+half);
    if(!(std::fabs(d.x)<half.x&&std::fabs(d.y)<half.y))return {};
    return screenToMapUnclipped(screen);
}
V2 SpawnMenuMap::screenToMapUnclipped(V2 screen) const {
    V2 extent=size(),d=screen-(position()+.5f*extent);
    double angle=std::clamp(-double(mapAngle),-1000.,1000.);
    float c=float(std::cos(angle)),s=float(std::sin(angle)),scale=zoom(*this);
    float w=scale*extent.x,h=scale*extent.y;V2 mid=center(*this);
    return V2{std::fma(d.y,s/h,std::fma(d.x,c/w,mid.x)),
              std::fma(d.y,c/h,std::fma(d.x,-s/w,mid.y))};
}
V2 SpawnMenuMap::mapToScreen(V2 uv) const {
    double angle=std::clamp(-double(mapAngle),-1000.,1000.);
    float c=float(std::cos(angle)),s=float(std::sin(angle));
    V2 extent=size(),d=uv-center(*this);float scale=zoom(*this);
    return position()+.5f*extent+V2{std::fma(c,d.x,-s*d.y)*(scale*extent.x),
                                  std::fma(s,d.x,c*d.y)*(scale*extent.y)};
}
V2 SpawnMenuMap::fullMapMarkerScreen(V3 point) const {
    float inv=1.f/float(mapSize),x=point.x,z=point.z;
    if(battleArea){x=(float(mapSize)/areaSize.x)*(x-areaMinimum.x);z=(float(mapSize)/areaSize.y)*(z-areaMinimum.y);}
    V2 mid=center(*this);
    V2 offset={std::fma(x,inv,-mid.x),std::fma(-z,inv,-mid.y)};
    offset.x=std::clamp(offset.x,-.49f,.49f);
    offset.y=std::clamp(offset.y,-1.49f,-.51f);
    offset.x-=float(std::floor(double(.5f+offset.x)));
    offset.y-=float(std::floor(double(.5f+offset.y)));
    float angle=std::clamp(mapAngle,-1000.f,1000.f),c=std::cos(angle),s=std::sin(angle),scale=zoom(*this);
    V2 extent=size(),pos=position();
    float xx=(extent.x*c)*scale,xy=(extent.y*s)*scale;
    float yx=(extent.x*-s)*scale,yy=(extent.y*c)*scale;
    float cx=std::fma(.5f,extent.x,pos.x),cy=std::fma(.5f,extent.y,pos.y);
    // paintObject makes the 16-pixel quad around this center.
    return V2{std::fma(xy,offset.y,std::fma(xx,offset.x,cx-8.f))+8.f,
              std::fma(yy,offset.y,std::fma(yx,offset.x,cy-8.f))+8.f};
}
bool SpawnMenuState::activate(bool next){
    if(next==visible||(next&&(scoreboard||mapVote)))return false;
    visible=next;return true;
}
bool SpawnMenuState::requestTeam(int next,int current){
    if(next==current)return false;
    ++teamChanges;submittedGroup=0;candidateGroup=0;return true;
}
bool SpawnMenuState::click(V2 screen,int button,const SpawnMenuPlayerView& player,
    const std::vector<SpawnMenuGroup>& groups,const SpawnMenuMap& map){
    if(!visible||button!=1||scoreboard||mapVote)return false;
    auto point=map.screenToMap(screen);
    if(!point){if(!player.alive){playerKit=gameKit;gameKit=selectedKit;}return false;}
    float nearest=std::numeric_limits<float>::max();
    for(const auto& group:groups)if(group.team==player.team&&group.active){
        V2 d=*point-map.worldToMap(group.position);
        float squared=std::fma(d.x,d.x,d.y*d.y);
        if(squared<.02250000089406967f&&squared<nearest){nearest=squared;candidateGroup=group.id;}
    }
    if(!player.alive)playerKit=gameKit=selectedKit;
    chosenGroup=candidateGroup;
    return true;
}
std::optional<int> SpawnMenuState::confirm(bool alive){
    manuallyClosed=false;activate(false);
    if(alive)return {};
    gameKit=selectedKit;playerKit=gameKit;
    candidateGroup=chosenGroup;submittedGroup=chosenGroup;
    return chosenGroup;
}
void SpawnMenuState::close(){manuallyClosed=true;activate(false);autoOpenPending=false;}
std::optional<int> SpawnMenuState::enter(bool alive){
    if(visible&&!alive)return confirm(false);
    activate(!visible);return {};
}
void SpawnMenuState::update(float dt,const SpawnMenuPlayerView& player,const std::vector<SpawnMenuGroup>& groups){
    if(player.alive){
        if(!wasAlive){
            autoOpenPending=false;showSpawnText=false;teamChanges=0;
            lostSpawnPoint=false;lostPointElapsed=0;
        }
        manuallyClosed=false;wasAlive=true;return;
    }
    if(wasAlive){autoOpenPending=true;autoOpenDelay=5.f;wasAlive=false;}
    showSpawnText=!lostSpawnPoint;
    for(const auto& group:groups)if(chosenGroup!=0&&group.id==chosenGroup){
        if(group.team!=player.team&&!lostSpawnPoint&&!manuallyClosed){
            activate(true);lostSpawnPoint=true;submittedGroup=0;
        }
        break;
    }
    if(autoOpenPending&&autoOpenDelay<0&&player.requestedGroup==0){
        autoOpenDelay=0;autoOpenPending=false;activate(true);
    }else if(autoOpenDelay>=0&&player.gameState!=4){autoOpenDelay-=dt;}
}
void SpawnMenuState::updateLostPointTimeout(float dt){
    if(lostSpawnPoint){
        lostPointElapsed+=dt;
        if(lostPointElapsed>=5.f){lostPointElapsed=0;lostSpawnPoint=false;}
    }
}
const char* SpawnMenuState::spawnTextKey(const SpawnMenuPlayerView& player) const {
    return player.requestedGroup!=0&&submittedGroup!=0?
        "RESPAWN_SPAWN_POINT_SELECTED":"RESPAWN_SPAWN_POINT_NOT_SELECTED";
}
const char* SpawnMenuState::countdownKey(int gameState){return gameState==3?"TIME_TO_START":"TIME_TO_SPAWN";}
int SpawnMenuState::countdown(float remaining){return int(remaining);}
}
