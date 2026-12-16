// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote_actor_world143.hpp"
#include "scene.hpp"
#include "vehicle_audio.hpp"
#include "vehicle_turret.hpp"
#include "object_rotational149.hpp"
#include "player_construction.hpp"
#include "object_soldier151.hpp"
#include <cmath>
namespace bf {
namespace {CollisionTraversalContext& actualTraversal(const net::NetworkContentObjectServices136& s){
    demand(s.common.traversal,"Remote actor requires the retained level traversal owner");return *s.common.traversal;
}}
RemoteActorWorld143::RemoteActorWorld143(net::NetworkContentRuntime132& runtime,net::NetworkTextureLoading& textures,
    net::NetworkGeometryResources133& geometry,net::NetworkContentObjectServices136 services,
    const ObjectFreeCameraNetworkServices& network)
    :runtime_(runtime),traversal_(actualTraversal(services)),managerCameraPosition_(services.common.effects.cameraPosition),renderView_(services.common.lodRenderView),
     responses_(services.common.responses),world_(services.common.world),pcos_(services.common.pco.manager),dropTerrain_(services.kitDropTerrain),
     exactTime_(services.common.exactTime),framesBeforeSleep_(services.common.framesBeforeSleep),waterLevel_(services.common.projectile.waterLevel),simulationFps_(services.simulationFps),components_(network,[this](ObjectNode& object){return resources_?resources_->simpleOwner(object):nullptr;},services.common.framesBeforeSleep){
    soldierIdentities_=services.common.identities;
    services.common.projectile.scoutMarker=[this](ObjectNode& node,uint16_t id,bool placed){
        if(scoutMarker)scoutMarker(node,id,placed);
    };
    services.common.createNetworkable=[this](ObjectNode& object){components_.construct(object);};
    services.common.directNetworkablePresent=[this](ObjectNode& object){return components_.present(object);};
    services.common.unregisterKitWeapon=[this](ObjectNode& object){components_.unregisterKitWeapon(object);};
    services.common.removeNetworkable=[this](ObjectNode& object){components_.remove(object);};
    services.common.armorPartDetached=[this](ObjectNode& part){
        if(std::find(roots_.begin(),roots_.end(),&part)==roots_.end())roots_.push_back(&part);
    };
    services.common.clientArmorExplosion=[this](ObjectNode& source,const ArmorState& armor){
        const auto origin=source.worldPosition();
        GridResults hits;
        const float radius=armor.parameters.explosionRadius;
        queryCollisionSphereGrid(world_->collisionBinary().root(),world_->collisionQuad(),
            {CollisionCandidateRequest::Kind::Sphere,origin,{},radius,ObjectNode::rootFlag},hits);
        for(auto* hit:hits){
            auto& object=*hit->owner;
            if(object.templateClass!=0x9493)continue;
            auto* owner=resources_->simpleOwner(object);
            if(!owner||!owner->directArmorState())continue;
            auto speed=originalClientExplosionSoldierSpeed(origin-object.worldPosition(),radius);
            if(!speed)continue;
            if(auto* life=owner->soldier();life&&life->explicitCameraShake&&life->cameraShakeStates[0]>=0)
                life->explicitCameraShake->setCurrent(life->cameraShakeStates[0]);
            // PhysicsNode vtable +38 gets its old speed (unused); +40 overwrites it.
            if(auto* physics=owner->dynamicPhysics())physics->linear.velocity=*speed;
            else if(auto* point=owner->pointPhysics())point->linear.velocity=*speed;
        }
    };
    resources_=std::make_unique<net::NetworkContentObjectResources136>(runtime,textures,geometry,std::move(services));
}
RemoteActorWorld143::~RemoteActorWorld143()=default;
void RemoteActorWorld143::resetTree(ObjectNode& object){
    auto* owner=resources_->simpleOwner(object);demand(owner,"Remote reset requires the actual object physics owner");owner->resetPhysics();
    for(auto* child=object.child(traversal_);child;child=child->sibling)resetTree(*child);
}
ObjectNode& RemoteActorWorld143::create(const net::ServerCreateObjectEvent& event){
    const auto definition=runtime_.objects().find(event.templateId);demand(bool(definition),"Remote object template ID is not published");
    demand(event.networkId,"Remote object needs a server assigned ID");
    const auto transform=event.transform.value_or(net::ServerCreateObjectEvent::Transform{});
    for(float value:transform.position)demand(std::isfinite(value),"Invalid server creation position");
    for(float value:transform.rotation)demand(std::isfinite(value),"Invalid server creation rotation");
    auto created=resources_->create(definition);demand(created.object&&created.initialize,"Original remote class factory failed");
    auto& object=*created.object;roots_.push_back(&object);
    const simd::float3 position{transform.position[0],transform.position[1],transform.position[2]};
    const simd::float3 rotation{transform.rotation[0],transform.rotation[1],transform.rotation[2]};
    object.world.columns[3].xyz=position;object.updatePoseFlags(0x00500020);
    object.world=placementTransform(position,rotation);object.updatePoseFlags(0x00500020);
    object.world=placementTransform(position,rotation);object.updatePoseFlags(0x00500020);
    object.updateFlags(0x40000);created.initialize();resetTree(object);
    if(auto* life=owner(object)->soldier())life->selectReplicatedItem=[this,&object](int slot){selectItem(object,slot,true);};
    demand(components_.simple(object)||components_.soldier(object)||components_.projectile(object)||((definition->kit||definition->flag||definition->controlPoint||definition->objective)&&components_.vehiclePart(object)),
        "Remote object requires its implemented original network receive class");
    return object;
}
ObjectResponseRegistration* RemoteActorWorld143::response(ObjectNode& object)const{return resources_->response(object);}
SimpleObjectNetworkable* RemoteActorWorld143::component(ObjectNode& object)const{return components_.simple(object);}
const ObjectTemplateDeclaration* RemoteActorWorld143::definitionFor(ObjectNode& object)const{
    auto* owner=resources_->simpleOwner(object);return owner?owner->definition().get():nullptr;
}
const ObjectSoldierLife151* RemoteActorWorld143::soldierLife(ObjectNode& object)const{
    auto* owner=resources_->simpleOwner(object);return owner?owner->soldier():nullptr;
}
ObjectPcoConstruction143* RemoteActorWorld143::directPlayerControl(ObjectNode& object)const{
    auto* owner=resources_->simpleOwner(object);
    demand(owner,"Remote PCO query requires the actual object's constructor");
    if(auto* pco=owner->pco())return pco;
    // The concrete factory has already admitted this actor. Its constructor
    // supplies the interface for soldiers and vehicle stations.
    const auto& definition=*owner->definition();
    demand(!definition.pco&&!definition.soldierSkeleton,"Remote control object lacks its constructed player-control interface");
    return nullptr;
}
ObjectNetworkRegistrationServices RemoteActorWorld143::registration(){
    ObjectNetworkRegistrationServices s;
    auto owner=[this](ObjectNode& object){auto* result=resources_->simpleOwner(object);demand(result,"Remote descriptor lacks its real constructor owner");return result;};
    s.templateId=[owner](ObjectNode& object){return owner(object)->definition()->id();};
    s.templateClass=[owner](ObjectNode& object){return owner(object)->definition()->templateClass;};
    s.templateIdentity=[owner](ObjectNode& object)->const void*{return owner(object)->definition().get();};
    s.queryObject=[owner](ObjectNode& object){return &owner(object)->object();};
    s.child=[this](ObjectNode& object){return object.child(traversal_);};
    s.queryPco=[this](ObjectNode& object)->std::optional<ObjectNetworkPco>{
        if(auto* pco=directPlayerControl(object))return ObjectNetworkPco{&object,[pco]{return pco->id;}};
        return {};
    };
    s.rotationalTemplate=[owner](ObjectNode& object){return owner(object)->definition()->rotational.get();};
    s.vehiclePartComponent=[this](ObjectNode& object){return components_.vehiclePart(object);};
    s.positionComponent=[this](ObjectNode& object){return components_.position(object);};
    s.projectileComponent=[this](ObjectNode& object){return components_.projectile(object);};
    s.soldierComponent=[this](ObjectNode& object){return components_.soldier(object);};
    s.simpleComponent=[this](ObjectNode& object){return components_.simple(object);};return s;
}
void RemoteActorWorld143::visit(const std::function<void(ObjectNode&,const ObjectSimpleOwner136&)>& callback,Traversal mode,const RenderLodFrame* frame)const{
    demand(bool(callback),"Missing remote render visitor");
    // RenderSetup::renderWorld 5c6ce8..5c6d2c selects render comparisons only
    // during world drawing. The same graph is walked by network prediction.
    struct RestoreTraversal {
        CollisionTraversalContext& context;
        int previousComparison;
        const RenderLodFrame* previousFrame;
        ~RestoreTraversal(){context.comparisonLodValue=previousComparison;context.renderFrame=previousFrame;}
    } restore{traversal_,traversal_.comparisonLodValue,traversal_.renderFrame};
    traversal_.renderFrame=frame;
    if(mode==Traversal::Render)traversal_.comparisonLodValue=1;
    const auto visit=[&](const auto& self,ObjectNode& object)->void{
        // SeatObject::enter can attach the previous PCO while a player still
        // controls a FreeCamera. Its separate factory owns a meshless leaf.
        if(object.templateClass==0x948b)return;
        auto* owner=resources_->simpleOwner(object);demand(owner,"Remote rendering needs the actual object owner");
        if(owner->released()||object.destroyed)return;
        // Deactivation disables the root, leaving its meshes and LODs intact
        // for the next update. Cull the whole tree before selecting a child.
        // An attached flag also owns an independently animated subtree.
        // The local driver can be enabled without an active peer snapshot.
        if(mode==Traversal::Render&&(object.flags&1)&&(!object.parent||object.templateClass==0x949a))return;
        callback(object,*owner);
        if(mode==Traversal::AllLodLevels&&object.lod){
            for(auto* level:object.lod->children)if(level)self(self,*level);
        }else for(auto* child=object.child(traversal_);child;child=child->sibling)self(self,*child);
    };
    for(auto* root:roots_)if(!root->parent)visit(visit,*root);
}
void RemoteActorWorld143::discardReleasedOwners(){
    roots_.erase(std::remove_if(roots_.begin(),roots_.end(),[&](auto* root){
        return resources_->simpleOwner(*root)->released();
    }),roots_.end());
    resources_->discardReleasedOwners();
}
void RemoteActorWorld143::sampleVehicleSounds(PlayerConstruction* local,uint32_t componentClass){
    if(!world_)return;
    auto* camera=local?local->controlState().selectedCamera:nullptr;
    const auto* cameraOwner=camera?owner(*camera):nullptr;
    const auto* view=cameraOwner?cameraOwner->camera():nullptr;
    auto nearestStation=[this](ObjectNode* node){
        while(node&&!directPlayerControl(*node))node=node->parent;
        return node;
    };
    const auto* listenerStation=local&&view&&(view->viewMode==0||view->viewMode==3)
        ?nearestStation(local->controlState().controlled):nullptr;
    for(const auto& [id,node]:world_->updateObjects()){
        if(node->templateClass!=componentClass)continue;
        const auto* partOwner=owner(*node);
        if(!partOwner||partOwner->released())continue;
        const auto& declaration=*partOwner->definition();
        if(!declaration.sound||declaration.sound->performances().empty())continue;
        auto& root=node->root();
        const auto* body=owner(root);
        if(!body)continue;
        bool separate=false;simd::float3 velocity={0,0,0};
        if(auto* dynamic=body->dynamicPhysics()){separate=dynamic->separateUpdate;velocity=dynamic->linear.velocity;}
        else if(auto* point=body->pointPhysics()){separate=point->separateUpdate;velocity=point->linear.velocity;}
        const auto pose=node->worldTransform();
        const bool attach=declaration.sound->attachToListener&&listenerStation&&nearestStation(node)==listenerStation;
        if(node->templateClass==0x947d){
            const auto* rotation=partOwner->rotational();
            if(!rotation||!declaration.rotational||!simd_any(declaration.rotational->maximumSpeed!=0))continue;
            const float speed=originalRotationSoundSpeed(rotation->speeds,declaration.rotational->constantSpeed,rotation->allClipped);
            partOwner->sampleEngineSound({speed>0,speed,pose.columns[3].xyz,velocity,pose,attach,EngineSoundInput::Producer::Rotation});
            continue;
        }
        if(!partOwner->engine())continue;
        bool active=true;
        if(!separate){
            if(auto* simple=component(root))active=simple->state().field0c;
            else if(auto* projectile=components_.projectile(root))active=projectile->state().field0c;
            else if(auto* soldier=components_.soldier(root))active=soldier->state().field0c;
            else if(auto* part=components_.vehiclePart(root))active=part->state().field0c;
        }
        const auto& engine=partOwner->engine()->state();
        EngineSoundInput sample{active&&engine.running,engine.rpm,pose.columns[3].xyz,velocity,pose,attach};
        partOwner->sampleEngineSound(sample);
    }
}
void RemoteActorWorld143::advanceProjectileMessages(float seconds){components_.advanceProjectileMessages(seconds);}
void RemoteActorWorld143::destroyObjects(){
    for(auto* root:roots_)if(auto* projectile=components_.projectile(*root))projectile->stopPresentation();
    resources_->destroyAll();roots_.clear();
}
void RemoteActorWorld143::requestDestroy(ObjectNode& object){
    auto* owner=resources_->simpleOwner(object);demand(owner,"Remote destroy lacks its constructed object");
    if(auto* projectile=components_.projectile(object)){
        if(scoutMarker&&owner->definition()->projectile->damageType==3)scoutMarker(object,projectile->networkId(),false);
        projectile->stopPresentation();
    }
    owner->destroy();
}
bool RemoteActorWorld143::immediateDestroy(ObjectNode& object){return resources_->immediateDestroy(object);}
}
