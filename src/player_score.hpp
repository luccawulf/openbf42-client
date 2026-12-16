// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "spawn_menu.hpp"
#include <cstdint>
namespace bf {
enum class PlayerScoreEvent : unsigned {FlagCapture=0,Attack=1,Defence=2,Kill=3,Death=4,DeathNoMessage=5,TeamKill=6,Spawned=7,Objective=8,ObjectiveTeamKill=9};
struct PlayerScoreTotals {
    // Original BFPlayer +b0..cc / TeamScore +00..1c order.
    enum Counter {Deaths,Kills,FlagCaptures,Defences,Objectives,ObjectiveTeamKills,Attacks,TeamKills};
    std::array<int32_t,8> count{};
    int32_t total=0;
};
struct PlayerScoreRecord {
    int id=0,team=0;
    std::string name;
    double connectedTime=0;
    PlayerScoreTotals current,cumulative;
};
struct PlayerScoreWeights {
    int32_t death=-1,kill=3,teamKill=-3,flagCapture=20,attack=5,defence=5,objective=5,objectiveTeamKill=-15;
    // Game::load selects the original mode-specific script, falling back to
    // the ordinary file only when the specialized file cannot be opened.
    // This bounded reader rejects unsupported CON rather than inventing it.
    static PlayerScoreWeights load(Vfs&,int originalGameMode);
    void applyScript(const std::string&,const std::string& source);
};
class PlayerScoreState {
    std::vector<PlayerScoreRecord> players_;
    std::array<PlayerScoreTotals,3> teamCurrent_{},teamCumulative_{};
public:
    PlayerScoreWeights weights;
    // Caller preserves PlayerManager registration order and supplies the
    // actual setIsConnected clock. Duplicate identities are not new players.
    void addPlayer(int id,std::string name,int team,double connectedTime);
    PlayerScoreRecord* player(int id);
    const PlayerScoreRecord* player(int id)const;
    const std::vector<PlayerScoreRecord>& players()const{return players_;}
    const auto& teamCurrent()const{return teamCurrent_;}
    const auto& teamCumulative()const{return teamCumulative_;}
    bool event(int playerId,PlayerScoreEvent,int gameStatus,std::optional<int> authoredWeight={});
    // BFPlayer::resetStats + ScoreManager::reset: preserve cumulative totals.
    // Ticket state remains in ConquestState, not duplicated here.
    void resetRound();
    std::vector<int> rankedPlayers()const;
};
// Original local row for menu modes0/1/4, debriefing kind!=3. No hit/weapon/
// destroyed-vehicle values are inferred from score counters. Those statistics
// require their separate original attribution streams.
void bindLocalPlayerDebriefing(SpawnMenuView&,const PlayerScoreState&,int localId,
    const std::string& alliedFlag,const std::string& axisFlag,int menuMode=0,int debriefingKind=0);
void bindNetworkDebriefingPlayers(SpawnMenuView&,const PlayerScoreState&,const std::string& alliedFlag,
    const std::string& axisFlag,const std::function<int(int)>& ping);
std::vector<std::string> personalDebriefingTextures();
struct ScoreboardParticipant {int team,kit;bool bot,alive,local=false;uint32_t ping=0;};
struct ScoreboardTeam {PlayerScoreTotals current;unsigned players=0;};
std::string scoreboardKitPicture(int kit,bool bot,bool alive);
void bindPlayerScoreboard(SpawnMenuView&,const PlayerScoreState&,
    const std::function<std::optional<ScoreboardParticipant>(int)>& participant,
    const std::array<ScoreboardTeam,3>* receivedTeams=nullptr);
}
