// SPDX-License-Identifier: GPL-3.0-or-later
#include "team_skin.hpp"
#include "soldier_lifecycle.hpp"
#include "collision_transform.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>
#pragma STDC FP_CONTRACT OFF

namespace bf {
float RespawnClock::joinDelay() const {
    float delay=waves?(waiting<=windowDuration?float(windowDuration+waitInterval):waiting):fixedDelay;
    // 3e495c/3e4974 branch on !GT/!LT: unordered and signed zero survive.
    if(delay>127.f)return 127.f;
    if(delay<0.f)return 0.f;
    return delay;
}
float RespawnClock::deathDelay(unsigned kills) const {
    float delay=fixedDelay;
    if(waves){
        delay=waiting;
        if(delay<=windowDuration)delay=delay+float(windowRemaining+waitInterval);
        float penalty=float(std::ceil(double(float(teamKillPenalty*float(kills)))));
        delay=std::fma(float(waitInterval+windowDuration),penalty,delay);
    }
    return std::min(127.f,std::max(0.f,delay));
}
void RespawnClock::killed(RespawnPlayer& p) const {
    if(!p.alive)return;
    p.alive=false;p.remaining=deathDelay(p.punishedTeamKills);if(waves)p.punishedTeamKills=0;
}
void RespawnClock::update(float dt,const std::vector<RespawnPlayer*>& players,
    const std::function<bool(RespawnPlayer&)>& attempt) {
    for(auto* p:players)if(p&&!p->alive)p->remaining=std::max(float(p->remaining-dt),0.f);
    if(spawnPlayers){
        if(pollCountdown==0){
            for(auto* p:players)if(p&&!p->alive&&p->requestedGroup!=0&&!(p->remaining>0)){
                attempt(*p);if(p->alive)break;
            }
            pollCountdown=2;
        }else --pollCountdown;
    }
    if(waves){
        waiting=float(waiting-dt);
        if(waiting<0){
            windowRemaining=float(windowRemaining+waiting);
            if(windowRemaining>=0)waiting=0;
            else {
                waiting=waitInterval;windowRemaining=windowDuration;
                for(auto* p:players)if(p&&!p->alive&&p->remaining==0)p->remaining=waitInterval;
            }
        }
    }
}
uint32_t originalSpawnRandom(uint32_t& state){state=state*0x41c64e6du+0x3039u;return(state>>16)&0x7fffu;}
V3 originalSoldierSpawnPosition(const M4& m){return V3{m.columns[3].x,float(double(m.columns[3].y)+1.),m.columns[3].z};}
bool originalSpawnPointActive(const SoldierSpawnPoint& p,const SpawnPointInputs& in,bool bot){
    if(!p.active||!in.active||in.ancestorArmorCritical)return false;
    auto v=in.worldPosition;
    if(v.x<in.boundsMinimum.x||v.z<in.boundsMinimum.y||in.boundsMaximum.x<v.x||in.boundsMaximum.y<v.z)return false;
    if(in.terrainMaterial==(in.deadlyMaterial&255u))return false;
    if(p.minimumHeight!=-1&&float(v.y-std::max(in.terrainHeight,in.waterLevel))<p.minimumHeight)return false;
    if(p.enterOnSpawn||(bot&&p.aiEnterOnSpawn))
        return in.queryEnterableVehicle?in.queryEnterableVehicle():in.enterableVehicleAvailable;
    return true;
}
void SoldierSpawnCatalog::assignControlPointGroup(int id,int team) {
    const auto found = groups.find(id);
    if(found!=groups.end()){
        if(found->second.teamCanChange)found->second.team=team;
    }else if(auto empty=emptyGroups.find(id);empty!=emptyGroups.end()&&empty->second.teamCanChange)
        empty->second.team=team;
}
std::vector<size_t> SoldierSpawnCatalog::eligible(int group,int team,
    const std::function<SpawnPointInputs(const SoldierSpawnPoint&)>& input,bool bot) const {
    std::vector<size_t> found;auto g=groups.find(group);
    if(g==groups.end()||g->second.team!=team||!g->second.active||
       (bot?g->second.disableBots:g->second.disableHumans))return found;
    for(auto i:g->second.points)if(originalSpawnPointActive(points.at(i),input(points.at(i)),bot))found.push_back(i);
    return found;
}
std::optional<size_t> SoldierSpawnCatalog::choose(int group,int team,uint32_t randomValue,
    const std::function<SpawnPointInputs(const SoldierSpawnPoint&)>& input,bool bot) const {
    auto found=eligible(group,team,input,bot);if(found.empty())return std::nullopt;
    return found[randomValue%found.size()];
}
namespace {
using Fields=std::map<std::string,std::string>;
std::string strip(std::string s){auto a=s.find_first_not_of(" \t\r\n");if(a==std::string::npos)return {};return s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);}
template<class F>void lines(const std::string& text,F f){
    std::istringstream input(text);std::string line;bool comment=false;
    while(std::getline(input,line)){
        std::istringstream words(line);std::string cmd;words>>cmd;cmd=canonical(cmd);
        if(cmd=="beginrem"){comment=true;continue;}
        if(cmd=="endrem"){comment=false;continue;}
        if(comment)continue;
        std::string rest;std::getline(words,rest);f(cmd,strip(rest));
    }
}
int integer(const Fields& f,const std::string& key,int fallback=0){auto i=f.find(key);if(i==f.end())return fallback;
    try{return std::stoi(i->second);}catch(const std::exception&){throw std::runtime_error("Unresolved spawn property "+key+": "+i->second);}}
float scalar(const Fields& f,const std::string& key,float fallback=0){auto i=f.find(key);return i==f.end()?fallback:std::stof(i->second);}
V3 vector(std::string s){for(auto& c:s)if(c=='/')c=' ';std::istringstream in(s);float x=0,y=0,z=0;if(!(in>>x>>y>>z))throw std::runtime_error("Invalid spawn vector");return V3{x,y,z};}
std::map<std::string,Fields> templates(const std::string& text){std::map<std::string,Fields> found;std::string current;lines(text,[&](auto cmd,auto args){if(cmd=="objecttemplate.create"){std::istringstream in(args);std::string type;in>>type>>current;current=canonical(current);found[current]["type"]=canonical(type);}else if(cmd=="objecttemplate.active")current=canonical(args);else if(!current.empty()&&cmd.rfind("objecttemplate.",0)==0){if(cmd=="objecttemplate.setspawnid"&&args.empty())return;
    if(cmd=="objecttemplate.addspawngroupid"){found[current]["addspawngroupid"]+=args+' ';return;} // BFV: every one counts
    found[current][cmd.substr(15)]=args;}});return found;}
SoldierSpawnPoint point(const std::string& name,const Fields& props){SoldierSpawnPoint p;p.name=name;p.group=integer(props,"setgroup");p.spawnId=integer(props,"setspawnid");p.minimumHeight=scalar(props,"setminspawnheight",-1);p.enterOnSpawn=integer(props,"setenteronspawn")!=0;p.aiEnterOnSpawn=integer(props,"setaienteronspawn")!=0;p.parachute=integer(props,"setspawnasparatroper")!=0;return p;}
float dot(V3 a,V3 b){return std::fma(a.z,b.z,std::fma(a.x,b.x,float(a.y*b.y)));}
V3 unit(V3 v){float l=dot(v,v);if(std::fabs(float(l-1))<0x1p-23f)return v;if(std::fabs(l)<0x1p-23f)return V3{0,0,0};return v*float(1.f/float(std::sqrt(double(l))));}
V3 cross(V3 a,V3 b){return V3{std::fma(a.y,b.z,-float(a.z*b.y)),std::fma(a.z,b.x,-float(a.x*b.z)),std::fma(a.x,b.y,-float(a.y*b.x))};}
M4 lookAt(V3 eye,V3 target,V3 up){
    M4 m=matrix_identity_float4x4;auto delta=target-eye;
    float length=float(std::sqrt(double(dot(delta,delta))));if(length<0x1p-23f)return m;
    auto forward=delta*float(1.f/length);float d=dot(forward,up);
    if(std::fabs(float(d-1))<0x1p-23f||std::fabs(float(d+1))<0x1p-23f)return m;
    auto right=unit(cross(up,forward));up=unit(cross(forward,right));
    m.columns[0]={right.x,right.y,right.z,0};m.columns[1]={up.x,up.y,up.z,0};m.columns[2]={forward.x,forward.y,forward.z,0};m.columns[3]={eye.x,eye.y,eye.z,1};return m;
}
}
V3 originalSoldierSpawnAngles(const M4& m){
    constexpr float degrees=57.2957763671875f;
    auto acos=[](float v){return float(std::acos(double(std::clamp(v,-1.f,1.f))));};
    V3 right=m.columns[0].xyz,forward=m.columns[2].xyz;
    auto reference=unit(cross(forward,V3{0,1,0}));
    float roll=float(180.f-float(acos(std::clamp(dot(right,reference),-1.f,1.f))*degrees));
    if(right.y<0)roll=-roll;
    float pitch=float(-float(std::asin(double(std::clamp(forward.y,-1.f,1.f))))*degrees);
    V3 axis=std::fabs(forward.y)<.95?forward:m.columns[1].xyz;axis.y=0;axis=unit(axis);
    float yaw=float(acos(axis.z)*degrees);
    if(!(std::fabs(forward.y)<.95)&&pitch<0)yaw=float(yaw+180);
    if(axis.x<0)yaw=float(360-yaw);
    if(yaw>180)yaw=float(yaw-360);if(yaw< -180)yaw=float(yaw+360);
    return V3{yaw,pitch,roll};
}
void SoldierSpawnCatalog::registerVehicle(size_t vehicle,const VehicleModel& model,bool instance){
    for(size_t node=0;node<model.nodes.size();++node){
        const auto& n=model.nodes[node];if(n.type!="spawnpoint")continue;
        auto p=point(n.name,n.properties);p.vehicle=int(vehicle);p.node=int(node);p.vehicleInstance=instance;
        p.authoredWorld=originalMatrixMultiply(n.model,model.world);
        if(auto empty=emptyGroups.extract(p.group);!empty.empty())groups.insert(std::move(empty));
        auto& group=groups[p.group];group.id=p.group;
        group.points.push_back(points.size());points.push_back(std::move(p));++group.membershipRevision;
    }
}
void SoldierSpawnCatalog::removePoint(size_t index){
    const int id=points.at(index).group;
    auto group=groups.find(id);if(group==groups.end())return;
    auto& members=group->second.points;
    auto member=std::find(members.begin(),members.end(),index);
    if(member==members.end())return;
    members.erase(member);++group->second.membershipRevision;
    if(members.empty())emptyGroups.insert(groups.extract(group));
}
SoldierSpawnCatalog SoldierSpawnCatalog::load(Vfs& v,const std::string& levelPrefix,const VehicleModels& models){
    return load(v,levelPrefix,models,"conquest");
}
SoldierSpawnCatalog SoldierSpawnCatalog::load(Vfs& v,const std::string& levelPrefix,const VehicleModels& models,const std::string& modeDirectory){
    SoldierSpawnCatalog c;std::string prefix=canonical(levelPrefix);if(!prefix.empty()&&prefix.back()!='/')prefix+='/';
    if(v.contains(prefix+"openbf42/deployment")){
        demand(strip(v.text(prefix+"openbf42/deployment"))=="ce-team-v1","Unsupported local team deployment profile");
        c.teamDeployment=true;
    }
    const auto directory=prefix+canonical(modeDirectory)+"/";
    auto groups=[&](const std::string& path){if(!v.contains(path))return;int current=0;std::string label;lines(v.text(path),[&](auto cmd,auto args){
        if(cmd=="rem"&&args.rfind("*** ",0)==0){label=strip(args.substr(4));auto a=label.find("***");if(a!=std::string::npos)label=strip(label.substr(0,a));}
        else if(cmd=="spawnpointmanager.group"){current=std::stoi(args);auto&g=c.groups[current];g.id=current;if(!label.empty())g.name=label;}
        else if(current){auto&g=c.groups[current];if(cmd=="spawnpointmanager.groupteam")g.team=std::stoi(args);else if(cmd=="spawnpointmanager.groupactive")g.active=std::stoi(args)!=0;else if(cmd=="spawnpointmanager.groupenabletochangeteam")g.teamCanChange=std::stoi(args)!=0;else if(cmd=="spawnpointmanager.onlyforhuman")g.disableBots=std::stoi(args)!=0;else if(cmd=="spawnpointmanager.onlyforai")g.disableHumans=std::stoi(args)!=0;}
    });};
    groups("bf1942/game/globalspawngroups.con");groups(directory+"spawnpointmanagersettings.con");
    auto t=v.contains(directory+"soldierspawntemplates.con")?templates(v.text(directory+"soldierspawntemplates.con")):std::map<std::string,Fields>{};
    auto add=[&](SoldierSpawnPoint p){auto&g=c.groups[p.group];g.id=p.group;g.points.push_back(c.points.size());c.points.push_back(std::move(p));};
    if(v.contains(directory+"soldierspawns.con"))for(const auto& p:parsePlacements(v.text(directory+"soldierspawns.con"))){auto found=t.find(canonical(p.name));if(found==t.end())throw std::runtime_error("Missing original spawn template: "+p.name);auto sp=point(p.name,found->second);sp.authoredWorld=placementTransform(p.position,p.rotation,p.scale);add(std::move(sp));}
    for(size_t vi=0;vi<models.vehicles.size();++vi)c.registerVehicle(vi,models.vehicles[vi],false);
    auto controls=v.contains(directory+"controlpointtemplates.con")?templates(v.text(directory+"controlpointtemplates.con")):std::map<std::string,Fields>{};
    if(v.contains(directory+"controlpoints.con"))for(const auto& p:parsePlacements(v.text(directory+"controlpoints.con"))){auto found=controls.find(canonical(p.name));if(found==controls.end())continue;const auto&f=found->second;int group=integer(f,"spawngroupid",-1);if(group<0)continue;auto&g=c.groups[group];g.id=group;g.team=integer(f,"team",0);auto name=f.find("setcontrolpointname");if(name!=f.end())g.name=name->second;
        if(auto added=f.find("addspawngroupid");added!=f.end()){std::istringstream in(added->second);for(int more;in>>more;){auto& extra=c.groups[more];extra.id=more;extra.team=g.team;}}}
    if(v.contains(prefix+"init.con"))lines(v.text(prefix+"init.con"),[&](auto cmd,auto args){std::istringstream in(args);int team=0,kit=0;std::string value;if(cmd=="game.setbeforespawncameraposition"){if(in>>team>>value)c.preSpawnCameras[team]=vector(value);}else if(cmd=="game.setteamskin"){const auto skin=TeamSkin::read(in);
        if(skin.slot==1)c.soldierTemplates[skin.team]=skin.name;
        if(skin.indexed)c.appearances[{skin.team,skin.slot}]=skin.name;}else if(cmd=="game.setkit"){if(in>>team>>kit>>value)c.kits[{team,kit}]=value;}});
    for(auto i=c.groups.begin();i!=c.groups.end();){
        if(i->second.name.empty())i->second.name="Group "+std::to_string(i->first);
        if(i->second.points.empty())c.emptyGroups.insert(c.groups.extract(i++));else ++i;
    }
    return c;
}
void SoldierDeathCamera::preSpawn(V3 p){active=true;elapsed=-1;view_=matrix_identity_float4x4;view_.columns[3]={p.x,p.y,p.z,1};}
void SoldierDeathCamera::begin(const M4& object,V3 velocity,V3 before){
    death_=object;view_=object;active=true;elapsed=0;V3 p{object.columns[3].x,object.columns[3].y,object.columns[3].z};
    if(std::isnan(p.x)||std::isnan(p.y)||std::isnan(p.z)||(p.x==0&&p.y==0&&p.z==0)){preSpawn(before);return;}
    if(float(std::sqrt(double(dot(velocity,velocity))))>.05f)view_=lookAt(p-velocity*.25f,p+velocity,V3{0,1,0});
}
void SoldierDeathCamera::update(float dt,const std::function<float(float,float)>& terrain){
    if(!active)return;if(elapsed!=-1)elapsed=float(elapsed+dt);
    view_.columns[3].y=std::max(view_.columns[3].y,float(terrain(view_.columns[3].x,view_.columns[3].z)+1));
}
M4 SoldierDeathCamera::transformation(float water,const std::function<float(float,float)>& terrain){
    if(!active||elapsed==-1)return view_;
    if(elapsed<3){
        V3 target{death_.columns[3].x,death_.columns[3].y,death_.columns[3].z},eye=target;
        double phase=std::clamp(3.14*double(float(elapsed/3.f))*.5,-1000.,1000.);
        eye.y=float(double(target.y)+std::fma(29.,std::sin(phase),1.));
        double roll=std::clamp(double(float(.5f*elapsed)),-1000.,1000.);
        view_=lookAt(eye,target,V3{float(std::cos(roll)),0,float(std::sin(roll))});
    }
    view_.columns[3].y=std::max(view_.columns[3].y,float(std::max(water,terrain(view_.columns[3].x,view_.columns[3].z))+1));return view_;
}
}
