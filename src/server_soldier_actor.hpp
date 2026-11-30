// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_server_spawn_transaction.hpp"
#include "animation_script.hpp"
#include "object_identity_registry.hpp"
#include "player_control_transition.hpp"
#include "ai_player_owner.hpp"
#include "soldier_body_presentation.hpp"
#include "soldier_mounted_ik.hpp"

namespace bf {
// Per-level resources and per-life objects for the server's remote infantry.
// The actual BFPlayer owns each returned actor; visual and camera identities
// survive subsequent spawns until their own life is explicitly removed.
class ServerSoldierActors {
    struct Life;
    Vfs& assets_;
    const Terrain& terrain_;
    const Scene& scene_;
    const ContactMaterials& contacts_;
    const DamageMaterials& damage_;
    ObjectIdentityRegistry& ids_;
    std::string common_;
    SoldierPreviewSettings settings_;
    SoldierPoseCameras cameras_;
    SoldierLookLimits look_;
    AnimationScriptProfile animations_;
    std::map<std::string,SoldierVisualDefinition> definitions_;
    struct LocalLife {
        std::unique_ptr<SoldierPreview> actor;
        const SoldierVisualDefinition* visual;
        SoldierPlayerOwner* owner;
    };
    std::map<ObjectNode*,LocalLife> localLives_;
    unsigned nextVariant_=0;
    std::map<ObjectNode*,std::unique_ptr<Life>> lives_;
public:
    std::function<void(int,SoldierPreview&,SoldierBodyPose&,MountedSoldierIkBindings::Phase)> mountedPose;
    ServerSoldierActors(Vfs&,const Terrain&,const Scene&,const ContactMaterials&,const DamageMaterials&,
        ObjectIdentityRegistry&);
    ~ServerSoldierActors();
    ServerSoldierActors(const ServerSoldierActors&)=delete;
    std::unique_ptr<SoldierPreview> create(const IndependentSoldierSpawn&);
    SoldierPreview& pinLocal(SoldierPlayerOwner&,SoldierPreview&,const SoldierVisualDefinition&);
    void releaseLocal(ObjectNode&);
    const SoldierVisualDefinition& definition(SoldierPreview&)const;
    const SoldierBodyVisualModel& body(SoldierPreview&)const;
    const AnimationStates& animationStates()const{return animations_.definitions;}
    void remove(SoldierPreview&);
    bool occupied(ObjectNode&)const;
    SoldierPlayerOwner* crewPlayer(ObjectNode&)const;
    // BFSoldier +3f8 and +254 are independent. Enter publishes the player
    // before the control/view transition and sets occupied after it succeeds.
    void enterCrew(SoldierPlayerOwner&,const std::function<void()>& selectControlAndPose);
    // killPlayer's exitPlayer branch releases the BFPlayer while the corpse
    // still owns the occupied byte. Removal retires that life independently.
    void releaseDeadCrew(SoldierPlayerOwner&);
    bool owns(SoldierPreview&)const;
    SoldierPreview* actor(ObjectNode&)const;
    AiPlayerCameraBinding camera(SoldierPreview&,ObjectNode& selected)const;
    PlayerControlServices controls(PlayerControlServices other);
    void enter(PlayerConstruction&,SoldierPlayerOwner&,const PlayerControlServices&,
        const std::function<void(SoldierPlayerOwner&)>& setSide,const std::function<uint32_t()>& sharedRand);
};
}
