// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <simd/simd.h>

namespace bf {
class Vfs;
struct Terrain;
struct VehicleModels;
struct VehicleProjectileVisual;
class VehicleDynamics;
class ConquestState;
struct ConquestControlEvent;
class JeepLiveWorld;
class SoldierPlayerOwner;
class SoldierPreview;
class AiBotMainOwner;
class SoldierBodyVisualModel;
struct FrontMatchSettings;

// Runs the hosted roster on the caller's thread. The client's Coop placements
// and Conquest state outlive the session and remain authoritative for both.
class AiHostedRound {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    AiHostedRound(Vfs&,const std::filesystem::path& levelArchive,const Terrain&,
        const VehicleModels&,ConquestState&,JeepLiveWorld&,std::array<uint32_t,2> videoDimensions,unsigned requestedBots,uint32_t& spawnRandomState,uint32_t uniformSeed,
        const float* vehicleFieldOfView=nullptr,const FrontMatchSettings* match=nullptr); // FOV borrowed; match copied for the round.
    ~AiHostedRound();
    AiHostedRound(const AiHostedRound&)=delete;
    void step();
    void setBudgetSampler(std::function<double(double)>);
    struct SoldierLife {
        SoldierPreview* actor;
        const SoldierBodyVisualModel* body;
        const SoldierPlayerOwner* owner; // Null after the BFPlayer has taken another life.
    };
    std::vector<SoldierLife> soldierLives() const;
    void updateDisplayFrame(float seconds);
    void finishDisplayFrame(float seconds);
    void refreshWeaponVisualPoses();
    void sendPlayerRadio(unsigned message,bool broadcast);
    float botRadioStrength(size_t bot,unsigned message) const;
    void applyControlEvent(const ConquestControlEvent&);
    size_t botCount() const;
    // Battle Royale: send a bot to a place. False while he is dead or between seats.
    // Fighting whoever he meets on the way, getting there first, nothing but running, or minding his own business.
    enum class Pace {Fight,Go,Run,Quiet};
    bool sendBot(size_t bot,simd::float3 place,float radius,Pace=Pace::Fight);
    // Takes the nearest kit within reach, as pressing the pickup key would. The original's move order ends some five
    // metres short of a place, its pickup key reaches one.
    bool pickUpKit(size_t bot,float reach);
    // Whether the level's own navigation lets a soldier stand here.
    bool walkable(float x,float z)const;
    struct SetupObservation {float botSkill;double cpuQuotient;int maximumPlayers;std::array<float,2> teamRatio;std::string levelScript;std::array<float,2> scriptedTicketLossPerMinute;};
    SetupObservation setupObservation() const; // Reads the effective server/AI owners.
    struct Observation {bool seenLocalSoldier;size_t incomingProjectiles;int planBehavior=-1;bool changingEquipment=false,seenLocalControlled=false,targetingLocalControlled=false;uint32_t fireTargetTypes=0;};
    Observation botObservation(size_t)const;
    const std::string& botName(size_t) const;
    double botConnectedTime(size_t) const;
    SoldierPlayerOwner& bot(size_t) const;
    // Uses ordinary server validation and equipment notifications when an
    // audit needs to isolate behavior in an already occupied root station.
    AiBotMainOwner& auditBotController(size_t bot);
    bool auditBotVehicleExit(size_t bot);
    // Explicit strategic server command; does not assert a human E decision.
    void auditBotStrategicTransfer(size_t bot);
    bool auditBotVehicleEntry(size_t bot,size_t model,size_t station=0);
    const SoldierBodyVisualModel* body(size_t) const;
    VehicleDynamics* vehicle(size_t modelIndex) const;
    std::vector<VehicleProjectileVisual> projectileVisuals(bool inFlightOnly=false) const;
    unsigned ticks() const;
};
}
