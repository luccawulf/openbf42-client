// SPDX-License-Identifier: GPL-3.0-or-later
#include "team_skin.hpp"
#include "spawn_map.hpp"
#include "spawn_menu.hpp"
#include "binary.hpp"
#include <set>
#include <sstream>
namespace bf {
namespace {
std::string trim(std::string s){const auto a=s.find_first_not_of(" \r\n\t");if(a==std::string::npos)return {};s=s.substr(a,s.find_last_not_of(" \r\n\t")-a+1);if(s.size()>=2&&s.front()=='"'&&s.back()=='"')s=s.substr(1,s.size()-2);return s;}
template<class F>void commands(const std::string& text,F f){std::istringstream lines(text);std::string line;bool comment=false;while(std::getline(lines,line)){std::istringstream in(line);std::string cmd;in>>cmd;cmd=canonical(cmd);if(cmd=="beginrem"){comment=true;continue;}if(cmd=="endrem"){comment=false;continue;}if(comment||cmd.empty()||cmd=="rem")continue;std::string args;std::getline(in,args);f(cmd,trim(args));}}
using Fields=std::map<std::string,std::string>;
std::map<std::string,Fields> templates(const std::string& text){std::map<std::string,Fields> out;std::string active;commands(text,[&](auto cmd,auto args){if(cmd=="objecttemplate.create"){std::istringstream in(args);std::string type;in>>type>>active;active=canonical(active);out[active]["type"]=canonical(type);}else if(cmd=="objecttemplate.active")active=canonical(args);else if(!active.empty()&&cmd.rfind("objecttemplate.",0)==0)out[active][cmd.substr(15)]=args;});return out;}
std::string string(const Fields& fields,const char* name){auto i=fields.find(name);return i==fields.end()?"":i->second;}
}
SpawnMapProfile SpawnMapProfile::load(Vfs& v,const std::string& levelPrefix){
    return load(v,levelPrefix,ConquestCatalog::load(v,levelPrefix));
}
SpawnMapProfile SpawnMapProfile::load(Vfs& v,const std::string& levelPrefix,const ConquestCatalog& conquest){
    SpawnMapProfile profile;auto prefix=canonical(levelPrefix);if(!prefix.empty()&&prefix.back()!='/')prefix+='/';
    profile.background=prefix+"textures/ingamemap.dds";demand(v.contains(profile.background),"Original level map image missing");
    profile.neutralIcon=SpawnMenuProfile::textureAsset(v,"conp_neutral.tga",levelPrefix);profile.groupDot=SpawnMenuProfile::textureAsset(v,"Minimap/map_dot.tga",levelPrefix);profile.selectedGroupRing=SpawnMenuProfile::textureAsset(v,"Minimap/map_circle.tga",levelPrefix);
    commands(v.text(prefix+"init.con"),[&](auto cmd,auto args){if(cmd=="game.setteamskin"){std::istringstream in(args);const auto skin=TeamSkin::read(in);if(skin.slot==1)profile.teams[skin.team].soldierTemplate=canonical(skin.name);}});
    std::map<std::string,Fields> soldiers;
    for(const auto& name:v.names())if(name.rfind("objects/soldiers/",0)==0&&name.size()>=12&&name.compare(name.size()-12,12,"/objects.con")==0) {
        for(auto& entry:templates(v.text(name)))if(string(entry.second,"type")=="bfsoldier")soldiers.insert_or_assign(entry.first,std::move(entry.second));
    }
    for(auto& [team,data]:profile.teams){
        (void)team;auto s=soldiers.find(data.soldierTemplate);demand(s!=soldiers.end(),"Original team soldier template missing");
        auto icon=[&](const char* property){auto authored=string(s->second,property);demand(!authored.empty(),"Original soldier menu icon missing");return SpawnMenuProfile::textureAsset(v,authored,levelPrefix);};
        data.controlPointIcon=icon("setcontrolpointicon");data.baseControlPointIcon=SpawnMenuProfile::textureAsset(v,"baseflag_"+string(s->second,"setcontrolpointicon"),levelPrefix);data.minimapIcon=icon("setminimapicon");data.teamFlagIcon=icon("setteamflagicon");
        const auto ticket=string(s->second,"setticketicon");
        if(!ticket.empty())data.ticketIcon=SpawnMenuProfile::textureAsset(v,ticket,levelPrefix);
        const auto bleed=string(s->second,"setticketbleedicon");
        if(!bleed.empty())data.ticketBleedIcon=SpawnMenuProfile::textureAsset(v,bleed,levelPrefix);
    }
    // Reuse the original ordered Conquest declarations instead of joining
    // template names from a second, independently canonicalized parser.
    profile.setControlPoints(conquest);
    return profile;
}
void SpawnMapProfile::bindTicketPictures(SpawnMenuView& view)const{
    for(const auto& [side,team]:teams)if(!team.ticketBleedIcon.empty()){
        const std::string key=side==1?"AxisTicketFlag":"AlliedTicketFlag";
        view.strings[key]=team.ticketIcon;
        view.strings[key+"Bleed"]=team.ticketBleedIcon;
    }
}
void SpawnMapProfile::setControlPoints(const ConquestCatalog& conquest) {
    controlPoints.clear();
    for(size_t index=0;index<conquest.points.size();++index){const auto& definition=conquest.points[index];
        SpawnMapControlPoint point;point.name=definition.name;point.label=definition.label;point.position=definition.position;
        point.team=definition.team;point.group=definition.spawnGroup;point.takeable=!definition.unableToChangeTeam;point.controlPointIndex=index;
        point.icon=controlPointIcon(point.team,point.takeable);
        controlPoints.push_back(std::move(point));
    }
}
std::string SpawnMapProfile::controlPointIcon(int team,bool takeable)const{
    if(team==0)return neutralIcon;
    const auto side=teams.find(team);
    if(side==teams.end())return {};
    return takeable?side->second.controlPointIcon:side->second.baseControlPointIcon;
}
SpawnMapProfile SpawnMapProfile::withConquest(const ConquestState& game) const {
    SpawnMapProfile out=*this;
    for(auto& point:out.controlPoints){
        demand(point.controlPointIndex<game.points().size(),"Map control-point identity is not in the current Conquest catalog");
        const auto& definition=game.catalog().points[point.controlPointIndex];
        demand(canonical(point.name)==canonical(definition.name)&&simd::all(point.position==definition.position),"Map and Conquest placement identity mismatch");
        point.team=game.points()[point.controlPointIndex].team;
        demand(point.team==0||out.teams.count(point.team),"Control-point team has no authored map icon");
        point.icon=out.controlPointIcon(point.team,point.takeable);
    }return out;
}
std::vector<std::string> SpawnMapProfile::textures() const {
    std::set<std::string> out{background,groupDot,selectedGroupRing,neutralIcon};for(const auto& [team,data]:teams){(void)team;out.insert(data.controlPointIcon);out.insert(data.baseControlPointIcon);out.insert(data.minimapIcon);out.insert(data.teamFlagIcon);}return {out.begin(),out.end()};
}
}
