// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <array>
#include <map>
#include <optional>
#include <string>

namespace bf {
class MenuLexicon;
class GameModActivation;
class Vfs;
struct SpawnMapProfile;
struct SpawnMenuView;

struct FrontMatchSettings {
    int team=2;
    unsigned players=16;
    float botSkill=.5f;
    std::array<float,3> teamRatio{0,1,1};
    int ticketLossPerDeath=1,cpuPercent=20;
    float ticketRatio=1,friendlyFire=1,spawnTime=20,spawnDelay=3,startDelay=0;
    float soldierSplashRatio=1,vehicleSplashRatio=1;
    unsigned timeLimit=0;
    unsigned scoreLimit=10;
    bool cooperative=false,versusAI=true;
    bool captureTheFlag=false;
    bool royale=false; // Battle Royale: the level's co-op data, every player a side of his own
    bool eagleCaptureTheFlag=false;
    std::string levelScript()const;
};
struct FrontSkirmishSettings {
    int aiSkill=2,botRatio=2,ticketRatio=2,deathPenalty=2,difficulty=1;
    int botPercent=100,cpuPercent=20;
    bool allowNoseCamera=true;
    std::optional<int> connectionProfile;

    bool set(const std::string& binding,float value);
    FrontMatchSettings match(unsigned basePlayers,int team)const;
    static FrontSkirmishSettings load(const std::filesystem::path& modSettingsDirectory,
        const std::string& profile="Default");
    static FrontSkirmishSettings load(const GameModActivation&,const std::string& profile="Default");
    static std::optional<unsigned> levelPlayers(Vfs&,const std::string& levelPrefix,int team,Vfs* sharedFiles=nullptr);
    void bind(SpawnMenuView&,std::optional<unsigned> hostedBotCount={},
        std::optional<unsigned> levelPlayers={})const;
    void bindWelcome(SpawnMenuView&,const MenuLexicon&,const SpawnMapProfile* teams=nullptr,
        int soldierFriendlyFirePercent=100,std::optional<float> multiplayerTicketRatio={})const;
};
// CreateGameMenu retains original binding names so the authored fields and
// saved CON settings share one producer. Network-only fields stay read-only.
struct FrontCreateSettings {
    struct Mode { int value;const char* label; };
    static constexpr int royaleMode=5; // ours: after the original's own
    bool coopRules()const{const int type=int(numbers.at("Host/Create/GameType"));return type==4||type==royaleMode;}
    inline static constexpr Mode modes[]={{2,"CONQUEST"},{4,"COOP"},{1,"CTF"},{royaleMode,"BATTLE ROYALE"}};
    float spawnDelay=3,roundDelay=10,soldierSplashRatio=1,vehicleSplashRatio=1;
    std::map<std::string,float> numbers;
    std::map<std::string,std::string> strings;
    static FrontCreateSettings load(const std::filesystem::path& modSettingsDirectory);
    static FrontCreateSettings load(const GameModActivation&);
    void bind(SpawnMenuView&)const;
    FrontMatchSettings match(int team)const;
    static bool editable(const std::string& binding);
};
}
