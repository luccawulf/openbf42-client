// SPDX-License-Identifier: GPL-3.0-or-later
// Both interfaces resolve the original command against the same player, seat and flags.
- (bf::RadioContext)radioContext {
    bf::RadioContext context;
    if(remoteLevel){
        auto* world=remoteLevel->remoteWorld();auto* player=world?world->localPlayer():nullptr;
        auto* control=player?player->controlState().controlled:nullptr;
        if(!control)return context;
        context.hasLocalPlayer=true;context.alive=player->alive();
        context.controlledIsSoldier=control==player->identity().defaultVehicle();
        context.controlledVehicleCategory=world->occupiedVehicleCategory();
        context.controlledIsPlayerControl=context.controlledVehicleCategory.has_value();
        context.controlledPosition=control->worldPosition();
    }else if(jeepWorld&&physicsPreview){
        context.hasLocalPlayer=true;context.alive=jeepWorld->playerState().alive;
        context.controlledIsSoldier=!jeepWorld->driving();context.controlledIsPlayerControl=jeepWorld->driving();
        context.controlledPosition=jeepWorld->controlledObjectWorld(*physicsPreview).columns[3].xyz;
        if(auto model=jeepWorld->drivenModel())if(auto seat=jeepWorld->occupiedControlNode())
            context.controlledVehicleCategory=bf::vehicleCategory(jeepWorld->modelDefinition(*model).nodes[*seat]);
    }
    for(const auto& point:spawnMapProfile.controlPoints){
        if(context.controlPoints.size()<=point.controlPointIndex)context.controlPoints.resize(point.controlPointIndex+1);
        context.controlPoints[point.controlPointIndex]=point.position;
    }
    if(!context.controlPoints.empty())radioControls.numberOfControlPoints=int(context.controlPoints.size());
    return context;
}
- (BOOL)canUseRadioWheel {
    if(eagleHud||!radioWheel.enabled||!mouseCaptured||!focused||frontFrame||spawnMenu.visible||ingameChat.active()||
       scoreboardHeld||gameplayMap.fullscreen||infantryEncounter||!previewProblem.empty())return NO;
    if(remoteLevel){
        auto* world=remoteLevel->remoteWorld();auto* local=world?world->localPlayer():nullptr;
        return local&&local->alive()&&world->simulationActive()&&local->controlState().controlled&&
            ![self showingRemoteResults]&&world->controlMap()!=bf::RemoteControlMap::Camera;
    }
    return jeepWorld&&physicsPreview&&jeepWorld->playerState().alive&&!physicsPreview->dead()&&
        (!jeepWorld->conquestState()||jeepWorld->conquestState()->playing());
}
- (unsigned)spottedRadioCall {
    if(!radioCamera||!radioProjectionY)return 0;
    auto* remote=remoteLevel?remoteLevel->remoteWorld():nullptr;
    const auto& camera=*radioCamera;const auto eye=camera.columns[3].xyz;
    const float range=std::min({nameTagRanges.aim,fog.viewDistance,fog.enabled?fog.end:fog.viewDistance});
    if(!(range>1))return 0;
    if(eye.y<terrain.facetedCollisionSurfaceAt(eye.x,eye.z).height)return 0;
    const bf::ObjectNode* selfRoot=nullptr;
    std::map<bf::ObjectNode*,unsigned> calls;
    struct Candidate {float offset,distance;bf::V3 delta;bf::ObjectNode* root;unsigned call;};
    std::vector<Candidate> candidates;
    auto add=[&](bf::ObjectNode& control,int kit){
        auto& root=control.root();
        if(&root==selfRoot||root.destroyed||(root.flags&1)||calls.count(&root))return;
        unsigned call=0;
        const bool soldier=control.templateClass==0x9493;
        if(soldier)call=kit==0?21:16;
        else if(root.templateClass==bf::playerControlTemplateClass){
            if(remote){
                auto* owner=remote->simpleOwner(root);
                const auto definition=owner?owner->definition():nullptr;
                if(definition&&definition->pco)call=bf::vehicleSpottedCall(definition->pco->vehicleType,definition->pco->vehicleCategory);
            }else if(auto model=jeepWorld->modelForObject(root)){
                const auto& node=jeepWorld->modelDefinition(*model).nodes.front();
                if(node.type=="playercontrolobject"){
                    const auto type=node.properties.find("setvehicletype");
                    call=bf::vehicleSpottedCall(type==node.properties.end()?20:bf::originalVehicleTypeValue(type->second),bf::vehicleCategory(node));
                }
            }
        }
        if(!call)return;
        calls.emplace(&root,call);
        const auto pose=remote?remote->displayTransform(root):root.worldTransform();
        const auto delta=pose.columns[3].xyz-eye;
        const float forward=simd_dot(delta,camera.columns[2].xyz);
        if(forward<=0)return;
        const float distance=simd_length(delta);if(distance>range)return;
        const bf::V2 uv={simd_dot(delta,camera.columns[0].xyz),simd_dot(delta,camera.columns[1].xyz)};
        const float offset=simd_length(uv)*radioProjectionY*300.f/forward;
        if(offset<=32.f)candidates.push_back({offset,distance,delta,&root,call});
    };
    if(remote){
        const auto* local=remote->localPlayer();if(!local||!local->controlState().controlled)return 0;
        selfRoot=&local->controlState().controlled->root();
        for(const auto& subject:remote->nameTagSubjects())if(subject.team>0&&subject.team!=local->team()){
            const auto* life=remote->soldierLife(*subject.controlled);
            add(*subject.controlled,life?life->kitId:-1);
        }
    }else if(jeepWorld){
        const auto& local=jeepWorld->playerState();
        if(auto* controlled=jeepWorld->playerControlledObject(local.id))selfRoot=&controlled->root();
        auto visit=[&](const bf::SoldierPlayerOwner* owner){
            if(!owner||!owner->player.alive||owner->player.id==local.id||owner->player.team<=0||owner->player.team==local.team)return;
            auto* subject=owner->controlledObject();
            if(!subject)subject=jeepWorld->playerControlledObject(owner->player.id);
            if(subject&&!(subject->flags&1))add(*subject,owner->primarySoldierKitClass);
        };
        if(jeepWorld->hostedDamagePlayers.empty())for(const auto& owner:jeepWorld->playerOwners().records())visit(owner.get());
        else for(const auto* owner:jeepWorld->hostedDamagePlayers)visit(owner);
    }
    if(calls.empty())return 0;
    auto trace=[&](const bf::M4& ray,float length,bool* clear){
        return remote?remoteLevel->nameTagTarget(ray,length,selfRoot,clear):
            jeepWorld->weaponProjectiles().nameTagTarget(ray,length,selfRoot,clear);
    };
    if(auto* hit=trace(camera,range,nullptr)){
        auto direct=calls.find(&hit->root());
        if(direct!=calls.end())return direct->second;
    }
    std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){
        return std::tie(a.offset,a.distance)<std::tie(b.offset,b.distance);
    });
    for(const auto& target:candidates){
        if(target.distance<=0)continue;
        auto ray=camera;ray.columns[2].xyz=target.delta/target.distance;
        bool clear=false;auto* hit=trace(ray,target.distance,&clear);
        if(clear||(hit && &hit->root()==target.root))return target.call;
    }
    return 0;
}
