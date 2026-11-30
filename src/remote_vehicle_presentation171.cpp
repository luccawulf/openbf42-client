// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote_actor_world143.hpp"
#include "object_engine149.hpp"
#include "vehicle_turret.hpp"
#include "object_landing_gear153.hpp"
#include "object_rotational149.hpp"
#include "object_response_dynamic140.hpp"
#include "object_initialization.hpp"
#include "vehicle_engine_visuals.hpp"
#include "object_animated_template150.hpp"

namespace bf {
namespace {
std::optional<V3> velocityOf(ObjectSimpleOwner136& root){
    if(auto* body=root.dynamicPhysics())return body->linear.velocity;
    if(auto* point=root.pointPhysics())return point->linear.velocity;
    return {};
}
}

void RemoteActorWorld143::updateAircraftParts(float step,ObjectNode* separatelySimulated){
    if(!world_)return;
    for(const auto& [id,node]:world_->updateObjects()){
        if(node->templateClass!=0x9476&&node->templateClass!=0x94ae)continue;
        auto* part=owner(*node);
        if(!part||part->released()||node->destroyed||(node->flags&1))continue;
        if(auto* engine=part->engine()){
            if(!(part->definition()->engine->type&1))continue;
            // PhysicsEngine 0x4d418: only the first child and its comparison selector.
            auto* pivot=child(*node);
            if(!pivot||!pivot->lod||!pivot->lod->selectorClass)continue;
            const float rpm=engine->state().rpm;
            pivot->lod->comparisonValue=std::abs(rpm);
            if(auto* selected=child(*pivot))
                originalSetObjectRelativeTransformation(*selected,VehicleEngineVisual::rollSelected(selected->relativeTransform(),rpm));
        }else if(!separatelySimulated||&node->root()!=separatelySimulated){
            updateLandingGear(*node,*part,step);
        }
    }
}
void RemoteActorWorld143::updateLandingGear(ObjectNode& node,ObjectSimpleOwner136& part,float step){
    auto* gear=part.landingGear();if(!gear||!dropTerrain_||!waterLevel_)return;
    const auto& limits=*part.definition()->landingGear;
    float rpm=limits.downRPM;
    for(auto* parent=node.parent;parent;parent=parent->parent){
        auto* ancestor=owner(*parent);
        if(ancestor&&ancestor->engine()){rpm=ancestor->engine()->state().differentialRPM(0);break;}
    }
    const auto position=node.worldPosition();
    const float height=position.y-std::max(dropTerrain_(position.x,position.z).first,waterLevel_());
    if(height<limits.downHeight&&rpm<=limits.downRPM)gear->retract=false;
    if(height>limits.upHeight&&rpm>=limits.upRPM)gear->retract=true;
    auto* root=owner(node.root());if(!root)return;
    const float sign=gear->retract?1.f:-1.f;
    part.advanceClientRotation({sign,sign,sign},step,velocityOf(*root));
}

void RemoteActorWorld143::updateWorldVisuals(float seconds){
    visit([&](ObjectNode& node,const ObjectSimpleOwner136& part){
        if(node.templateClass==0x9493){
            if(!(node.flags&1))updateSoldierVisual(node,seconds);
            return;
        }
        const auto& animated=part.definition()->animated;
        if(!animated)return;
        const bool componentDriven=!animated->childBones.empty()||animated->textureSpeed.x!=0||animated->textureSpeed.y!=0;
        const bool stateDriven=(node.flags&0x2000)&&part.animationInstance();
        const bool handTargets=(node.flags&0x2003)==0x2002&&!animated->skeletonIK.empty();
        if(!componentDriven&&!stateDriven&&!handTargets)return;
        // Soldier selectors own their bodies and equipped hierarchies separately.
        for(auto* ancestor=&node;ancestor;ancestor=ancestor->parent)
            if((ancestor->flags&1)||ancestor->templateClass==0x9493)return;
        if(componentDriven||stateDriven)owner(node)->animatedVisualUpdate(seconds);
        if(handTargets)updateMountedHands(node,*animated);
    },Traversal::Render);
}

namespace {
V3 sampledRotation(const ObjectSimpleOwner136& part,const ObjectStationCamera150* selected,const AiPlayerInput& sample){
    const auto& d=*part.definition()->rotational;
    const bool toggle=selected&&selected->definition->toggleMouseLook,looking=sample.test(11);
    const bool critical=part.criticallyDamaged();V3 input{};
    for(unsigned i=0;i<3;++i){
        const unsigned channel=d.input[i];
        if(channel==55||d.maximumSpeed[i]==0)continue;
        if(toggle&&((looking&&channel<3)||(!looking&&(channel==4||channel==5))))continue;
        const float value=sample.get(channel);
        input[i]=critical?float(.2*double(value)):value;
    }
    return input;
}
}

void RemoteActorWorld143::sampleStationMotion(ObjectNode& station,const AiPlayerInput& input,bool replay,float seconds){
    auto* control=directPlayerControl(station);
    auto* controller=owner(station);
    if(!control||!controller||station.destroyed||controller->destroyedByDamage())return;
    const auto sampled=VehicleTurretInput::sample(input);
    auto* selected=control->selectedCamera();
    auto* view=selected?owner(*selected):nullptr;
    auto* camera=view?view->camera():nullptr;
    for(auto* object:control->inputObjects){
        auto* part=owner(*object);if(!part)continue;
        if(object->templateClass==0x947d){
            part->rotational()->inputs=sampledRotation(*part,camera,input);
        }else if(!replay){
            if(auto* motor=part->engine())if(auto* ground=std::get_if<CarEngine>(&motor->drive))ground->sampleInput(sampled);
        }
    }
    // The original correction samples the whole station first, then calls
    // performHandleUpdate on the same active child list with flag 4.
    if(replay)updateControlledObject(station,nullptr,seconds,true);
}

void RemoteActorWorld143::sampleStationCamera(PlayerConstruction& player,const AiPlayerInput& sample,float seconds,
        const net::ServerGameRulesEvent* latestRules){
    auto* controlled=player.controlState().controlled;
    auto* selected=player.controlState().selectedCamera;
    if(!controlled||!selected||!selected->parent)return;
    auto* part=owner(*selected);auto* camera=part?part->camera():nullptr;
    auto* station=owner(*controlled);
    auto* root=owner(controlled->root());
    if(!camera||!station||!station->pco()||station->soldier()||!root)return;
    const auto& d=*camera->definition;
    const auto& startupRules=runtime_.content().rules;
    const auto* rules=latestRules?latestRules:startupRules?&*startupRules:nullptr;
    // GameClient::predictPlayerTriggers 0x404004–0x40440c. Local prediction uses the same
    // authored camera gates and terrain/history as a subsequent BFPlayer field 18.
    if(rules&&rules->externalViews){
        auto set=[&](int mode,bool outside=false){
            stationViewMode(*selected,mode,outside,player.identity().defaultVehicle())();
        };
        if(sample.test(26)){
            if(camera->viewMode==3&&rules->allowNoseCam&&!camera->outsideHud&&simd_any(d.outsideHudOffset!=V3{0,0,0}))set(3,true);
            else{
                const int previous=camera->viewMode;
                for(int n=1;n<=19;++n){
                    const int mode=(previous+n)%19;
                    set(mode);
                    if(camera->viewMode==(mode==0?3:mode))break;
                }
            }
        }
        if(sample.test(30))set(3,rules->allowNoseCam&&camera->viewMode==3&&!camera->outsideHud);
        if(sample.test(31))set(12);
        if(sample.test(32))set(13);
        if(sample.test(33))set(14);
    }
    if(camera->temporaryTime!=-1){
        if(sample.test(10)||sample.test(9))clearTemporaryCamera(*selected);
        return;
    }
    const bool looking=sample.test(11);
    const bool recenter=d.toggleMouseLook&&!looking;
    const auto input=sampledRotation(*part,camera,sample);
    part->advanceClientRotation(input,seconds,velocityOf(*root),recenter);
}
}
