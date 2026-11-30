// SPDX-License-Identifier: GPL-3.0-or-later
#include "server_soldier_actor.hpp"
#include "player_construction.hpp"
#include <cmath>
namespace bf {
struct ServerSoldierActors::Life {
    ObjectIdentityRegistry& ids;
    SoldierPreview& actor;
    ObjectIdentityEntry identity;
    std::shared_ptr<SoldierBodyVisualModel> body;
    std::list<ObjectNode> cameraNodes;
    std::list<ObjectNode*> selection;
    PlayerControlBinding pco;
    int32_t networkOwner=-1;
    SoldierPlayerOwner* player=nullptr;
    bool occupied=false;
    float field214=0,field21c=0,field13c=1;
    Life(ObjectIdentityRegistry& registry,Vfs& assets,SoldierPreview& actor,
        const SoldierVisualDefinition& visual,const AnimationStates& states,unsigned& variant)
        :ids(registry),actor(actor),identity{&actor.state().object},body(std::make_shared<SoldierBodyVisualModel>(assets,visual,states,variant)){
        for(const auto& camera:visual.cameras){
            // BFSoldier::getPcoId always returns zero. An unassigned direct
            // Camera inherits that ID during findCameras.
            if(camera.pcoId!=-1 && camera.pcoId!=0)continue;
            auto& node=cameraNodes.emplace_back();
            node.templateClass=0x9472;
            node.relative=camera.relative;
            node.parent=identity.object;
            node.flags=ObjectNode::poseDirty;
            selection.push_back(&node);
        }
        pco.cameras=[this]()->const std::list<ObjectNode*>&{return selection;};
        ids.constructIdentity(identity);
        actor.setWorldGridObjectId(identity.id);
    }
    ~Life(){ids.unregisterObject(identity);}
};
ServerSoldierActors::ServerSoldierActors(Vfs& assets,const Terrain& terrain,const Scene& scene,
        const ContactMaterials& contacts,const DamageMaterials& damage,ObjectIdentityRegistry& ids)
    :assets_(assets),terrain_(terrain),scene_(scene),contacts_(contacts),damage_(damage),ids_(ids),
    common_(assets.text("objects/soldiers/common/commonsoldierdata.inc")),
    settings_(SoldierPreviewSettings::load(common_)),cameras_(SoldierPoseCameras::load(common_)),
    look_(SoldierLookLimits::load(common_)),animations_(loadArmedAnimations(assets)){}
ServerSoldierActors::~ServerSoldierActors()=default;
std::unique_ptr<SoldierPreview> ServerSoldierActors::create(const IndependentSoldierSpawn& request){
    auto it=definitions_.find(request.soldierTemplate);
    if(it==definitions_.end())it=definitions_.emplace(request.soldierTemplate,
        SoldierVisualDefinition::load(assets_,request.soldierTemplate)).first;
    const auto& pose=request.creationWorld;
    auto actor=std::make_unique<SoldierPreview>(terrain_,scene_,contacts_,settings_.mass,settings_.drag,
        pose.columns[3].xyz,&animations_.definitions,&cameras_,std::atan2(pose.columns[2].x,pose.columns[2].z),&look_,true);
    auto& root=actor->state().object;root.world=pose;
    actor->configureHealth(common_,damage_);
    actor->configureParachute(common_);
    actor->setFirstPersonAnimation(false);
    auto life=std::make_unique<Life>(ids_,assets_,*actor,it->second,animations_.definitions,nextVariant_);
    const auto model=life->body;
    actor->observeBodyVisual([this,s=actor.get(),model,id=request.playerId,seat=uint64_t(0),clear=uint64_t(0)](float dt,const AnimationRandom&) mutable {
        if(seat!=s->seatAnimationSerial()){
            seat=s->seatAnimationSerial();model->body.setPelvisDisabled(s->pelvisAnimationDisabled());
        }
        if(clear!=s->ikClearSerial()){clear=s->ikClearSerial();model->body.clearAllIk();}
        const bool mounted=s->seated()&&!s->dead()&&mountedPose;
        if(mounted)mountedPose(id,*s,model->body,MountedSoldierIkBindings::Phase::BeforeBody);
        model->updateBody(*s->lowerAnimation(),*s->upperAnimation(),{s->look(),s->state().support.flags,dt,false},s->overlayAnimation());
        if(mounted)mountedPose(id,*s,model->body,MountedSoldierIkBindings::Phase::AfterBody);
    });
    actor->observeBoundVisual([s=actor.get(),model](float dt,const AnimationRandom& random){
        model->updateBound(dt,0,s->seated(),random);
    });
    actor->observeFaceAnimation([model](const auto& face,const auto& random){model->setFaceState(face,random);});
    actor->configureProjectileGeometry(assets_,it->second,[model]()->const SkeletalPose&{return model->body.skeleton();});
    demand(lives_.emplace(&root,std::move(life)).second,"Server soldier identity reused before removal");
    return actor;
}
SoldierPreview& ServerSoldierActors::pinLocal(SoldierPlayerOwner& owner,SoldierPreview& actor,const SoldierVisualDefinition& visual){
    auto [it,added]=localLives_.emplace(&actor.state().object,LocalLife{actor.pinLife(),&visual,&owner});
    demand(added,"Local soldier generation already registered");return *it->second.actor;
}
void ServerSoldierActors::releaseLocal(ObjectNode& root){localLives_.erase(&root);}
const SoldierVisualDefinition& ServerSoldierActors::definition(SoldierPreview& actor)const{
    if(auto i=localLives_.find(&actor.state().object);i!=localLives_.end())return *i->second.visual;
    return lives_.at(&actor.state().object)->body->definition;
}
const SoldierBodyVisualModel& ServerSoldierActors::body(SoldierPreview& actor)const{
    return *lives_.at(&actor.state().object)->body;
}
AiPlayerCameraBinding ServerSoldierActors::camera(SoldierPreview& actor,ObjectNode& selected)const{
    const auto& life=*lives_.at(&actor.state().object);
    demand(!life.selection.empty() && life.selection.front()==&selected,"Server soldier AI lost its selected camera");
    return {[&actor]{return actor.cameraObjectWorld();},{}};
}
bool ServerSoldierActors::owns(SoldierPreview& actor)const{return lives_.count(&actor.state().object)!=0;}
bool ServerSoldierActors::occupied(ObjectNode& root)const{return localLives_.count(&root)||lives_.at(&root)->occupied;}
void ServerSoldierActors::remove(SoldierPreview& actor){
    actor.observeBodyVisual({});actor.observeBoundVisual({});actor.observeFaceAnimation({});
    demand(lives_.erase(&actor.state().object)==1,"Unknown server soldier removal");
}
PlayerControlServices ServerSoldierActors::controls(PlayerControlServices other){
    PlayerControlServices p;
    p.queryObject=[this,other](ObjectNode& o){return lives_.count(&o)?&o:other.queryObject(o);};
    p.queryControl=[this,other](ObjectNode& o){
        auto i=lives_.find(&o);return i==lives_.end()?other.queryControl(o):&i->second->pco;};
    p.networkObject=[this,other](ObjectNode& o)->std::optional<PlayerNetworkObjectBinding>{
        auto i=lives_.find(&o);if(i==lives_.end())return other.networkObject(o);
        if(i->second->body->definition.networkableInfo.empty())return std::nullopt;
        // Ownership projection of the BFSoldierNetworkable component.
        return PlayerNetworkObjectBinding{&i->second->networkOwner};};
    p.handleMessage=[this,other](ObjectNode& o,int message,PlayerConstruction& player){
        auto i=lives_.find(&o);
        if(i==lives_.end()){other.handleMessage(o,message,player);return;}
        demand(message>=2 && message<=5,"Unsupported server soldier control message");
        // handleMessage runs on the addressed BFSoldier. During a control
        // transition that object can be a previous life retained by the server.
        auto& actor=i->second->actor;
        if(!actor.dead() && !(actor.lowerAnimation()->flags()&2)){
            i->second->field21c=i->second->field214=-1;
            // Only the root message fields are projected. Network packet and
            // presentation-only Bundle child consumers are separate owners.
        }
    };
    p.child=[this,other](ObjectNode& o){
        if(!lives_.count(&o))return other.child(o);
        // None of the admitted direct soldier visual/camera children have a
        // Flag or a nested Soldier template (the only recursing classes).
        const auto& nodes=lives_.at(&o)->body->definition.aiHierarchy;
        for(const auto& n:nodes)if(n.parentIndex==0)
            demand(n.type!="flag" && n.type!="bfsoldier","Unsupported recursive soldier network ownership");
        return static_cast<ObjectNode*>(nullptr);
    };
    p.templateClass=[this,other](ObjectNode& o){return lives_.count(&o)?0x9493u:other.templateClass(o);};
    return p;
}
SoldierPreview* ServerSoldierActors::actor(ObjectNode& root)const{
    if(auto local=localLives_.find(&root);local!=localLives_.end())return local->second.actor.get();
    auto it=lives_.find(&root);return it==lives_.end()?nullptr:&it->second->actor;
}
SoldierPlayerOwner* ServerSoldierActors::crewPlayer(ObjectNode& root)const{
    if(auto i=localLives_.find(&root);i!=localLives_.end()){
        auto* p=i->second.owner;return p->player.alive&&p->soldier() && &p->soldier()->state().object==&root?p:nullptr;
    }
    return lives_.at(&root)->player;
}
void ServerSoldierActors::enterCrew(SoldierPlayerOwner& owner,const std::function<void()>& selectControlAndPose){
    auto* actor=owner.soldier();
    demand(actor&&!actor->seated()&&bool(selectControlAndPose),"Soldier crew entry requires its on-foot life");
    auto& life=*lives_.at(&actor->state().object);
    demand(!life.player||life.player==&owner,"Soldier crew entry would overwrite a different player");
    auto* previous=life.player;life.player=&owner; // 0xcc8c4
    try{selectControlAndPose();}catch(...){life.player=previous;throw;}
    life.occupied=true; // 0xcc94c
}
void ServerSoldierActors::releaseDeadCrew(SoldierPlayerOwner& owner){
    demand(!owner.player.alive&&owner.soldier(),"Dead soldier crew release requires its actual life");
    auto& life=*lives_.at(&owner.soldier()->state().object);
    demand(!life.player||life.player==&owner,"Dead soldier crew release reached a different player's life");
    life.player=nullptr; // exitPlayer 0xccb98 leaves +254 unchanged
}
void ServerSoldierActors::enter(PlayerConstruction& player,SoldierPlayerOwner& owner,const PlayerControlServices& world,
        const std::function<void(SoldierPlayerOwner&)>& setSide,const std::function<uint32_t()>& sharedRand){
    demand(owner.bot && player.isAi() && player.nativeOwner()==&owner && owner.soldier(),"Server soldier entry lacks its AI player");
    auto& actor=*owner.soldier();auto& root=actor.state().object;auto& life=*lives_.at(&root);
    enterCrew(owner,[&]{
        demand(PlayerControlTransitions::setVehicle(player,&root,0,world) && owner.controlledObject()==&root,
            "BFSoldier entry failed to publish controlled soldier and camera");
        actor.setFirstPersonAnimation(false);
        life.body->body.resetForViewChange();
        actor.resetDefaultAnimations();
    });
    setSide(owner);
    life.field13c=std::min(1.f,std::fma(.009677419438958168f,float(sharedRand()&31),.7f));
    PlayerControlTransitions::setDefaultVehicle(player,&root);
}
}
