// SPDX-License-Identifier: GPL-3.0-or-later
#include "conquest.hpp"
#include "ai_startup.hpp"
#include "console_vector.hpp"
#include "console_arguments.hpp"
#include "original_object_template_methods160.hpp"
#include "binary.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <type_traits>
#pragma STDC FP_CONTRACT OFF
namespace bf {
std::vector<int> conquestControlHud(const ConquestState& game) {
    size_t count=0,allied=0,axis=0;
    for(size_t i=0;i<game.points().size();++i)if(!game.catalog().points[i].unableToChangeTeam) {
        ++count;if(game.points()[i].team==2)++allied;else if(game.points()[i].team==1)++axis;
    }
    return conquestControlHud(count,allied,axis);
}
std::vector<int> conquestControlHud(size_t count,size_t allied,size_t axis) {
    demand(allied<=count&&axis<=count-allied,"More owned control points than counted");
    std::vector<int> row(count,0);
    for(size_t i=0;i<allied;++i)row[i]=2;
    for(size_t i=0;i<axis;++i)row[count-i-1]=1;
    return row;
}
std::string conquestDebriefingHeading(const ConquestState& game,int localTeam) {
    return game.playing()?std::string{}:roundDebriefingHeading(game.winner(),game.victoryType(),localTeam,2);
}
std::string roundDebriefingHeading(int winner,int victoryType,int localTeam,int gameMode){
    if(victoryType==4)return {}; // ScoreManager's initial, unclassified result.
    if(victoryType==0)return "DEBRIEFING_DRAW";
    if(gameMode==5)return winner==localTeam?"VICTORY":"DEFEAT";
    const char* size=victoryType==3?"TOTAL":victoryType==2?"MAJOR":"MINOR";
    return std::string("DEBRIEFING_")+size+(winner==localTeam?"_VICTORY":"_DEFEAT");
}
namespace {
void demand(bool ok,const std::string& why){if(!ok)throw std::runtime_error(why);}
template<class T>T number(const std::string& s){T value{};std::istringstream in(s);demand(bool(in>>value),"Invalid Conquest numeric argument: "+s);if constexpr(std::is_floating_point_v<T>)demand(std::isfinite(value),"Non-finite Conquest value");return value;}
bool closeTo(const ConquestControlPointDefinition& d,const ConquestPlayer& p){
    auto v=p.controlledPosition-d.position;
    // Original fmuls(y,y), fmadds(x,x,...), fmadds(z,z,...), sqrt/frsp.
    float squared=std::fma(v.z,v.z,std::fma(v.x,v.x,float(v.y*v.y)));
    return float(std::sqrt(double(squared)))<=d.radius;
}
bool teamAllowed(const ConquestControlPointDefinition& d,int t){return d.onlyTakeableByTeam==0||d.onlyTakeableByTeam==uint32_t(t);}
int truncatedTickets(float n){demand(std::isfinite(n)&&n>=0&&double(n)<2147483648.,"Conquest ticket conversion outside supported signed range");return int(n);}
}
void ConquestControlPointDefinition::applyName(const std::vector<std::string>& args,std::map<std::string,std::string>& retained){
    originalConsoleArgumentCount(args.size(),0,1);
    if(!args.empty())label=originalRetainedConsoleWord(retained,"controlpointname",args.front());
}
bool ConquestControlPointDefinition::command(const std::string& name,const std::string& args){
    auto n=canonical(name);
    if(n=="radius")radius=number<float>(args);
    else if(n=="team")team=number<int>(args);
    else if(n=="timetogetcontrol")getTime=number<float>(args);
    else if(n=="timetolosecontrol")loseTime=number<float>(args);
    else if(n=="spawngroupid")spawnGroup=number<int>(args);
    else if(n=="secondspawngroupid")secondSpawnGroup=number<int>(args);
    else if(n=="addspawngroupid")addedSpawnGroups.push_back(number<int>(args));
    else if(n=="objectspawnerid")objectSpawnerGroup=number<int>(args);
    else if(n=="minnrtotakecontrol")minimumPlayers=number<uint32_t>(args);
    else if(n=="onlytakeablebyteam")onlyTakeableByTeam=number<uint32_t>(args);
    else if(n=="areavalue")areaValue[1]=areaValue[2]=number<uint32_t>(args);
    else if(n=="areavalueteam1")areaValue[1]=number<uint32_t>(args);
    else if(n=="areavalueteam2")areaValue[2]=number<uint32_t>(args);
    else if(n=="disableifenemyinsideradius")disableIfEnemyInside=number<int>(args)!=0;
    else if(n=="disablewhenlosingcontrol")disableWhenLosing=number<int>(args)!=0;
    else if(n=="losecontrolwhenenemyclose")loseWhenEnemyClose=number<int>(args)!=0;
    else if(n=="losecontrolwhennotclose")loseWhenNotClose=number<int>(args)!=0;
    else if(n=="unabletochangeteam")unableToChangeTeam=number<int>(args)!=0;
    else if(n=="setteamgeometry"){std::istringstream in(args);int t;std::string g;demand(bool(in>>t>>g),"Invalid control point team geometry");teamGeometry.emplace(t,g);}
    else return false;
    return true;
}
void ConquestSettings::command(const std::string& name,const std::string& args){
    auto n=canonical(name);std::istringstream in(args);
    if(n=="game.setnumberoftickets"||n=="game.setticketlostpermin"){
        int t;std::string value;demand(bool(in>>t>>value),"Invalid team ticket command");if(t!=1&&t!=2)return;
        if(n=="game.setnumberoftickets")authoredTickets[t]=number<uint32_t>(value);else ticketLossPerMinute[t]=number<float>(value);
    }else if(n=="game.setticketlostatendpermin"){endTicketLossPerMinute=number<float>(args);scaleEndTicketLoss=true;}
    else if(n=="game.setticketloseperdeath")ticketLossPerDeath=number<uint32_t>(args);
    else if(n=="game.setticketratio")ticketRatio=number<float>(args);
    else if(n=="game.setminorvictory")minorVictory=number<float>(args);
    else if(n=="game.setmajorvictory")majorVictory=number<float>(args);
    else if(n=="game.settimelimit")timeLimitSeconds=number<uint32_t>(args);
}
void ConquestCatalogBuilder::observe(const std::string& path,size_t lineNo,const std::string& cmd,
        const std::vector<std::string>& words,std::optional<size_t>& object){
    std::string args;
    for(const auto& word:words){if(!args.empty())args+=' ';args+=word;}
    if (cmd.rfind("game.", 0) == 0) {
        catalog_.settings.command(cmd, args);
        if (cmd == "game.setnumberoftickets" || cmd == "game.setticketlostpermin") {
            const int team = number<int>(args);
            if (team == 1 || team == 2) {
                auto& declarations = cmd == "game.setnumberoftickets" ? tickets_ : rates_;
                declarations[team] = true;
            }
        }
    } else if (cmd == "objecttemplate.effectonspawn" || cmd == "objecttemplate.seteffectonspawn") {
        if (!words.empty() && !words.front().empty()) catalog_.spawnerEffectResources.insert(canonical(words.front()));
    } else if (cmd == "objecttemplate.create") {
        std::istringstream create(args);
        std::string type, name;
        demand(bool(create >> type >> name), "Invalid template declaration");
        current_.clear();
        if (canonical(type) == "controlpoint") {
            current_ = canonical(name);
            ConquestControlPointDefinition definition;
            definition.name = name;
            definition.source = path;
            definitions_.insert_or_assign(current_, std::move(definition));
        }
    } else if (cmd == "objecttemplate.active") {
        current_ = canonical(args);
    } else if (cmd.rfind("objecttemplate.", 0) == 0) {
        auto found = definitions_.find(current_);
        if (found != definitions_.end()){
            const auto property=cmd.substr(15);
            if(originalObjectTemplateMember(property)=="controlpointname"){
                try {found->second.applyName(words,stringArguments_);}
                catch(const OriginalConsoleRejectedCommand& error){
                    std::clog<<path<<':'<<lineNo<<": "<<error.what()<<'\n';
                }
            }else found->second.command(property,args);
        }
    } else if (cmd == "object.create") {
        object.reset();
        auto found = definitions_.find(canonical(args));
        if (found != definitions_.end()) {
            object = catalog_.points.size();
            catalog_.points.push_back(found->second);
            catalog_.points.back().source = path + ":" + std::to_string(lineNo);
        }
    } else if (cmd == "object.absoluteposition" && object) {
        catalog_.points[*object].position = originalConsoleVector3(args);
    }
}

ConquestCatalog ConquestCatalogBuilder::finish(bool requireTicketSettings){
    demand(!requireTicketSettings||(tickets_[1] && tickets_[2] && rates_[1] && rates_[2]),
        "Conquest projection requires authored ticket totals/rates for both teams");
    return std::move(catalog_);
}
static ConquestCatalog loadModeCatalog(Vfs& v,const std::string& levelPrefix,const std::string& modeScript,bool hosting=true){
    ConquestCatalogBuilder builder;auto prefix=canonical(levelPrefix);if(!prefix.empty()&&prefix.back()!='/')prefix+='/';
    std::optional<size_t> object;
    bool placingFlags=false;
    std::vector<ConquestCatalog::Placement> placements;
    AiStartupConsole console([&](const std::string& name)->std::optional<std::string>{
        const auto path=originalArchivePath(name);
        // AI startup owns the map's AI entry. It cannot place Conquest control points.
        if(path==prefix+"ai.con")return std::string{};
        if(!v.contains(path))return {};
        return v.text(path);
    },[&](const AiStartupCommand& command){
        const auto key=canonical(command.name);
        if(placingFlags&&!command.args.empty()){
            if(key=="object.create"){
                placements.push_back({canonical(command.args.front())});
                if(command.args.size()>1)placements.back().position=originalConsoleVector3(command.args[1]);
            }else if(!placements.empty()){
                if(key=="object.absoluteposition")placements.back().position=originalConsoleVector3(command.args.front());
                else if(key=="object.rotation")placements.back().rotation=originalConsoleVector3(command.args.front());
            }
        }
        builder.observe(originalArchivePath(command.source.file),command.source.line,key,command.args,object);
        return AiStartupCommandResult{AiStartupCommandStatus::Applied,{}};
    });
    console.relativePaths=true;
    console.constant=originalAiStartupConstant;
    console.readProperty=[&](const std::string& key){return v.levelScriptMode.readProperty(key);};
    console.projectCommand=[&](const std::string& key){
        if(key.rfind("game.",0)==0)return key.find("ticket")!=std::string::npos||key=="game.setminorvictory"||
            key=="game.setmajorvictory"||key=="game.settimelimit";
        if((placingFlags&&key=="object.rotation")||key=="object.create"||key=="object.absoluteposition"||key=="objecttemplate.create"||
           key=="objecttemplate.active"||key=="objecttemplate.effectonspawn"||key=="objecttemplate.seteffectonspawn")return true;
        return key.rfind("objecttemplate.",0)==0&&builder.hasActiveControlPoint();
    };
    console.run({"bf1942/game/init.con"});
    console.run({prefix+"init.con"});
    placingFlags=hosting&&canonical(modeScript)=="ctf.con";
    console.run({prefix+modeScript,{hosting?"host":"client"}});
    for(const auto& diagnostic:console.diagnostics){
        const auto message=diagnostic.source.file+":"+std::to_string(diagnostic.source.line)+": "+diagnostic.message;
        if(!diagnostic.originalError)throw std::runtime_error(message);
        std::clog<<"Conquest console: "<<message<<'\n';
    }
    auto result=builder.finish(hosting&&!placingFlags);
    result.captureTheFlag=placingFlags;result.modePlacements=std::move(placements);
    return result;
}
ConquestCatalog ConquestCatalog::load(Vfs& assets,const std::string& prefix){return loadModeCatalog(assets,prefix,"conquest.con");}
ConquestCatalog ConquestCatalog::loadCoop(Vfs& assets,const std::string& prefix){return loadModeCatalog(assets,prefix,"coop.con");}
ConquestCatalog ConquestCatalog::loadScript(Vfs& assets,const std::string& prefix,const std::string& modeScript,bool hosting){return loadModeCatalog(assets,prefix,modeScript,hosting);}
std::vector<ConquestGroupAssignment> conquestGroupAssignments(const ConquestControlPointDefinition& d,const ConquestControlEvent& e){
    std::vector<ConquestGroupAssignment> result;
    if(e.binding==ConquestBindingChange::Disable){if(d.spawnGroup!=-1)result.push_back({d.spawnGroup,0});if(d.secondSpawnGroup!=-1)result.push_back({d.secondSpawnGroup,0});}
    else if(e.binding==ConquestBindingChange::Enable&&d.spawnGroup!=-1){
        if(d.secondSpawnGroup==-1||e.team==1)result.push_back({d.spawnGroup,e.team});
        else if(e.team==2)result.push_back({d.secondSpawnGroup,e.team});
    }
    if(e.binding!=ConquestBindingChange::None)for(int group:d.addedSpawnGroups)
        result.push_back({group,e.binding==ConquestBindingChange::Enable?e.team:0});
    return result;
}
std::array<ConquestTeamAvailability,3> conquestAvailability(const std::vector<ConquestSpawnGroupInput>& groups,const std::vector<ConquestPlayer>& players){
    std::array<ConquestTeamAvailability,3> out{};
    for(int team:{1,2})for(const auto& g:groups)if(g.pointCount){if(g.team==team)++out[team].groups;else if(g.teamCanChange)out[team].canGetAnotherGroup=true;}
    for(const auto& p:players)if(p.alive&&(p.team==1||p.team==2))out[p.team].alive=true;
    return out;
}
ConquestState::ConquestState(ConquestCatalog c):catalog_(std::move(c)){
    const auto& s=catalog_.settings;demand(s.maxPlayers>0&&s.maxPlayers<=64,"Invalid Conquest server capacity");
    demand(s.ticketLossPerDeath<=uint32_t(INT32_MAX),"Conquest death loss exceeds supported signed range");
    float scale=float(float(s.maxPlayers)*.0625f);
    for(int t:{1,2}){
        demand(s.ticketLossPerMinute[t]>=0&&s.ticketRatio>=0,"Negative Conquest ticket configuration");
        // Both restartMap and gameStatusPlaying multiply ratio*authored
        // first, then capacity scale. The score stores its truncated result;
        // victory fractions divide by the untruncated float.
        initialTotal_[t]=float(scale*float(s.ticketRatio*float(s.authoredTickets[t])));
        tickets_[t]=truncatedTickets(initialTotal_[t]);
        rate_[t]=float(s.ticketLossPerMinute[t]*scale);countdown_[t]=60.f/rate_[t];
    }
    if(catalog_.captureTheFlag)tickets_={};
    endRate_=s.scaleEndTicketLoss?float(s.endTicketLossPerMinute*scale):s.endTicketLossPerMinute;
    demand(endRate_>0&&std::isfinite(endRate_),"Invalid Conquest end-loss rate");
    for(const auto& d:catalog_.points){ConquestControlPointState p;p.team=d.team;p.getRemaining=d.getTime;p.loseRemaining=d.loseTime;p.enabled=d.team!=0;p.state=p.enabled?4:1;points_.push_back(p);}
}
std::vector<ConquestControlEvent> ConquestState::initialControlEvents() const{
    std::vector<ConquestControlEvent> result;
    for(size_t n=0;n<points_.size();++n)if(points_[n].enabled)result.push_back({n,points_[n].team,points_[n].team,false,ConquestBindingChange::Enable,{}});
    return result;
}
std::vector<ConquestControlEvent> ConquestState::advanceFrame(float dt,const std::vector<ConquestPlayer>& players){
    demand(std::isfinite(dt)&&dt>=0,"Invalid Conquest frame delta");std::vector<ConquestControlEvent> out;if(!playing()||externalObjective_)return out;
    for(size_t n=0;n<points_.size();++n){auto& p=points_[n];const auto& d=catalog_.points[n];auto before=p;
        bool friendly=false,mixed=false;int enemyTeam=0;uint32_t enemyCount=0;
        for(const auto& player:players)if(player.alive&&closeTo(d,player)){
            if(player.team==p.team)friendly=true;
            else {if(enemyCount&&enemyTeam!=player.team){mixed=true;break;}enemyTeam=player.team;++enemyCount;}
        }
        if(mixed)continue;
        ConquestControlEvent event;event.point=n;event.previousTeam=p.team;
        auto reset=[&]{p.getRemaining=d.getTime;p.loseRemaining=d.loseTime;};
        auto fail=[&]{p.gettingTeam=0;reset();};
        auto control=[&](int enemy){p.state=4;reset();p.enabled=enemy==0;};
        auto lose=[&](int team){if(!teamAllowed(d,team))return;p.state=2;p.loseRemaining=float(p.loseRemaining-dt);p.enabled=!d.disableWhenLosing;};
        auto neutralize=[&](int team){if(!teamAllowed(d,team))return;p.state=1;if(!d.unableToChangeTeam)p.team=0;p.enabled=false;};
        if(friendly){
            if(!enemyTeam)control(0);
            else if(d.loseWhenEnemyClose){if(p.loseRemaining>0)lose(enemyTeam);else if(p.state==2)neutralize(enemyTeam);}
            else control(d.disableIfEnemyInside?enemyTeam:0);
        }else if(!enemyTeam){
            if(p.team==0)fail();
            else if(d.loseWhenNotClose){if(p.loseRemaining>0)lose(-1);else if(p.state==2)neutralize(-1);}
            else control(0);
        }else if(p.team==0||p.loseRemaining<=0){
            if(p.team!=0)neutralize(enemyTeam);
            else if((p.gettingTeam==0||p.gettingTeam==enemyTeam)&&enemyCount>=d.minimumPlayers){
                if(p.getRemaining>0){if(teamAllowed(d,enemyTeam)){p.state=3;p.gettingTeam=enemyTeam;p.getRemaining=float(p.getRemaining-dt);}}
                else {
                    if(teamAllowed(d,enemyTeam)){p.state=4;reset();if(!d.unableToChangeTeam)p.team=enemyTeam;p.enabled=true;}
                    // Original scoring pass follows gotControl even if its
                    // onlyTakeableByTeam guard returns without changing team.
                    for(const auto& player:players)if(player.alive&&player.team==enemyTeam&&closeTo(d,player))event.captureScorePlayers.push_back(player.id);
                }
            }else fail();
        }else lose(enemyTeam);
        event.team=p.team;event.teamChanged=before.team!=p.team;
        if(before.enabled!=p.enabled)event.binding=p.enabled?ConquestBindingChange::Enable:ConquestBindingChange::Disable;
        if(event.teamChanged||event.binding!=ConquestBindingChange::None||!event.captureScorePlayers.empty())out.push_back(std::move(event));
    }return out;
}
unsigned ConquestState::playerDied(int team,bool ai,bool network){
    demand(team==1||team==2,"Invalid Conquest death team");if(!playing()||externalObjective_)return 0;
    if(catalog_.captureTheFlag)return 0;
    unsigned loss=ai||network?1:catalog_.settings.ticketLossPerDeath;
    unsigned deducted=std::min(uint32_t(tickets_[team]),loss);tickets_[team]-=int(deducted);return deducted;
}
void ConquestState::finishExternalObjective(int team){
    demand(externalObjective_&&team>=0&&team<=2,"Invalid external round result");
    if(playing()){winner_=team;victory_=team?1:0;}
}
void ConquestState::updateCaptureScore(const std::array<int,3>& captures,const std::array<int,3>& points,
                                       unsigned scoreLimit,double worldTime){
    if(!catalog_.captureTheFlag||!playing())return;
    tickets_=captures;
    // GameServer::handleScore compares TeamScore+8 to a nonzero score
    // limit. At timeout gameStatusPlaying compares signed +0x20 totals.
    if(scoreLimit)for(int team:{1,2})if(captures[team]>=0&&unsigned(captures[team])>=scoreLimit){
        winner_=team;victory_=1;return;
    }
    if(catalog_.settings.timeLimitSeconds&&worldTime>catalog_.settings.timeLimitSeconds){
        winner_=points[1]==points[2]?0:points[1]>points[2]?1:2;
        victory_=winner_?1:0;
    }
}
void ConquestState::advanceTickets(float dt,double worldTime,const std::array<ConquestTeamAvailability,3>& availability){
    if(catalog_.captureTheFlag)return;
    demand(std::isfinite(dt)&&dt>=0&&std::isfinite(worldTime),"Invalid Conquest ticket time");if(!playing()||externalObjective_)return;
    std::array<uint32_t,3> area={0,0,0};for(size_t i=0;i<points_.size();++i){const auto& p=points_[i];if(p.enabled&&(p.team==1||p.team==2))area[p.team]+=catalog_.points[i].areaValue[p.team];}
    // The original skips its player scan when BOTH teams have groups, leaving
    // both noAlive booleans true. Preserve that even for mod areaValue>100.
    const bool scanAlive=availability[1].groups==0||availability[2].groups==0;
    for(int t:{2,1}){
        const auto& a=availability[t];bool noAlive=scanAlive?!a.alive:true;
        bool noPotential=a.groups==0&&!a.canGetAnotherGroup;
        bool exhausted=a.groups==0&&(noAlive||noPotential);
        bool bleed=exhausted||int32_t(area[3-t])>=100;bleeding_[t]=bleed;
        if(!bleed){countdown_[t]=60.f/rate_[t];continue;}
        float decrement=noAlive||noPotential?dt:float(float(dt*float(int32_t(area[3-t])))/100.f);
        countdown_[t]=float(countdown_[t]-decrement);
        if(countdown_[t]<0){
            float period=60.f/(exhausted?endRate_:rate_[t]);
            float overdue=float(-countdown_[t]/period);
            demand(std::isfinite(overdue)&&overdue<2147483520.f,"Conquest loss conversion outside supported range");
            int amount=int(overdue)+1;tickets_[t]=std::max(0,tickets_[t]-std::min(tickets_[t],amount));
            countdown_[t]=std::fma(float(amount),period,countdown_[t]);
        }
    }
    int win=-1;if(tickets_[1]<1&&tickets_[2]<1)win=0;else if(tickets_[1]<1)win=2;else if(tickets_[2]<1)win=1;
    const auto& s=catalog_.settings;
    auto fraction=[&](int t){return float(float(tickets_[t])/initialTotal_[t]);};
    if(s.timeLimitSeconds&&double(s.timeLimitSeconds)<worldTime){
        if(s.forcedTimeLimitWinner)win=s.forcedTimeLimitWinner==1?2:1;
        else {float a=fraction(1),b=fraction(2);win=!(a<=b)?1:!(a>=b)?2:0;}
    }
    if(win!=-1){winner_=win;victory_=0;if(win){float difference=0,a=fraction(1),b=fraction(2);if(win==1&&a>b)difference=float(a-b);else if(win==2&&b>a)difference=float(b-a);victory_=difference<s.minorVictory?1:difference<s.majorVictory?2:3;}}
}
}
