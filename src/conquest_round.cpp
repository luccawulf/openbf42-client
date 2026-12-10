// SPDX-License-Identifier: GPL-3.0-or-later
#include "conquest_round.hpp"
#include "game_profile.hpp"
#include "binary.hpp"
#include <cstdio>
#include <limits>
#include <sstream>
namespace bf {
std::optional<std::string> originalRoundClockText(uint32_t limitSeconds,double worldSeconds) {
    // BfMenu::updateHud, 0x420690–0x420824. The signed limit decides visibility.
    const auto limit=static_cast<int32_t>(limitSeconds);
    if(limit<=0)return {};
    const auto remaining=static_cast<int32_t>(std::clamp(double(limit)-worldSeconds,
        double(std::numeric_limits<int32_t>::min()),double(std::numeric_limits<int32_t>::max())));
    char text[32];
    std::snprintf(text,sizeof(text),"%.2d:%.2d",remaining/60,remaining%60);
    return std::string(text);
}
ConquestRoundText ConquestRoundText::load(Vfs& v,const std::string& prefix) {
    ConquestRoundText out;
    auto parse=[&](const std::string& path){std::istringstream lines(v.text(path));std::string line;bool comment=false;unsigned number=0;
        while(std::getline(lines,line)){++number;std::istringstream in(line);std::string cmd,arg;in>>cmd;cmd=canonical(cmd);
            if(cmd=="beginrem"){comment=true;continue;}if(cmd=="endrem"){comment=false;continue;}if(comment||cmd.empty()||cmd=="rem")continue;
            demand(cmd!="run"&&cmd!="include"&&cmd!="if"&&cmd!="else"&&cmd!="endif",("Unsupported round-menu script control flow: "+path+":"+std::to_string(number)).c_str());
            std::getline(in,arg);auto first=arg.find_first_not_of(" \t\r\n");if(first==std::string::npos)arg.clear();else arg=arg.substr(first,arg.find_last_not_of(" \t\r\n")-first+1);
            if(arg.size()>1&&arg.front()=='"'&&arg.back()=='"')arg=arg.substr(1,arg.size()-2);
            if(cmd=="game.setnormalchatcolor"){auto values=arg;std::replace(values.begin(),values.end(),'/',' ');std::istringstream color(values);for(unsigned n=0;n<3;++n)demand(bool(color>>out.messageColors[0][n]),"Invalid original normal chat color");}
            for(int team=1;team<=2;++team){auto base=std::string("game.set")+(team==1?"axis":"allied");
                const std::array<std::string,4> suffix={"debriefingmajorvictory","debriefingminorvictory","debriefingmajordefeat","debriefingminordefeat"};
                for(size_t n=0;n<suffix.size();++n)if(cmd==base+suffix[n])out.debriefing[team][n]=arg;
                if(cmd==base+"chatcolor"){auto values=arg;std::replace(values.begin(),values.end(),'/',' ');std::istringstream color(values);for(unsigned n=0;n<3;++n)demand(bool(color>>out.messageColors[team][n]),"Invalid original chat color");}
            }
        }
    };
    parse(bf::gamePath("game/init/menu.con"));parse(canonical(prefix)+"/menu/init.con");return out;
}
void ConquestCaptureMessages::capture(const ConquestControlPointDefinition& point,const ConquestControlEvent& event,bool playing,const MenuLexicon& lexicon) {
    if(!playing||!event.teamChanged||event.previousTeam==-1||(event.team!=1&&event.team!=2))return;
    Message message;message.team=event.team;
    message.text="["+menuUTF8(lexicon.at(point.label))+"] "+menuUTF8(lexicon.at(event.team==1?"AXIS_CAPTURED":"ALLIES_CAPTURED"))+" ";
    gameInfo(std::move(message.text),message.team);
}
void ConquestCaptureMessages::gameInfo(std::string text,int team) {
    demand(team>=0&&team<=2,"Unsupported original game-info team");
    if(messages_.size()>=2)messages_.erase(messages_.begin());messages_.push_back({std::move(text),team});
    // outputMessage424b2c resets category0 even when inserting category1.
    radioClock_=0;
}
void ConquestCaptureMessages::radio(std::string text,int team) {
    demand(team>=0&&team<=2,"Unsupported original radio-message team");
    if(radioMessages_.size()>=4)radioMessages_.erase(radioMessages_.begin());radioMessages_.push_back({std::move(text),team});radioClock_=0;
}
void ConquestCaptureMessages::addKill(std::string text,int team,bool localVictim){
    if(localVictim)localKillText_=text;
    if(killMessages_.size()>=4)killMessages_.erase(killMessages_.begin());
    killMessages_.push_back({std::move(text),team});
    radioClock_=0;
}
void ConquestCaptureMessages::kill(const std::string& attacker,const std::string& victim,int team,
        bool friendly,const std::string& weapon,const MenuLexicon& lexicon,bool localVictim){
    if(friendly){addKill(attacker+" "+menuUTF8(lexicon.at("TEAM_KILL")),0,localVictim);return;}
    const std::string key=weapon.empty()?"DEFAULT_KILL_TEXT":weapon;
    const auto* label=lexicon.find(key);
    addKill(attacker+" ["+(label?menuUTF8(*label):key)+"] "+victim,team,localVictim);
}
void ConquestCaptureMessages::death(const std::string& player,const MenuLexicon& lexicon,bool localVictim){
    addKill(player+" "+menuUTF8(lexicon.at("DEATH")),0,localVictim);
}
void ConquestCaptureMessages::advance(float dt) {
    demand(std::isfinite(dt)&&dt>=0,"Invalid original message update interval");
    if(!radioMessages_.empty()){radioClock_+=dt;if(radioClock_>5){radioMessages_.erase(radioMessages_.begin());radioClock_=0;}}
    if(!killMessages_.empty()){killClock_+=dt;if(killClock_>5){killMessages_.erase(killMessages_.begin());killClock_=0;}}
    if(!messages_.empty()){clock_+=dt;if(clock_>5){messages_.erase(messages_.begin());clock_=0;}}
}
void ConquestCaptureMessages::bind(SpawnMenuView& view,const ConquestRoundText& profile,const std::string& alliedFlag,const std::string& axisFlag)const {
    view.numbers["KillMessage/ShowKillMessage"]=!localKillText_.empty();
    view.strings["KillMessage/KillMessage"]=localKillText_;
    auto& list=view.lists["Chat/ChatMessages"];list={};list.columns={0,30,600};list.chat=true;
    // resetMessageData424fb0 default slots: category2 at0; info at5;
    // radio at8. Original capacities4/2/3 leave those authored separators.
    list.rows.resize(std::max(size_t(5+messages_.size()),radioMessages_.empty()?size_t(0):8+radioMessages_.size()));
    auto rows=[&](const std::vector<Message>& messages,size_t start){
        for(size_t i=0;i<messages.size();++i){const auto& message=messages[i];auto& row=list.rows[start+i];row.resize(2);
            if(message.team){row[0].picture=message.team==1?axisFlag:alliedFlag;row[0].pictureRect={0,11,16,16};}
            row[1].text=message.text;row[1].rgba=profile.messageColors[message.team];
        }
    };
    rows(killMessages_,0);rows(messages_,5);rows(radioMessages_,8);
}
void bindConquestDebriefing(SpawnMenuView& view,const ConquestState& game,int team,const MenuLexicon& lexicon,const ConquestRoundText& profile,const std::string& alliedFlag,const std::string& axisFlag) {
    bindConquestDebriefingHeading(view,game,team,lexicon);
    view.numbers["StartingGame"]=0; // the local skirmish branch
    view.numbers["Debriefing/ShowHeading"]=1;
    view.strings["AlliedTicket"]=std::to_string(game.tickets()[2]);view.strings["AxisTicket"]=std::to_string(game.tickets()[1]);
    view.strings["AlliedTicketFlagLoad"]=alliedFlag;view.strings["AxisTicketFlagLoad"]=axisFlag;
    std::string body;
    if(!game.playing()&&game.victoryType()!=0&&(team==1||team==2)) {
        // Retail maps total victories to MajorVictory, and both major and
        // minor victories to MinorVictory; defeat selects the parallel pair.
        const unsigned index=(game.winner()==team?0:2)+(game.victoryType()==3?0:1);
        const auto& key=profile.debriefing[team][index];if(!key.empty())body=menuUTF8(lexicon.at(key));
    }
    view.strings["Debriefing/DebriefingText"]=std::move(body);
}
ConquestRoundAction conquestRoundAction(const std::string& function,bool ended) {
    if(!ended)return ConquestRoundAction::None;
    if(function=="ReplaySkirmish")return ConquestRoundAction::Replay;
    if(function=="DoneSkirmish")return ConquestRoundAction::Done;
    return ConquestRoundAction::None;
}
}
