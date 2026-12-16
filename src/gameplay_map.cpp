// SPDX-License-Identifier: GPL-3.0-or-later
#include "gameplay_map.hpp"
#include "frame_share.hpp"
#include "spawn_menu.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#pragma STDC FP_CONTRACT OFF

namespace bf {
namespace {
struct Limits {float minY,maxY,minX,maxX,iconMin,iconMax;};
Limits limits(int level){
    // MenuMapNode::setZoom 0x554c10, immediate stores independent of smoothed zoom.
    if(level==0)return {-.65f,-.33f,.35f,.66f,-.31f,.31f};
    if(level==2)return {-.91f,-.07f,.07f,.93f,-.06f,.06f};
    return {-.85f,-.14f,.14f,.86f,-.14f,.14f};
}
V2 rawCenter(const SpawnMenuMap& m){float rest=1.f-m.expansion,half=.5f*m.expansion;return {std::fma(m.mapCenter.x,rest,half),std::fma(m.mapCenter.y,rest,half)};}
V2 markerOffset(const SpawnMenuMap& m,const GameplayMapState& state,V3 p,bool full,bool local){
    V2 mid=originalGameplayMapCenter(m,state,full);float inv=1.f/float(m.mapSize),x=p.x,z=p.z;
    if(m.battleArea){x=(float(m.mapSize)/m.areaSize.x)*(x-m.areaMinimum.x);z=(float(m.mapSize)/m.areaSize.y)*(z-m.areaMinimum.y);}
    V2 d={std::fma(x,inv,-mid.x),std::fma(-z,inv,-mid.y)};
    if(full){d.x=std::clamp(d.x,-.49f,.49f);d.y=std::clamp(d.y,-1.49f,-.51f);}
    else if(local){auto l=limits(state.zoomLevel);d.x=std::clamp(d.x,l.iconMin,l.iconMax);d.y=std::clamp(d.y,l.iconMin,l.iconMax);}
    // onPaint already clamps the center before getIconPos/translateIconPos.
    // Their additional fabs(center)-bound corrections therefore do not run.
    d.x-=float(std::floor(double(.5f+d.x)));d.y-=float(std::floor(double(.5f+d.y)));
    return d;
}
V2 markerCenter(const SpawnMenuMap& m,V2 offset,float side){
    float angle=std::clamp(m.mapAngle,-1000.f,1000.f);
    float c=float(std::cos(double(angle))),s=float(std::sin(double(angle)));
    float scale=float(std::pow(2.299999952316284,double(m.zoomExponent*(1.f-m.expansion))));
    V2 extent=m.size(),pos=m.position();float half=.5f*side;
    float xx=(extent.x*c)*scale,xy=(extent.y*s)*scale,yx=(extent.x*-s)*scale,yy=(extent.y*c)*scale;
    float cx=std::fma(.5f,extent.x,pos.x),cy=std::fma(.5f,extent.y,pos.y);
    return {std::fma(xy,offset.y,std::fma(xx,offset.x,cx-half))+half,
            std::fma(yy,offset.y,std::fma(yx,offset.x,cy-half))+half};
}
std::array<V2,4> rectangle(V2 p,V2 s){return {p,p+V2{s.x,0},p+s,p+V2{0,s.y}};}
void icon(GameplayMapFrame& frame,const SpawnMenuMap& m,const GameplayMapState& state,
          const std::string& texture,V3 position,float side,float angle,
          std::array<float,4> rgba,bool full,bool local=false){
    if(texture.empty()||side<=0)return;
    V2 center=markerCenter(m,markerOffset(m,state,position,full,local),side);
    auto corners=rectangle(center-V2{.5f*side,.5f*side},V2{side,side});
    float c=float(std::cos(double(angle))),s=float(std::sin(double(angle)));
    for(auto& p:corners){V2 d=p-center;
        // PaintData::rotateZ 0x52e3a4 uses the original clockwise-screen sign.
        p={std::fma(c,d.x,float(s*d.y))+center.x,std::fma(-s,d.x,float(c*d.y))+center.y};
    }
    frame.draws.push_back({corners,rectangle(V2{0,0},V2{1,1}),rgba,texture,false});
}
// Clip every marker and the map image to the same four edges. Interpolate
// texture coordinates when a polygon crosses a compass edge.
void clipMapDiamond(GameplayMapFrame& frame,V2 position,float side){
    struct Vertex {V2 position,uv;};
    const float half=side*.5f;const V2 center=position+V2{half,half};
    auto source=std::move(frame.draws);frame.draws.clear();
    for(const auto& draw:source){
        std::vector<Vertex> poly;
        for(size_t i=0;i<4;++i)poly.push_back({draw.corners[i],draw.uv[i]});
        for(V2 normal:{V2{1,1},V2{1,-1},V2{-1,1},V2{-1,-1}}){
            if(poly.empty())break;
            std::vector<Vertex> clipped;
            auto previous=poly.back();auto distance=[&](V2 p){return half-simd_dot(p-center,normal);};
            float before=distance(previous.position);
            for(const auto& current:poly){
                float after=distance(current.position);
                if((before<0)!=(after<0)){
                    const float t=before/(before-after);
                    clipped.push_back({previous.position+t*(current.position-previous.position),
                                       previous.uv+t*(current.uv-previous.uv)});
                }
                if(after>=0)clipped.push_back(current);
                previous=current;before=after;
            }
            poly=std::move(clipped);
        }
        if(poly.size()==4){
            auto cropped=draw;
            for(size_t j=0;j<4;++j){cropped.corners[j]=poly[j].position;cropped.uv[j]=poly[j].uv;}
            frame.draws.push_back(std::move(cropped));
        }else for(size_t i=1;i+1<poly.size();++i){
            auto triangle=draw;
            const std::array<size_t,4> indices={0,i,i+1,i+1};
            for(size_t j=0;j<4;++j){triangle.corners[j]=poly[indices[j]].position;triangle.uv[j]=poly[indices[j]].uv;}
            frame.draws.push_back(std::move(triangle));
        }
    }
}
float angleOf(V3 forward){return float(std::atan2(double(forward.x),double(forward.z)));}
std::array<float,4> teamColor(int team,float alpha){
    return team==1?std::array<float,4>{.9960939884185791f,.31640625f,.31640625f,alpha}:
                   std::array<float,4>{.296875f,.4960938096046448f,.9960939884185791f,alpha};
}
}
void GameplayMapState::toggleFullscreen(bool modalMapLock){fullscreen=modalMapLock?true:!fullscreen;}
void GameplayMapState::toggleZoom(){zoomLevel=(zoomLevel+1)%3;}
void GameplayMapState::update(SpawnMenuMap& map,float dt,V3 position,V3 forward,bool alive,bool spawn,bool staticMap) const {
    map.setCameraCenter(position);map.updateExpansion(dt,expanded(spawn));
    map.updateAngle(forward,alive,staticMap);map.updateZoom(dt,float(zoomLevel));
}
GameplayMapProfile GameplayMapProfile::load(Vfs& v,const std::string& levelPrefix){
    auto asset=[&](const char* name){return SpawnMenuProfile::textureAsset(v,name,levelPrefix);};
    GameplayMapProfile out;out.border=asset("Minimap/Icon_mapbar_small.tga");
    if(v.contains("menu/compact-map-diamond.layout")){
        GameplayMapProfile::Diamond d{};
        std::istringstream in(v.text("menu/compact-map-diamond.layout"));std::string trailing;float x,y;
        demand(bool(in>>x>>y>>d.side>>d.textureSide>>d.frame)&&!(in>>trailing)&&
            std::isfinite(x)&&std::isfinite(y)&&d.side>0&&std::isfinite(d.textureSide)&&
            d.textureSide>=d.side&&v.contains(d.frame),"Invalid compact map diamond");
        d.position={x,y};out.diamond=d;
    }
    out.soldier=asset("Minimap/minimap_icon_soldier_16x16.tga");out.localRing=asset("Minimap/minimap_icon_ring_32x32.tga");
    auto optional=[&](const char* name){return SpawnMenuProfile::textureAsset(v,name,levelPrefix,false);};
    out.mine=optional("Minimap/minimap_icon_stationary_16x16.tga");
    out.medic=optional("Minimap/map_medic.tga");out.engineer=optional("Minimap/map_engineer.tga");
    out.scoutCamera=asset("Minimap/artillery_minimap_camview_128x128.tga");
    out.sonarSweep=asset("Submarine/sonar.tga");out.sonarDot=asset("Minimap/map_dot.tga");
    auto read=[&](const std::string& path){std::istringstream lines(v.text(path));std::string line;bool comment=false;
        while(std::getline(lines,line)){std::istringstream in(line);std::string command;in>>command;command=canonical(command);
            if(command=="beginrem"){comment=true;continue;}if(command=="endrem"){comment=false;continue;}
            if(comment||command.empty()||command=="rem")continue;
            demand(command!="run"&&command!="include"&&command!="if"&&command!="else"&&command!="endif",("Unsupported minimap script control flow: "+path).c_str());
            if(command=="game.setplayerblink"){
                std::array<float,2> phases;
                demand(bool(in>>phases[0]>>phases[1])&&std::isfinite(phases[0])&&std::isfinite(phases[1]),"Invalid player blink intervals");
                out.playerBlink=phases;
            }
            if(command=="game.setradioflashtime"){
                float cycles;
                demand(bool(in>>cycles)&&std::isfinite(cycles),"Invalid radio flash count");
                out.radioFlashCycles=cycles;
            }
            if(command=="game.setcamerablink"){std::array<float,2> value;demand(bool(in>>value[0]>>value[1]),"Invalid original camera blink declaration");out.cameraBlink=value;}
            if(command=="game.setsonarrotationspeed"){float value;demand(bool(in>>value)&&std::isfinite(value),"Invalid original sonar rotation declaration");out.sonarRotationSpeed=value;}
        }
    };
    read("bf1942/game/init/menu.con");if(!levelPrefix.empty()){auto prefix=canonical(levelPrefix);while(!prefix.empty()&&prefix.back()=='/')prefix.pop_back();read(prefix+"/menu/init.con");}
    return out;
}
std::vector<std::string> GameplayMapProfile::textures() const {
    std::vector<std::string> result{border,soldier,localRing,scoutCamera,sonarSweep,sonarDot};
    if(diamond)result.push_back(diamond->frame);
    for(const auto* marker:{&mine,&medic,&engineer})if(!marker->empty())result.push_back(*marker);
    return result;
}
bool GameplayMapPlayer::nearFriendlyMine()const{
    // MenuMapNode::onPaint 0x558864..0x5589b0. The distance is measured
    // from the current control object, including a passenger station.
    if(!alive||!hasControlObject||(onFoot&&kitType!=4))return false;
    const float radius=onFoot?15.f:30.f;
    for(const auto& point:friendlyMines)if(simd_distance(point,pose.columns[3].xyz)<=radius)return true;
    return false;
}
void GameplayMapRadioState::receive(const GameplayMapProfile& profile,int sender){
    if(!profile.radioFlashCycles)return;
    // Each call adds another entry to the original flash list. Only membership
    // is queried at paint time, so retaining the longest remaining entry is equivalent.
    const auto [i,added]=cyclesRemaining_.emplace(sender,*profile.radioFlashCycles);
    if(!added)i->second=std::max(i->second,*profile.radioFlashCycles);
}
void GameplayMapRadioState::advance(const GameplayMapProfile& profile,float seconds){
    if(!profile.playerBlink)return;
    elapsed_+=seconds;
    lit_=elapsed_<=(*profile.playerBlink)[0];
    if(lit_||elapsed_<=(*profile.playerBlink)[1])return;
    elapsed_=0;
    for(auto i=cyclesRemaining_.begin();i!=cyclesRemaining_.end();){
        i->second-=1.f;
        if(i->second<=0)i=cyclesRemaining_.erase(i);
        else ++i;
    }
}
void GameplayMapScoutState::advance(float seconds){
    demand(std::isfinite(seconds)&&seconds>=0,"Invalid scout-map update interval");clock_+=seconds;
}
std::vector<GameplayMapScoutIcon> GameplayMapScoutState::prepare(const GameplayMapProfile& profile,bool artillery,const std::vector<ArtilleryMapMarker>& markers){
    std::vector<GameplayMapScoutIcon> out;if(!artillery)return out;
    for(const auto& marker:markers){float alpha=1;
        if(marker.selected){
            demand(profile.cameraBlink.has_value(),"Original camera blink settings unresolved");
            // MenuMapNode::onPaint5598bc..559938: strict greater-than tests;
            // reset happens only after selecting this paint's visible alpha.
            alpha=clock_>(*profile.cameraBlink)[0]?.6000000238418579f:0.f;
            if(clock_>(*profile.cameraBlink)[0]&&clock_>(*profile.cameraBlink)[1])clock_=0;
        }
        out.push_back({marker.position,marker.forward,alpha});
    }return out;
}
GameplayMapRadarFrame GameplayMapRadarState::prepare(const GameplayMapProfile& profile,const VehicleRadarInput& input) {
    GameplayMapRadarFrame out;if(!input.enabled)return out;
    demand(profile.sonarRotationSpeed.has_value(),"Original sonar rotation speed unresolved");
    demand(bool(input.registeredPosition),"Radar requires its live ObjectManager position resolver");
    const float speed=frameStep(*profile.sonarRotationSpeed),decay=speed/3.1415927410125732f;
    angle_=std::abs(angle_)<6.2831854820251465f?angle_-speed:0.f;
    out.enabled=true;out.position=input.controlledPosition;out.angle=angle_;
    for(const auto& target:input.sensed) {
        const auto p=input.controlledPosition,q=target.position;
        if(target.id==input.controlledId||p.x==q.x||p.z==q.z)continue;
        const float dx=std::abs(p.x-q.x),dz=std::abs(p.z-q.z);
        float bearing=float(std::atan(double(((q.x<p.x&&p.z<q.z)||(p.x<q.x&&q.z<p.z))?dz/dx:dx/dz)));
        if(q.x<p.x&&p.z<q.z){}
        else if(p.x<q.x&&p.z<q.z)bearing+=1.5707963705062866f;
        else if(p.x<q.x&&q.z<p.z)bearing+=3.1415927410125732f;
        else bearing+=4.71238899230957f;
        const float sweep=std::abs(angle_);
        if(!(sweep<bearing+speed&&bearing-speed<sweep))continue;
        auto found=std::find_if(contacts_.begin(),contacts_.end(),[&](const auto& c){return c.id==target.id&&input.registeredPosition(c.id).has_value();});
        // Original existing contacts are not refreshed by another sweep hit.
        if(found==contacts_.end())contacts_.insert(contacts_.begin(),{target.id,1.f});
    }
    for(auto i=contacts_.begin();i!=contacts_.end();) {
        i->alpha-=decay;auto position=input.registeredPosition(i->id);
        if(i->alpha<=0||!position)i=contacts_.erase(i);
        else {out.contacts.push_back({*position,i->alpha});++i;}
    }
    return out;
}
V2 originalGameplayMapCenter(const SpawnMenuMap& map,const GameplayMapState& state,bool full){
    V2 center=rawCenter(map);if(!full){auto l=limits(state.zoomLevel);center.x=std::clamp(center.x,l.minX,l.maxX);center.y=std::clamp(center.y,l.minY,l.maxY);}return center;
}
V2 originalGameplayMapMarker(const SpawnMenuMap& map,const GameplayMapState& state,V3 p,bool full,bool local){return markerCenter(map,markerOffset(map,state,p,full,local),16);}
std::string originalVehicleMinimapIcon(const VehicleNode& node){
    if(node.type!="playercontrolobject")return {};
    const auto found=node.properties.find("setminimapicon");
    return found==node.properties.end()?"Minimap/minimap_icon_common_16x16.tga":found->second;
}
static bool vehicleMapCandidate(const GameplayMapPlayer& player,const GameplayMapVehicle& vehicle) {
    // Root, Armor, and host RenderView checks precede the seat enumeration.
    if(!player.hasControlObject||!vehicle.root||(vehicle.flags&1)||vehicle.destroyed||
       !vehicle.hitPoints||!(*vehicle.hitPoints>0))return false;
    if(player.vehicleViewDistance) {
        // Original distance0x8c33d8: Y product, X FMA, Z FMA, double sqrt.
        auto d=vehicle.pose.columns[3].xyz-player.pose.columns[3].xyz;
        float square=std::fma(d.z,d.z,std::fma(d.x,d.x,d.y*d.y));
        if(!(float(std::sqrt(double(square)))<=*player.vehicleViewDistance))return false;
    }
    return true;
}
bool originalEmptyVehicleMapAdmission(const GameplayMapPlayer& player,const GameplayMapVehicle& vehicle) {
    return !vehicle.occupied&&vehicleMapCandidate(player,vehicle)&&
        (!vehicle.menuVisibleForTeam||vehicle.menuVisibleForTeam==player.team)&&
        (!player.submarinePosition||vehicle.team==player.team);
}
GameplayMapFrame paintGameplayMap(const GameplayMapProfile& profile,const SpawnMapProfile& level,
    const SpawnMenuMap& sourceMap,const GameplayMapState& state,const GameplayMapPlayer& player,
    bool spawn,const std::vector<SpawnMenuGroup>& groups,int chosen,const std::vector<GameplayMapVehicle>& vehicles,
    const std::vector<GameplayMapScoutIcon>& scouts,const std::vector<GameplayMapInfantry>& otherInfantry,
    const GameplayMapRadarFrame& radar){
    GameplayMapFrame frame;if(!player.hasControlObject)return frame;
    auto map=sourceMap;
    if(profile.diamond){map.compactPosition=profile.diamond->position;map.compactSide=profile.diamond->side;}
    const bool full=state.expanded(spawn);V2 pos=map.position(),size=map.size();
    frame.clip={pos.x,pos.y,size.x,size.y};auto corners=rectangle(pos,size),uv=corners;
    V2 correction=originalGameplayMapCenter(map,state,full)-rawCenter(map);
    for(auto& p:uv)p=map.screenToMapUnclipped(p)+correction;
    frame.draws.push_back({corners,uv,{1,1,1,full?.8f:1.f},level.background,true});
    if(radar.enabled) {
        float side=128;
        if(map.zoomExponent!=1.5f&&!full)side*=.5f+float(state.zoomLevel);
        icon(frame,map,state,profile.sonarSweep,radar.position,side,radar.angle,{1,1,1,1},full);
    }
    V3 p=player.pose.columns[3].xyz,forward=player.pose.columns[2].xyz;
    // Local ring is queue 1 and exists for the free camera as well as a soldier.
    V3 ringForward=(forward.y==-1.f||forward.y==1.f)?player.pose.columns[1].xyz:forward;
    auto ringColor=player.team==1?std::array<float,4>{.8359379768371582f,.17578129470348358f,.17578129470348358f,1}:
                                  std::array<float,4>{.328125f,.5585938096046448f,.9140625f,1};
    ringColor[3]=spawn?.5f:1.f;
    icon(frame,map,state,profile.localRing,p,32,map.mapAngle-angleOf(ringForward),ringColor,full);
    auto playerColor=[&](int id,int team,float alpha){
        return state.radio.flashes(id)?std::array<float,4>{1,1,0,1}:teamColor(team,alpha);
    };
    // A remote teammate in a station shares queue 2 with empty PCOs. The
    // seat walk at 0x557768..0x5578fc replaces the initial team's visibility.
    for(const auto& vehicle:vehicles) {
        const bool friendlyCrew=vehicle.occupied&&vehicle.remoteOccupantTeam==player.team;
        if(!(friendlyCrew?vehicleMapCandidate(player,vehicle):originalEmptyVehicleMapAdmission(player,vehicle)))continue;
        const auto color=friendlyCrew?playerColor(vehicle.iconPlayer,player.team,.9f):
            std::array<float,4>{.5742189884185791f,.5742189884185791f,.5742189884185791f,.9f};
        int side=vehicle.iconSize;
        if(map.zoomExponent!=1.5f&&!full)side=int(float(side)*(.5f+float(state.zoomLevel)));
        icon(frame,map,state,vehicle.icon,vehicle.pose.columns[3].xyz,float(side),
             map.mapAngle-angleOf(vehicle.pose.columns[2].xyz),
             color,full);
    }
    // MenuMapNode::onPaint 0x556ba4 substitutes an unrotated opposing
    // team flag before filtering ordinary infantry to the local team.
    auto carrier=[&](int team,V3 position){
        const auto found=level.teams.find(team);
        if(team==0||found==level.teams.end())return false;
        icon(frame,map,state,found->second.teamFlagIcon,position,16,0,{1,1,1,spawn?.45f:.9f},full);
        return true;
    };
    // Normal teammate infantry use queue 3, getIconPos and no host distance
    // test. Only the local queue 11 uses translateIconPos's edge clamp.
    const auto& requestIcon=player.kitType==3?profile.medic:profile.engineer;
    for(const auto& ally:otherInfantry){
        if(carrier(ally.carriedFlagTeam,ally.pose.columns[3].xyz)||ally.team!=player.team)continue;
        if(!requestIcon.empty()&&std::any_of(player.requests.begin(),player.requests.end(),[&](const auto& r){return r.first==ally.playerId;}))continue;
        icon(frame,map,state,profile.soldier,ally.pose.columns[3].xyz,16,map.mapAngle-angleOf(ally.pose.columns[2].xyz),
            playerColor(ally.playerId,ally.team,spawn?.45f:.9f),full);
    }
    for(const auto& cp:level.controlPoints)
        icon(frame,map,state,cp.icon,cp.position,cp.takeable?16:32,0,{1,1,1,spawn?.5f:1.f},full);
    for(const auto& request:player.requests)
        icon(frame,map,state,requestIcon,request.second,16,0,{1,1,1,spawn?.5f:1.f},full);
    for(const auto& point:player.friendlyMines)
        icon(frame,map,state,profile.mine,point,16,0,{1,1,1,spawn?.5f:1.f},full);
    // Scout cameras use queue9, after control-point queues and before the
    // local player. Their authored128 size does not receive vehicle zoom scale.
    if(!spawn)for(const auto& scout:scouts)
        icon(frame,map,state,profile.scoutCamera,scout.position,128,
             (map.mapAngle-angleOf(scout.forward))-1.5707963705062866f,{1,1,1,scout.alpha},full);
    // Sonar/radar contacts occupy queue10, including while the spawn map is
    // open. They are white and follow the still-live object's current pose.
    if(radar.enabled)for(const auto& contact:radar.contacts)
        icon(frame,map,state,profile.sonarDot,contact.position,16,0,{1,1,1,contact.alpha},full);
    // Occupied local vehicle and local infantry share paint queue 11. The
    // shared queue uses the PCO/world pose, not first/third-person camera yaw.
    if(player.alive&&!carrier(player.carriedFlagTeam,p)){
        if(player.onFoot)icon(frame,map,state,profile.soldier,p,16,map.mapAngle-angleOf(forward),teamColor(player.team,spawn?.45f:.9f),full,true);
        else if(!player.vehicleIcon.empty()&&player.vehicleIconSize>0){
            int side=player.vehicleIconSize;
            if(map.zoomExponent!=1.5f&&!full)side=int(float(side)*(.5f+float(state.zoomLevel)));
            const auto& vehicle=player.vehicleIconPose?*player.vehicleIconPose:player.pose;
            icon(frame,map,state,player.vehicleIcon,vehicle.columns[3].xyz,float(side),
                 map.mapAngle-angleOf(vehicle.columns[2].xyz),playerColor(player.vehicleIconPlayer,player.team,.9f),full,true);
        }
    }
    if(spawn)for(const auto& group:groups)if(group.active&&group.team==player.team){
        icon(frame,map,state,level.groupDot,group.position,16,0,{1,1,1,1},full);
        if(group.id==chosen)icon(frame,map,state,level.selectedGroupRing,group.position,16,0,{1,1,1,1},full);
    }
    // The small map frame is painted last, after markers, only below 0.1.
    if(map.expansion<.1f){
        if(profile.diamond){
            clipMapDiamond(frame,pos,size.x);
            const float uvEdge=profile.diamond->side/profile.diamond->textureSide;
            frame.draws.push_back({corners,rectangle(V2{0,0},V2{uvEdge,uvEdge}),{1,1,1,1},profile.diamond->frame,false});
        }else frame.draws.push_back({corners,rectangle(V2{0,0},V2{1,1}),{1,1,1,1},profile.border,false});
    }
    return frame;
}
}
