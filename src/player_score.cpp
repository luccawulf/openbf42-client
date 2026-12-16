// SPDX-License-Identifier: GPL-3.0-or-later
#include "player_score.hpp"
#include "binary.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>
namespace bf {
namespace {
int32_t add32(int32_t a,int32_t b){const uint32_t value=uint32_t(a)+uint32_t(b);int32_t out;std::memcpy(&out,&value,sizeof out);return out;}
const std::string emptyMedal="Debriefing/medals/empty_8x8.tga";
std::string placePicture(int rank,int team){
    if(rank<1||rank>3||(team!=1&&team!=2))return emptyMedal;
    static const char* names[]={"gold","silver","bronze"};
    return std::string("Debriefing/medals/")+(team==1?"axis":"allied")+"_XL_"+names[rank-1]+"_32x32.tga";
}
}
void PlayerScoreWeights::applyScript(const std::string& script,const std::string& source){
    std::istringstream lines(script);std::string line;unsigned number=0;bool comment=false;
    while(std::getline(lines,line)){
        ++number;std::istringstream in(line);std::string cmd;in>>cmd;cmd=canonical(cmd);
        if(cmd=="beginrem"){comment=true;continue;}if(cmd=="endrem"){comment=false;continue;}if(comment||cmd.empty()||cmd=="rem")continue;
        const auto where=source+":"+std::to_string(number);
        demand(cmd.rfind("scoremanager.",0)==0,("Unsupported score script command at "+where+": "+cmd).c_str());cmd=cmd.substr(13);
        if(cmd.rfind("set",0)==0)cmd=cmd.substr(3);
        int32_t* value=nullptr;
        if(cmd=="death")value=&death;else if(cmd=="kill")value=&kill;else if(cmd=="tk")value=&teamKill;else if(cmd=="capture")value=&flagCapture;
        else if(cmd=="attack")value=&attack;else if(cmd=="defence")value=&defence;else if(cmd=="objective")value=&objective;else if(cmd=="objectivetk")value=&objectiveTeamKill;
        demand(value,("Unsupported score property at "+where+": "+cmd).c_str());
        int32_t parsed;std::string extra;demand(bool(in>>parsed)&&!(in>>extra),("Unsupported score integer at "+where).c_str());*value=parsed;
    }
    demand(!comment,("Unterminated score script comment: "+source).c_str());
}
PlayerScoreWeights PlayerScoreWeights::load(Vfs& v,int mode){
    PlayerScoreWeights out;const std::string ordinary="bf1942/game/scoremanagersettings.con";
    std::string path=mode==3?"bf1942/game/scoremanagersettingstdm.con":mode==1?"bf1942/game/scoremanagersettingsctf.con":ordinary;
    if(!v.contains(path))path=ordinary;
    if(v.contains(path))out.applyScript(v.text(path),path);
    return out;
}
PlayerScoreRecord* PlayerScoreState::player(int id){for(auto& p:players_)if(p.id==id)return &p;return nullptr;}
const PlayerScoreRecord* PlayerScoreState::player(int id)const{for(const auto& p:players_)if(p.id==id)return &p;return nullptr;}
void PlayerScoreState::addPlayer(int id,std::string name,int team,double time){
    demand(!player(id),"Duplicate original score player identity");demand(std::isfinite(time),"Invalid original player connection clock");
    PlayerScoreRecord p;p.id=id;p.name=std::move(name);p.team=team;p.connectedTime=time;players_.push_back(std::move(p));
}
bool PlayerScoreState::event(int id,PlayerScoreEvent event,int status,std::optional<int> authoredWeight){
    auto* p=player(id);if(!p||p->team<1||p->team>2||status==2||status==5)return false;
    PlayerScoreTotals::Counter counter;int32_t weight;
    switch(event){
    case PlayerScoreEvent::FlagCapture:counter=PlayerScoreTotals::FlagCaptures;weight=weights.flagCapture;break;
    case PlayerScoreEvent::Attack:counter=PlayerScoreTotals::Attacks;weight=weights.attack;break;
    case PlayerScoreEvent::Defence:counter=PlayerScoreTotals::Defences;weight=weights.defence;break;
    case PlayerScoreEvent::Kill:counter=PlayerScoreTotals::Kills;weight=weights.kill;break;
    case PlayerScoreEvent::Death:case PlayerScoreEvent::DeathNoMessage:counter=PlayerScoreTotals::Deaths;weight=weights.death;break;
    case PlayerScoreEvent::TeamKill:counter=PlayerScoreTotals::TeamKills;weight=weights.teamKill;break;
    case PlayerScoreEvent::Objective:counter=PlayerScoreTotals::Objectives;weight=weights.objective;break;
    case PlayerScoreEvent::ObjectiveTeamKill:counter=PlayerScoreTotals::ObjectiveTeamKills;weight=weights.objectiveTeamKill;break;
    default:return false;
    }
    if(authoredWeight)weight=*authoredWeight;
    for(auto* totals:{&p->current,&p->cumulative,&teamCurrent_[p->team],&teamCumulative_[p->team]}){
        totals->count[counter]=add32(totals->count[counter],1);totals->total=add32(totals->total,weight);
    }
    return true;
}
void PlayerScoreState::resetRound(){for(auto& p:players_)p.current={};teamCurrent_={};}
std::vector<int> PlayerScoreState::rankedPlayers()const{
    std::vector<int> out;
    while(out.size()!=players_.size()){
        const PlayerScoreRecord* best=nullptr;int score=-999999,kills=-999999,deaths=999999;double connected=999999;
        for(const auto& p:players_){
            if(std::find(out.begin(),out.end(),p.id)!=out.end())continue;
            const auto& s=p.current;
            if(s.total>score||(s.total==score&&(s.count[PlayerScoreTotals::Kills]>kills||
                (s.count[PlayerScoreTotals::Kills]==kills&&(s.count[PlayerScoreTotals::Deaths]<deaths||
                (s.count[PlayerScoreTotals::Deaths]==deaths&&p.connectedTime>connected)))))){
                best=&p;score=s.total;kills=s.count[PlayerScoreTotals::Kills];deaths=s.count[PlayerScoreTotals::Deaths];connected=p.connectedTime;
            }
        }
        if(!best)break;out.push_back(best->id);
    }
    return out;
}
std::string scoreboardKitPicture(int kit,bool bot,bool alive){
    const std::string base="Debriefing/classes/";
    if(!alive)return base+(bot?"bot_dead":"dead")+"_16x16.tga";
    static const char* classes[]={"scout","assault","at","medic","engineer","jetpack"};
    if(kit<0||kit>=6)return emptyMedal;
    return base+(bot?"class_bot_":"class_")+classes[kit]+(kit==5?"_16x16.dds":"_16x16.tga");
}
void bindPlayerScoreboard(SpawnMenuView& view,const PlayerScoreState& scores,
        const std::function<std::optional<ScoreboardParticipant>(int)>& participant,
        const std::array<ScoreboardTeam,3>* receivedTeams){
    view.numbers["Scoreboard/SpawnScoreBoard"]=1;
    view.numbers["Scoreboard/GameStatusSinglePlayer"]=receivedTeams?0:1;
    view.numbers["Scoreboard/FromSpawnScoreboard"]=0;
    // The local round has no CreateGameMenu session name or host endpoint.
    view.strings["Scoreboard/ServerName"]="";
    view.strings["Scoreboard/ServerIp"]="";
    const auto ranked=scores.rankedPlayers();
    for(int team:{1,2}){
        const std::string prefix=team==1?"Scoreboard/Axis":"Scoreboard/Allied";
        auto& list=view.lists[prefix+"ScoreboardList"];list={};
        // Both lists use the same registerMenuData columns and visible count.
        list.visibleRows=21;
        list.firstBaselineRows=2;
        list.columns={0,25,150,175,210,245,280,310,355,370,385,400,415,450};
        uint32_t pingTotal=0;
        for(int id:ranked){
            auto actor=participant(id);if(!actor||actor->team!=team)continue;
            const auto& player=*scores.player(id);const auto& totals=player.current;
            std::array<float,4> color;
            if(team==2){
                color=actor->alive?std::array<float,4>{.33203131f,.69140631f,.859375f,1}:
                                   std::array<float,4>{.1640625f,.39453131f,.5078125f,1};
            }else{
                color=actor->alive?std::array<float,4>{.859375f,.33203131f,.33203131f,1}:
                                   std::array<float,4>{.6015625f,.183593795f,.183593795f,1};
            }
            if(actor->local){
                color=team==2?std::array<float,4>{.4f,1,1,1}:std::array<float,4>{1,.7f,.7f,1};
                list.backgrounds.emplace(list.rows.size(),SpawnMenuListBackground{{0,0,0,.5f},10,-11,16,-20});
            }
            auto& row=list.rows.emplace_back(7);
            row[0].picture=scoreboardKitPicture(actor->kit,actor->bot,actor->alive);
            row[0].pictureRect={0,11,16,16};
            row[1].text=player.name;row[3].text=std::to_string(totals.total);
            row[4].text=std::to_string(totals.count[PlayerScoreTotals::Kills]);
            row[5].text=std::to_string(totals.count[PlayerScoreTotals::Deaths]);
            row[6].text=std::to_string(actor->ping);pingTotal+=actor->ping;
            for(auto& cell:row)if(!cell.text.empty())cell.rgba=color;
        }
        const auto& totals=receivedTeams?(*receivedTeams)[team].current:scores.teamCurrent()[team];
        const auto playerCount=receivedTeams?(*receivedTeams)[team].players:unsigned(list.rows.size());
        // The independent hosted round starts with both scoreboard win counters at zero.
        view.numbers[prefix+"RoundWon"]=0;
        view.numbers[team==1?"Scoreboard/ShowScrollBarAxis":"Scoreboard/ShowScrollBarAllied"]=list.rows.size()>list.visibleRows;
        view.numbers[prefix+"PlayerTotal"]=float(playerCount);
        view.numbers[prefix+"ScoreTotal"]=float(totals.total);
        view.numbers[prefix+"KillsTotal"]=float(totals.count[PlayerScoreTotals::Kills]);
        view.numbers[prefix+"DeathsTotal"]=float(totals.count[PlayerScoreTotals::Deaths]);
        view.numbers[prefix+"PingTotal"]=playerCount?float(pingTotal/playerCount):0;
    }
}
namespace {
void appendDebriefingPlayer(SpawnMenuList& list,const PlayerScoreRecord& player,unsigned rank,
    const std::string& alliedFlag,const std::string& axisFlag,std::optional<int> ping){
    auto& row=list.rows.emplace_back(8);
    row[0].picture=rank<=3?"ToolTip/"+std::to_string(rank)+"_16x16.tga":emptyMedal;
    row[0].pictureRect={0,11,16,16};
    if(player.team==1||player.team==2){
        row[1].picture=player.team==1?axisFlag:alliedFlag;row[1].pictureRect={16,11,16,16};
    }
    row[2].text=player.name;row[3].text=std::to_string(player.current.total);
    row[4].text=std::to_string(player.current.count[PlayerScoreTotals::Kills]);
    row[5].text=std::to_string(player.current.count[PlayerScoreTotals::Deaths]);
    if(ping)row[6].text=std::to_string(*ping);
    row[7].picture=placePicture(int(rank),player.team);row[7].pictureRect={420,11,32,32};
}
SpawnMenuList& debriefingList(SpawnMenuView& view){
    auto& list=view.lists["Debriefing/DebriefingList"];list={};
    // BfNewListBoxNode::onPaint 0x5f6e1c..30 starts at rectangle Y plus two row heights.
    list.firstBaselineRows=2;list.columns={0,25,45,220,270,320,370,420,450};
    return list;
}
}
void bindLocalPlayerDebriefing(SpawnMenuView& view,const PlayerScoreState& scores,int id,const std::string& alliedFlag,const std::string& axisFlag,int mode,int kind){
    const auto* p=scores.player(id);if(!p||kind==3)return;
    auto& list=debriefingList(view);
    if(mode!=0&&mode!=1&&mode!=4)return;
    unsigned rank=1;for(int candidate:scores.rankedPlayers()){if(candidate==id||rank>3)break;++rank;}
    appendDebriefingPlayer(list,*p,rank,alliedFlag,axisFlag,{});
}
void bindNetworkDebriefingPlayers(SpawnMenuView& view,const PlayerScoreState& scores,
    const std::string& alliedFlag,const std::string& axisFlag,const std::function<int(int)>& ping){
    auto& list=debriefingList(view);
    unsigned rank=0;
    for(int id:scores.rankedPlayers()){
        appendDebriefingPlayer(list,*scores.player(id),++rank,alliedFlag,axisFlag,ping(id));
        if(rank==3)break;
    }
}
std::vector<std::string> personalDebriefingTextures(){
    std::vector<std::string> out{emptyMedal};for(int rank=1;rank<=3;++rank){out.push_back("ToolTip/"+std::to_string(rank)+"_16x16.tga");for(int team=1;team<=2;++team)out.push_back(placePicture(rank,team));}return out;
}
}
