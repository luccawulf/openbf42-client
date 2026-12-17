// SPDX-License-Identifier: GPL-3.0-or-later
#include "front_skirmish.hpp"
#include "ai_startup.hpp"
#include "game_mods.hpp"
#include "server_player_creation.hpp"
#include "menu_font.hpp"
#include "spawn_map.hpp"
#include "spawn_menu.hpp"
#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <set>

namespace bf {
std::string FrontMatchSettings::levelScript()const {
    // Setup::startSinglePlayerGame 0x5dac5c..0x5dacc0 chooses the original team script.
    // Multiplayer Create chooses its selected mode instead.
    if(royale)return "Coop.con"; // bots need a co-op script's navigation
    if(captureTheFlag)return "Ctf.con";
    if(cooperative)return "Coop.con";
    if(versusAI)return team==1?"SinglePlayerAxis.con":"SinglePlayerAllied.con";
    return "Conquest.con";
}

namespace {
std::optional<int> integer(const AiStartupCommand& cmd){
    if(cmd.args.size()!=1)return {};
    const auto& word=cmd.args.front();
    int value=0;
    auto parsed=std::from_chars(word.data(),word.data()+word.size(),value);
    if(parsed.ec!=std::errc{}||parsed.ptr!=word.data()+word.size())return {};
    return value;
}
std::optional<std::string> looseFile(const std::filesystem::path& settings,const std::string& name){
    const auto relative=std::filesystem::path(name).lexically_normal();
    if(relative.empty()||relative.is_absolute()||*relative.begin()=="..")return {};
    std::ifstream file(settings/relative,std::ios::binary);
    if(!file)return {};
    return std::string(std::istreambuf_iterator<char>(file),{});
}
std::optional<std::string> gameSettingsFile(const GameModActivation& active,const std::string& name){
    const auto relative=std::filesystem::path(name).lexically_normal();
    if(relative.empty()||relative.is_absolute()||*relative.begin()=="..")return {};
    const auto path=active.resolveFile((std::filesystem::path("Settings")/relative).generic_string());
    if(path.empty())return {};
    std::ifstream file(path,std::ios::binary);if(!file)return {};
    return std::string(std::istreambuf_iterator<char>(file),{});
}
// getPercentageOfBots / 100, setMaxNrOfPlayers, then truncation and 64-player cap.
int population(unsigned base,int percentage){
    const float count=float(base)*(float(percentage)/100.f);
    if(count>=64.f)return 64;
    if(count<=float(INT32_MIN))return INT32_MIN;
    return int(count);
}
}
static FrontSkirmishSettings loadSkirmish(const std::function<std::optional<std::string>(const std::string&)>& read,const std::string& profile){
    FrontSkirmishSettings result;
    AiStartupConsole console(read,
        [&](const AiStartupCommand& cmd)->AiStartupCommandResult{
            const auto name=canonical(cmd.name);
            const auto value=integer(cmd);if(!value)return {};
            if(name=="game.setskirmishaiskill")result.aiSkill=*value;
            else if(name=="game.setskirmishbotratio")result.botRatio=*value;
            else if(name=="game.setskirmishnroflives")result.deathPenalty=*value;
            else if(name=="game.setskirmishdifficulty")result.difficulty=*value;
            else if(name=="game.setskirmishpercentageofbots")result.botPercent=*value;
            else if(name=="game.setskirmishpercentageofcpu")result.cpuPercent=*value;
            else if(name=="game.setconnection"&&*value>=1&&*value<=4)result.connectionProfile=*value+1;
            else if(name=="game.serverallownosecam")result.allowNoseCamera=*value!=0;
            else return {};
            return {AiStartupCommandStatus::Applied,{}};
        });
    for(const auto* file:{"SinglePlayerSettings.con","GeneralOptions.con"}){
        const auto relative=std::filesystem::path("Profiles")/profile/file;
        if(read(relative.generic_string()))console.run({relative.generic_string(),{}});
        else console.run({std::string("Default/")+file,{}});
    }
    // GeneralOptions::loadGeneralOptions dispatches this active mod script.
    // On the CD it forwards to a Custom profile created by a writable install.
    console.run({"GeneralOptions.con",{}});
    console.run({"ServerSettings.con",{}});
    return result;
}
FrontSkirmishSettings FrontSkirmishSettings::load(const std::filesystem::path& settings,const std::string& profile){
    return loadSkirmish([&](const auto& file){return looseFile(settings,file);},profile);
}
FrontSkirmishSettings FrontSkirmishSettings::load(const GameModActivation& active,const std::string& profile){
    return loadSkirmish([&](const auto& file){return gameSettingsFile(active,file);},profile);
}
std::optional<unsigned> FrontSkirmishSettings::levelPlayers(Vfs& files,const std::string& prefix,int team,Vfs* sharedFiles){
    if(team!=1&&team!=2)return {};
    ServerPlayerCreationRecords server;server.initializePlayerCounters();
    std::optional<unsigned> result=unsigned(server.maximumPlayers());
    AiStartupConsole console([&](const std::string& file)->std::optional<std::string>{
        if(files.contains(file))return files.text(file);
        if(sharedFiles&&sharedFiles->contains(file))return sharedFiles->text(file);
        return {};
    },[&](const AiStartupCommand& cmd)->AiStartupCommandResult{
        if(canonical(cmd.name)!="game.maxnrofplayers")return {};
        auto count=integer(cmd);if(!count||*count<=0)return {};
        result=unsigned(*count);
        return {AiStartupCommandStatus::Applied,{}};
    });
    console.relativePaths=true;console.constant=originalAiStartupConstant;
    const auto root=std::filesystem::path(prefix);
    const auto script=root/(team==1?"SinglePlayerAxis.con":"SinglePlayerAllied.con");
    // GameServer::init initializes capacity16 (0x3e53b0); game and level
    // startup can replace it before the selected team script runs.
    if(!console.run({"bf1942/game/init.con",{}})||!console.run({(root/"init.con").generic_string(),{}})||
        !console.run({script.generic_string(),{"host"}}))return {};
    return result;
}
bool FrontSkirmishSettings::set(const std::string& key,float value){
    int* field=nullptr;
    if(key=="Skirmish/SkirmishAiSkill")field=&aiSkill;
    else if(key=="Skirmish/SkirmishBotRatio")field=&botRatio;
    else if(key=="Skirmish/SkirmishNrOfLives")field=&deathPenalty;
    else if(key=="Skirmish/SkirmishDifficultyLevel")field=&difficulty;
    else if(key=="Options/General/SkirmishPercentageOfBots")field=&botPercent;
    else if(key=="Options/General/SkirmishPercentageOfCpu")field=&cpuPercent;
    if(!field)return false;
    *field=int(value);return true;
}
FrontMatchSettings FrontSkirmishSettings::match(unsigned base,int team)const{
    demand(team==1||team==2,"Invalid singleplayer team");
    FrontMatchSettings out;out.team=team;
    const int total=population(base,botPercent);demand(total>0,"Singleplayer population must be positive");
    out.players=unsigned(total);out.cpuPercent=cpuPercent;
    const int lives[]={1,5,10,20};out.ticketLossPerDeath=deathPenalty>=1&&deathPenalty<=4?lives[deathPenalty-1]:5;
    const std::array<float,2> ratios[]={{{1,1}},{{3,4}},{{1,2}},{{1,3}}};
    const auto r=botRatio>=1&&botRatio<=4?ratios[botRatio-1]:ratios[0];
    out.teamRatio[team]=r[0];out.teamRatio[3-team]=r[1];
    out.botSkill=aiSkill>=1&&aiSkill<=4?float(aiSkill)*.25f:.5f;
    return out;
}
void FrontSkirmishSettings::bind(SpawnMenuView& view,std::optional<unsigned> bots,std::optional<unsigned> base)const{
    auto& n=view.numbers;
    n["Skirmish/SkirmishAiSkill"]=aiSkill;
    n["Skirmish/SkirmishBotRatio"]=botRatio;
    n["Skirmish/SkirmishTicketRatio"]=ticketRatio;
    n["Skirmish/SkirmishNrOfLives"]=deathPenalty;
    n["Skirmish/SkirmishDifficultyLevel"]=difficulty;
    n["Skirmish/SkirmishCustom"]=difficulty==1;
    const auto total=uint32_t(aiSkill)+uint32_t(botRatio)+uint32_t(deathPenalty);
    // The original adds 32-bit words, then converts the signed sum to float.
    const auto signedTotal=total>INT32_MAX?int64_t(total)-0x100000000LL:int64_t(total);
    const float overall=(float(signedTotal)/3.f)*25.f;
    n["Skirmish/SkirmishOverallDifficulty"]=overall>=2147483648.f?float(INT32_MAX):
        overall<=float(INT32_MIN)?float(INT32_MIN):float(int32_t(overall));
    int percent=botPercent;
    if(bots&&*bots<64&&base&&*base&&population(*base,percent)!=int(*bots+1)){
        // Hosted counts are a port option. Show the lowest legal edit-field
        // percentage producing that exact total, including the human.
        for(int candidate=50;candidate<=400;++candidate)
            if(population(*base,candidate)==int(*bots+1)){percent=candidate;break;}
    }
    n["Options/General/SkirmishPercentageOfBots"]=percent;
    n["Options/General/SkirmishPercentageOfCpu"]=cpuPercent;
}
void FrontSkirmishSettings::bindWelcome(SpawnMenuView& view,const MenuLexicon& lexicon,
        const SpawnMapProfile* teams,int soldierFriendlyFirePercent,std::optional<float> multiplayerTicketRatio)const{
    auto& s=view.strings;
    s["InfoMenu/InfoMenuGeneralInfo1"]=std::to_string(soldierFriendlyFirePercent)+"%";
    s["InfoMenu/InfoMenuGeneralInfo2"]=menuUTF8(lexicon.at(allowNoseCamera?"INFO_MENU_ON":"INFO_MENU_OFF"));
    // SingleplayerMenu::getNumberOfLives maps the four positions separately.
    // Its default branch returns the input unchanged.
    const int lives[]={1,5,10,20};
    const auto count=deathPenalty>=1&&deathPenalty<=4?lives[deathPenalty-1]:deathPenalty;
    // BriefingMenu 0x441934/0x442308: Conquest/Coop use the actual
    // ticket ratio times100, truncated, with a percentage suffix.
    s["InfoMenu/InfoMenuGeneralInfo3"]=multiplayerTicketRatio?
        std::to_string(int(float(*multiplayerTicketRatio*100.f)))+"%":std::to_string(count);
    for(int side:{1,2}){
        const auto binding=side==1?"AxisTicketFlagLoad":"AlliedTicketFlagLoad";
        s[binding].clear();
        if(!teams)continue;
        const auto entry=teams->teams.find(side);
        if(entry!=teams->teams.end())s[binding]=entry->second.ticketIcon;
    }
}
static FrontCreateSettings loadCreate(const std::function<std::optional<std::string>(const std::string&)>& read){
    FrontCreateSettings out;
    out.numbers={{"Host/Create/ScoreLimit",10},{"Host/Create/RotationTime",0},
        {"Host/Create/NrOfRounds",5},{"Host/Create/SpawnTime",20},{"Host/Create/GameTime",0},
        {"Host/Create/MaxPlayers",32},{"Host/Create/Dedicated",0},{"Host/Create/FriendlyFire",50},
        {"Host/Create/Tickets",100},{"Host/Create/AttackerTicketsModifier",100},
        {"Host/Create/GameStartDelay",20},{"Host/Create/AlliedTeamRatio",1},{"Host/Create/AxisTeamRatio",1},
        {"Host/Create/Coop/CoopAiSkill",75},{"Host/Create/Coop/CoopCpu",20},{"Host/Create/GameType",2}};
    out.strings={{"Host/Create/ServerName",""},{"Host/Create/Password",""}};
    const std::map<std::string,std::string> keys={
        {"game.servername","ServerName"},{"game.serverpassword","Password"},
        {"game.servermaxplayers","MaxPlayers"},{"game.serverscorelimit","ScoreLimit"},
        {"game.servernumberofrounds","NrOfRounds"},{"game.serverspawntime","SpawnTime"},
        {"game.servergametime","GameTime"},{"game.servergamestartdelay","GameStartDelay"},
        {"game.serversoldierfriendlyfire","FriendlyFire"},{"game.serverticketratio","Tickets"},
        {"game.serveralliedteamratio","AlliedTeamRatio"},{"game.serveraxisteamratio","AxisTeamRatio"},
        {"game.servercoopaiskill","Coop/CoopAiSkill"},{"game.servercoopcpu","Coop/CoopCpu"},
        {"game.objectiveattackerticketsmod","AttackerTicketsModifier"}};
    AiStartupConsole console(read,
        [&](const AiStartupCommand& cmd)->AiStartupCommandResult{
            const auto name=canonical(cmd.name);
            const auto found=keys.find(name);
            if(found==keys.end()){
                const auto value=integer(cmd);if(!value)return {};
                if(name=="game.serverspawndelay")out.spawnDelay=*value;
                else if(name=="game.servergameroundstartdelay")out.roundDelay=*value;
                else if(name=="game.serversoldierfriendlyfireonsplash")out.soldierSplashRatio=*value/100.f;
                else if(name=="game.servervehiclefriendlyfireonsplash")out.vehicleSplashRatio=*value/100.f;
                else return {};
                return {AiStartupCommandStatus::Applied,{}};
            }
            if(cmd.args.size()!=1)return {};
            const auto key="Host/Create/"+found->second;
            if(out.strings.count(key))out.strings[key]=cmd.args.front();
            else if(auto value=integer(cmd))out.numbers[key]=*value;
            else return {};
            return {AiStartupCommandStatus::Applied,{}};
        });
    console.run({"ServerSettings.con",{}});return out;
}
FrontCreateSettings FrontCreateSettings::load(const std::filesystem::path& directory){
    return loadCreate([&](const auto& name){return looseFile(directory,name);});
}
FrontCreateSettings FrontCreateSettings::load(const GameModActivation& active){
    return loadCreate([&](const auto& name){return gameSettingsFile(active,name);});
}
void FrontCreateSettings::bind(SpawnMenuView& state)const{
    for(const auto& [key,value]:numbers)state.numbers[key]=value;
    for(const auto& [key,value]:strings)state.strings[key]=value;
}
bool FrontCreateSettings::editable(const std::string& key){
    static const std::set<std::string> supported={"Host/Create/ServerName","Host/Create/MaxPlayers",
        "Host/Create/GameTime","Host/Create/SpawnTime","Host/Create/GameStartDelay",
        "Host/Create/ScoreLimit","Host/Create/NrOfRounds","Host/Create/FriendlyFire",
        "Host/Create/Tickets","Host/Create/AlliedTeamRatio","Host/Create/AxisTeamRatio",
        "Host/Create/Coop/CoopAiSkill","Host/Create/Coop/CoopCpu"};
    return supported.count(key)!=0;
}
FrontMatchSettings FrontCreateSettings::match(int team)const{
    FrontMatchSettings out;out.team=team;
    out.players=unsigned(numbers.at("Host/Create/MaxPlayers"));out.cooperative=coopRules();out.versusAI=out.cooperative;
    out.royale=numbers.at("Host/Create/GameType")==royaleMode;
    out.captureTheFlag=numbers.at("Host/Create/GameType")==1;
    out.scoreLimit=unsigned(numbers.at("Host/Create/ScoreLimit"));
    out.soldierSplashRatio=soldierSplashRatio;out.vehicleSplashRatio=vehicleSplashRatio;
    out.botSkill=numbers.at("Host/Create/Coop/CoopAiSkill")/100.f;
    out.cpuPercent=int(numbers.at("Host/Create/Coop/CoopCpu"));
    out.teamRatio={0,numbers.at("Host/Create/AxisTeamRatio"),numbers.at("Host/Create/AlliedTeamRatio")};
    out.ticketRatio=numbers.at("Host/Create/Tickets")/100.f;out.friendlyFire=numbers.at("Host/Create/FriendlyFire")/100.f;
    // SpawnTime is the server wave interval, not the fixed respawn delay.
    out.spawnTime=numbers.at("Host/Create/SpawnTime");out.spawnDelay=spawnDelay;
    out.startDelay=numbers.at("Host/Create/GameStartDelay");
    out.timeLimit=unsigned(numbers.at("Host/Create/GameTime"))*60;
    return out;
}

}
