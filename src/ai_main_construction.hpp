// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_main_initialization.hpp"
#include "ai_main_update.hpp"
#include "ai_main_tail.hpp"
#include "ai_sound_effects.hpp"
#include "ai_bot_pool.hpp"
#include "ai_bot_object_map.hpp"
#include "ai_bot_pathfinding.hpp"
#include "ai_interpreter_setup.hpp"
#include "ai_bot_capacity.hpp"
#include "ai_main_children.hpp"
#include "ai_main_preparation.hpp"
#include "ai_strategic_settings.hpp"
#include "ai_render_resources.hpp"
#include "ai_bot_registration.hpp"
#include "server_player_creation.hpp"
namespace bf {
class AiMainConstruction;
class AiBotManagerConstruction;
class WorldMapSizeState;
class AiStrategicSide;
// Fields read by AISettings::hasActiveRenderer and the dedicated-server setter.
struct AiSetupRendererState {
    uint8_t active = 1;
    uint8_t dedicated = 0;
    void setDedicatedServer(uint8_t value) { active = 0; dedicated = value; }
};
// Distinct native interface identities preserve the original secondary-base
// relationship without pretending PPC this+4 is a native ARM64 pointer offset.
struct AiMainInterface {AiMainConstruction* owner;};
struct AiTimerInterface {AiMainConstruction* owner;};
struct AiBotManagerInterface {AiBotManagerConstruction* owner;};
struct AiBotModifierInterface {AiBotManagerConstruction* owner;};
struct AiMainGlobals {AiTimerInterface* timer=nullptr;AiMainInterface* main=nullptr;};
struct AiBotManagerGlobals {AiBotManagerInterface* manager=nullptr;AiBotModifierInterface* modifier=nullptr;};

// The already-constructed settings projections share one published identity.
// Reading a setting never executes an unrelated script or creates a fallback.
struct AiMainSettingsView {
    AiInterpreterSetup& interpreters;AiBehaviorRegistry& behaviors;
    AiWorldMapSettings& navigation;AiBotCapacitySettings& capacity;
    AiEnvironmentGridSettings& environment;
    const AiSetupRendererState* rendererSetup=nullptr;
    AiStrategicTurnSettings turn{};
};
class AiBotManagerConstruction {
    AiBotManagerInterface managerInterface_{this};
    AiBotModifierInterface modifierInterface_{this};
    struct Publication {
        AiBotManagerGlobals& globals;
        Publication(AiBotManagerGlobals&,AiBotManagerConstruction&);~Publication();
    } publication_;
    std::unique_ptr<AiBotRuntime> runtime_;
    std::unique_ptr<AiBotObjectMap> objectMap_;
    std::unique_ptr<AiBotPathfinding> paths_;
    AiMainInterface* capturedMain_=nullptr;
    std::unique_ptr<AiRetainedBotPool> pool_;
    bool complete_=false;
public:
    AiBotManagerConstruction(AiBotManagerGlobals&,AiMainGlobals&,AiPlayerSharedState&,AiRetainedBotPoolSources);
    ~AiBotManagerConstruction();
    AiBotManagerConstruction(const AiBotManagerConstruction&)=delete;
    AiMainInterface* capturedMain()const{return capturedMain_;}
    bool constructionComplete()const{return complete_;}
    AiBotRuntime& runtime();AiBotObjectMap& objectMap();AiBotPathfinding& paths();
    AiRetainedBotPool& pool();const AiRetainedBotPool& pool()const;
    // This constructor owner does not implement populated reset718204 or own
    // registered BotMain/BotInfo lifetimes. It only creates the actual unused
    // pool and queues; its destructor is separately labeled host cleanup.
};

struct AiMainConstructionSources {
    std::function<AiMainSettingsView*()> settings;
    std::function<uint8_t()> publishedBehaviorByte;
    std::function<AiRadioRuntime*()> publishedRadio;
    AiMainPreparationState* preparation=nullptr;
    AiPerformanceCounter performance;
    AiMainChildGlobals* children=nullptr;
    AiBotManagerGlobals* bots=nullptr;
    AiPlayerSharedState* players=nullptr;
    AiDebugRendererPublication* debug=nullptr;
    AiRenderResources* renderResources=nullptr;
    Vfs* assets=nullptr;std::string levelPrefix;
    AiAStarRandom pathRandom;
    AiEnvironmentGlobals* environment=nullptr;
    WorldMapSizeState* world=nullptr;
    const AiInformationGridProviders* information=nullptr;
    AiRenderUtil* renderUtil=nullptr;
    std::function<const AiBehaviorRegistry*()> publishedBehaviorManager = {};
};
// Concrete constructor/init checkpoint. It publishes real interfaces and owns
// the actual child components, including the sides later created by script.
// Populated Main reset and full AIConsole module lifetime are separate.
class AiMainConstruction {
    AiTimerInterface timerInterface_{this};AiMainInterface mainInterface_{this};
    struct Publication {
        AiMainGlobals& globals;
        Publication(AiMainGlobals&,AiMainConstruction&);~Publication();
    } publication_;
    AiMainConstructionSources sources_;
    AiMainBotRegistrationState registration_; // +3c/+48/+54/+60
    AiNewPlayerQueue newPlayers_; // +6c, borrowed players, separate from activation
    std::unique_ptr<AiMainInitialization> initialization_;
    AiMainActionState action_;
    AiMainTailState tail_;
    AiSoundEffects effects_;
    bool timeWritten_=false,complete_=false;
    std::unique_ptr<AiMainClock> clock_;
    std::unique_ptr<AiCollisionHandlerOwner> collision_;
    std::unique_ptr<AiPathfindingOwner> pathfinding_;
    std::unique_ptr<AiDebugRendererOwner> debug_;
    std::unique_ptr<AiBotManagerConstruction> bots_;
    std::optional<std::array<AiStrategicSide*,3>> strategic_;
    std::vector<std::unique_ptr<AiStrategicSide>> strategicAllocations_;
    int32_t strategicMapWidth_ = 32, strategicMapHeight_ = 32;
    bool interruptedStrategicCreation_ = false;
    std::vector<int> squadTeams_;
    bool includesStrategicSide(int32_t side) const;
    AiMainSettingsView& settings()const;
public:
    AiMainConstruction(AiMainGlobals&,AiMainConstructionSources);
    ~AiMainConstruction();
    AiMainConstruction(const AiMainConstruction&)=delete;
    bool constructionComplete()const{return complete_;}
    double gameTime()const;
    AiMainClock& clock();
    AiMainInitialization& initialization();
    AiCollisionHandlerOwner& collision();AiPathfindingOwner& pathfinding();
    AiDebugRendererOwner& debug();AiBotManagerConstruction& bots();
    AiMainActionState& actionState(){return action_;}
    AiMainTailState& tailState(){return tail_;}
    AiSoundEffects& effects(){return effects_;}
    AiMainBotRegistrationState& registrationState(){return registration_;}
    AiNewPlayerQueue& pendingPlayers(){return newPlayers_;}
    const auto& strategicAssociations()const{return strategic_;}
    int32_t numberOfSides() const { return settings().environment.sides(); }
    const AiWorldMapSettings& worldMapSettings()const{return settings().navigation;}
    const AiStrategicTurnSettings& turnSettings() const { return settings().turn; }
    int32_t strategicMapWidth() const { return strategicMapWidth_; }
    int32_t strategicMapHeight() const { return strategicMapHeight_; }
    void setStrategicMapDimension(bool xAxis, int32_t value);
    void createStrategicSides();
    // Battle Royale: the level's strategic layer still has two sides, so a squad is listed with its uniform's.
    void assignSquad(int squad,int team);
    AiStrategicSide* strategicSide(unsigned team) const;
    AiStrategicRoster* strategicRoster(unsigned team) const;
    std::string initialize(int unused);
};
// Only AIConsole+3c's Main creation/association and init70b18c. The independent
// interpreter factory registry, console publication and Game shutdown remain
// separate. Existing Main is a real early return, even before its init.
class AiConsoleMainOwner {
    AiMainGlobals& globals_;
    std::vector<std::unique_ptr<AiMainConstruction>> allocations_;
    AiMainConstruction* associated_=nullptr;
    bool failed_=false;
public:
    explicit AiConsoleMainOwner(AiMainGlobals& globals):globals_(globals){}
    bool init(int,AiMainConstructionSources);
    AiMainConstruction* activeMain() const { return globals_.main ? globals_.main->owner : nullptr; }
    AiMainConstruction* associatedMain()const{return associated_;}
    size_t retainedCount()const{return allocations_.size();}
    bool failed()const{return failed_;}
};
// 76aacc consumes already typed Console arguments. The text-to-typed command
// registry and complete AIConsole/module lifetime are separate upstream work.
int originalAiConsoleInitCommand(const std::vector<int32_t>& arguments,uint8_t& byteA0,
    const std::function<AiConsoleMainOwner*()>& publishedConsole,const AiMainConstructionSources&);
}
