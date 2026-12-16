// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "conquest.hpp"
#include "vehicle_graph.hpp"
#include "gameplay_audio.hpp"
namespace bf {
// Retained ControlPoint hierarchy. The pole, animated child and sound owner
// keep their identities across team changes; only first-child geometry changes.
class ConquestFlagObject {
    const VehicleModels& catalog;
    const VehicleModels::ControlPointRender& definition;
    VehicleModel model_;
    std::unique_ptr<VehicleCollisionGraph> graph_;
    int team_=INT32_MIN;
public:
    ConquestFlagObject(const VehicleModels&,const ConquestControlPointDefinition&,int team);
    ConquestFlagObject(const VehicleModels&,const std::string& name,M4 pose,int team);
    void selectTeam(int);
    VehicleCollisionGraph& graph(){return *graph_;}
    const VehicleModel& model() const{return model_;}
};
struct ConquestFlagSoundBinding {
    uint64_t owner=0;
    size_t point=0,node=0;
    std::string performance;
    M4 pose=matrix_identity_float4x4;
};
struct ConquestFlagSoundCatalog {
    std::vector<ConquestFlagSoundBinding> objects;
    std::vector<std::string> issues;
    static ConquestFlagSoundCatalog load(Vfs&,const VehicleModels&,const ConquestCatalog&,GameplaySoundBank&);
};
class ConquestFlagSounds {
    ConquestFlagSoundCatalog catalog;
    bool initialized=false;
public:
    explicit ConquestFlagSounds(ConquestFlagSoundCatalog c):catalog(std::move(c)){}
    // Once after object initialization (idempotent). Team selection does not
    // recreate inherited SimpleObject sound performances or restart loops.
    void initialize(GameplaySoundScene&);
    void stop(GameplaySoundScene&);
    const ConquestFlagSoundCatalog& definition() const{return catalog;}
};
}
