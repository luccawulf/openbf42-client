// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "player_ownership.hpp"
#include "soldier_body_presentation.hpp"
#include "gameplay_audio.hpp"
#include "vehicle_weapon_presentation.hpp"
namespace bf {
class ConquestState;
struct VehicleModels;
class HandheldModel;
class SoldierFirstPersonModel;
enum class AiEncounterMode { Spectator,PlayAllied,FlagObjective };
struct AiEncounterShot { V3 origin,direction; size_t actor; };
// A two-combatant scenario with an explicit start, distinct from a Conquest server.
class AiInfantryEncounter {
    struct Impl;std::unique_ptr<Impl> impl_;
public:
    AiInfantryEncounter(Vfs&,const Terrain&,const Scene&,AiEncounterMode=AiEncounterMode::Spectator);
    ~AiInfantryEncounter();
    AiInfantryEncounter(const AiInfantryEncounter&)=delete;
    void step();
    void step(const SoldierPreviewInput&,bool reload=false);
    void finishDisplayFrame(float seconds);
    void refreshWeaponVisualPoses();
    bool humanControlled()const;
    const ConquestState* objectiveGame()const;
    const VehicleModels* objectiveModels()const;
    size_t objectiveIndex()const;
    const SoldierFirstPersonModel* firstPerson(size_t)const;
    const SoldierPlayerOwner& actor(size_t)const;
    const SoldierBodyVisualModel& body(size_t)const;
    const HandheldModel* heldModel(size_t)const;
    const std::string& soldierTemplate(size_t)const;
    uint64_t shots(size_t)const;
    std::string selectedBehavior(size_t)const;
    uint64_t frames()const;
    double time()const;
    const std::vector<AiEncounterShot>& shotEvents()const;
    std::vector<VehicleProjectileVisual> projectileVisuals(bool inFlightOnly=false)const;
    std::function<void(const VehicleWeaponEvent&)> weaponEvent;
    std::function<void(const GameplaySoundEvent&)> weaponSound;
};
}
