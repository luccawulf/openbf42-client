// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vfs.hpp"
#include <optional>
#include <simd/simd.h>
#include <array>
#include <vector>
#include <map>
#include <set>

namespace bf {
struct ConquestControlPointDefinition {
    std::string name,label,source;
    simd::float3 position={0,0,0};
    float radius=10,getTime=5,loseTime=5;
    int team=0,spawnGroup=-1,secondSpawnGroup=-1,objectSpawnerGroup=-1;
    // BFV addSpawnGroupId: more groups that always follow the owner, such as
    // the bots-only group seated in a base's helicopters and boats.
    std::vector<int> addedSpawnGroups;
    uint32_t minimumPlayers=1,onlyTakeableByTeam=0;
    std::array<uint32_t,3> areaValue={0,0,0};
    bool disableIfEnemyInside=false,disableWhenLosing=false;
    bool loseWhenEnemyClose=true,loseWhenNotClose=false,unableToChangeTeam=false;
    std::map<int,std::string> teamGeometry;
    bool command(const std::string&,const std::string&);
    void applyName(const std::vector<std::string>& arguments,std::map<std::string,std::string>& retained);
};
struct ConquestSettings {
    // The original server's initialized capacity, not the current population.
    int maxPlayers=16;
    float ticketRatio=1,minorVictory=.4f,majorVictory=.8f;
    std::array<uint32_t,3> authoredTickets={0,0,0};
    std::array<float,3> ticketLossPerMinute={0,0,0};
    uint32_t ticketLossPerDeath=1,timeLimitSeconds=0;
    // GameServer::init initializes effective +0x21c directly to 1000.
    // The explicit setter, if authored, applies the capacity factor.
    float endTicketLossPerMinute=1000;
    bool scaleEndTicketLoss=false;
    // Original +0x4ab: 0 compares normalized tickets, 1 forces team2,
    // other nonzero forces team1. Explicit caller input; not map inference.
    uint8_t forcedTimeLimitWinner=0;
    void command(const std::string&,const std::string&);
};
struct ConquestCatalog {
    ConquestSettings settings;
    std::vector<ConquestControlPointDefinition> points;
    // Effect roots referenced by the mode's executed client-side declarations.
    std::set<std::string> spawnerEffectResources;
    // Objects placed by the executed CTF host branch. Their concrete classes
    // are resolved when the same level's ordered template catalogue is ready.
    struct Placement {
        std::string name;
        simd::float3 position{},rotation{};
    };
    std::vector<Placement> modePlacements;
    bool captureTheFlag=false;
    // Bounded original base/init/conquest declaration projection, with
    // source/line diagnostics. Not the completed general CON interpreter.
    static ConquestCatalog load(Vfs&,const std::string& levelPrefix);
    static ConquestCatalog loadCoop(Vfs&,const std::string& levelPrefix);
    static ConquestCatalog loadScript(Vfs&,const std::string& levelPrefix,const std::string& modeScript,bool hosting=true);
};
// Projection shared by the standalone Conquest reader and the ordered host
// script interpreter. AI can see the control points actually placed so far.
class ConquestCatalogBuilder {
    ConquestCatalog catalog_;
    std::map<std::string,ConquestControlPointDefinition> definitions_;
    std::string current_;
    std::map<std::string,std::string> stringArguments_;
    std::array<bool,3> tickets_{}, rates_{};
public:
    const ConquestCatalog& catalog() const { return catalog_; }
    bool hasActiveControlPoint() const { return definitions_.count(current_)!=0; }
    void observe(const std::string& path, size_t lineNo, const std::string& command, const std::vector<std::string>& arguments,
        std::optional<size_t>& placedObject);
    ConquestCatalog finish(bool requireTicketSettings=true);
};
struct ConquestPlayer {
    int id=0,team=0;
    bool alive=false;
    // BFPlayer::getVehicle()->getPosition(): soldier on foot, controlled
    // PCO when mounted. One record per player, never per empty vehicle.
    simd::float3 controlledPosition={0,0,0};
};
struct ConquestControlPointState {
    int team=0,gettingTeam=0;
    // Original +0x184 values: neutral1, losing2, acquiring3, controlled4.
    int state=1;
    float getRemaining=0,loseRemaining=0;
    bool enabled=false;
};
enum class ConquestBindingChange { None,Enable,Disable };
struct ConquestControlEvent {
    size_t point=0;
    int previousTeam=0,team=0;
    bool teamChanged=false;
    ConquestBindingChange binding=ConquestBindingChange::None;
    std::vector<int> captureScorePlayers;
};
struct ConquestGroupAssignment {int group=-1,team=0;};
// CPEnable only updates the team-selected group; CPDisable clears both.
// BFV's list (+0x1e8 in bfv_linded CPEnable 0x87d7790) changes as a whole.
// Caller checks the original group's unableToChangeTeam inverse (+0x1d).
std::vector<ConquestGroupAssignment> conquestGroupAssignments(
    const ConquestControlPointDefinition&,const ConquestControlEvent&);
struct ConquestSpawnGroupInput {
    int team=0;
    uint32_t pointCount=0; // original SpawnGroup vector count +0x24, NOT getActive()
    bool teamCanChange=true; // original SpawnGroup+0x1d, constructor true
};
struct ConquestTeamAvailability {
    uint32_t groups=0;
    bool canGetAnotherGroup=false;
    bool alive=false;
};
std::array<ConquestTeamAvailability,3> conquestAvailability(
    const std::vector<ConquestSpawnGroupInput>&,const std::vector<ConquestPlayer>&);
class ConquestState {
    ConquestCatalog catalog_;
    std::vector<ConquestControlPointState> points_;
    std::array<int,3> tickets_={0,0,0};
    std::array<float,3> rate_={0,0,0},countdown_={0,0,0},initialTotal_={0,0,0};
    std::array<bool,3> bleeding_={false,false,false};
    float endRate_=1000;
    int winner_=-1,victory_=0;
    bool externalObjective_=false;
public:
    explicit ConquestState(ConquestCatalog);
    const ConquestCatalog& catalog() const{return catalog_;}
    const std::vector<ConquestControlPointState>& points() const{return points_;}
    const std::array<int,3>& tickets() const{return tickets_;}
    const std::array<float,3>& ticketCountdowns() const{return countdown_;}
    const std::array<bool,3>& bleeding() const{return bleeding_;}
    int winner() const{return winner_;} // -1 playing, 0 draw, 1/2 winner
    int victoryType() const{return victory_;} // 0 draw, 1/2/3 minor/major/total
    bool playing() const{return winner_==-1;}
    void useExternalObjective(bool active){externalObjective_=active;}
    void finishExternalObjective(int team);
    void updateCaptureScore(const std::array<int,3>& captures,const std::array<int,3>& points,
                            unsigned scoreLimit,double worldTime);
    // Initial owned points run control(0)/CPEnable during original init.
    std::vector<ConquestControlEvent> initialControlEvents() const;
    // ObjectManager frame phase AFTER rendering, separately from 30Hz logic.
    std::vector<ConquestControlEvent> advanceFrame(float dt,const std::vector<ConquestPlayer>&);
    // Called once per actual alive->dead transition, at killPlayer's ticket
    // stage. Returns deducted amount. AI/network always lose1; local human
    // uses authored ticketLossPerDeath. Never call for initial dead state.
    unsigned playerDied(int team,bool ai=false,bool networkGame=false);
    // GameServer gameStatusPlaying after physics/collisions/death processing.
    void advanceTickets(float dt,double worldTime,
        const std::array<ConquestTeamAvailability,3>&);
};
// Score::outputScore's aggregate row: Allies at the left, Axis at the
// right, neutral points in between. Excludes unableToChangeTeam points.
std::vector<int> conquestControlHud(const ConquestState&);
std::vector<int> conquestControlHud(size_t count,size_t allied,size_t axis);
// DebriefingMenu's original localization key; empty while playing.
std::string roundDebriefingHeading(int winner,int victoryType,int localTeam,int gameMode);
std::string conquestDebriefingHeading(const ConquestState&,int localTeam);
}
