// SPDX-License-Identifier: GPL-3.0-or-later
- (void)playCollectibleSound:(const std::string&)performance at:(std::optional<bf::V3>)point {
    if(performance.empty()||!vehicleAudio)return;
    bf::GameplaySoundEvent event;
    event.owner=(uint64_t(4)<<60)+4;event.performance=performance;
    event.attachToListener=!point;
    if(point)event.position=*point;
    vehicleAudio->sound(event);
}
- (BOOL)applyVehicleSupply:(const bf::MapCollectibles::Definition&)item vehicle:(bf::VehicleDynamics&)vehicle {
    auto* health=vehicle.armorFor(0);
    if(!health||health->destroyed||health->removed||health->hitpoints<=0)return NO;
    if(item.resource==bf::MapCollectibles::Resource::FuelCan){
        auto* mobile=dynamic_cast<bf::PassiveVehiclePhysics*>(&vehicle);
        if(!mobile||!mobile->addImportedFuel(float(item.amount)))return NO;
    }else{
        if(item.resource!=bf::MapCollectibles::Resource::RepairKit||health->hitpoints>=health->maxHitpoints)return NO;
        health->heal(float(item.amount));
    }
    [self playCollectibleSound:item.vehiclePerformance at:vehicle.graph.nodes[0]->object.worldPosition()];
    return YES;
}
- (BOOL)useCarriedVehicleSupply:(BOOL)cycle {
    if(!collectibles||!physicsPreview||!jeepWorld||physicsPreview->dead()||!jeepWorld->playerState().alive||
       jeepWorld->driving()||spawnMenu.visible)return NO;
    if(cycle&&eagleHud)eagleItemMenuUntil=(demoReader?demoSeconds:CACurrentMediaTime())+5;
    if(!collectibles->selectedSupply()&&!(cycle&&eagleHud))return NO;
    if(cycle)collectibles->cycleSupply();
    else if(collectibles->selectedSupply()->resource==bf::MapCollectibles::Resource::Parachute){
        if(!physicsPreview->openCarriedParachute())return NO;
        [self playCollectibleSound:collectibles->selectedSupply()->vehiclePerformance at:physicsPreview->state().object.worldPosition()];
    }else{
        const auto& soldier=physicsPreview->state().object.worldTransform();
        const auto facing=physicsPreview->cameraWorld().columns[2].xyz;
        // CE UseActiveItem accepts the first usable vehicle within its source radius
        // plus 12 units, with a normalized forward projection greater than 0.2.
        bool used=false;
        for(size_t i=0;i<jeepWorld->modelCount();++i){
            if(jeepWorld->modelRemoved(i))continue;
            auto& vehicle=jeepWorld->dynamics(i);
            const auto* mesh=vehicle.graph.geometryMesh(0);
            if(!mesh)continue;
            const auto delta=vehicle.graph.nodes.front()->object.worldPosition()-soldier.columns[3].xyz;
            // The original project radius is 1.01 times the greatest source vertex distance.
            const auto scale=vehicle.graph.model.nodes[0].meshScale;
            float radiusSquared=0;
            for(const auto& part:mesh->parts)for(const auto& vertex:part.vertices)
                radiusSquared=std::max(radiusSquared,simd_length_squared(vertex.position*scale));
            if(!mesh->collisionLods.empty())for(const auto& vertex:mesh->collisionLods.front().vertices)
                radiusSquared=std::max(radiusSquared,simd_length_squared(vertex.position*scale));
            const float radius=1.01f*std::sqrt(radiusSquared);
            if(!bf::MapCollectibles::inUseRange(delta,facing,radius))continue;
            if([self applyVehicleSupply:*collectibles->selectedSupply() vehicle:vehicle]){
                collectibles->consumeSupply();used=true;break;
            }
        }
        if(!used)return NO;
    }
    if(demoWriter)demoFrame.actions.push_back({cycle?bf::demo::Gesture::CycleSupply:bf::demo::Gesture::UseSupply});
    return YES;
}
- (void)configureCollectibles {
    if(!collectibles&&!hasEagleFootsteps&&!eagleCtf)return;
    if(eagleCtf){
        eagleCtf->reset(frontMatchSettings&&frontMatchSettings->eagleCaptureTheFlag);
        if(jeepWorld->conquestState())jeepWorld->conquestState()->useExternalObjective(eagleCtf->playing);
    }
    if(collectibles)collectibles->reset();
    jeepWorld->updateMapCollectibles=[owner=(__bridge void*)self,lastStep=uint64_t(0),previousCue=0u](bf::SoldierPreview& soldier,double time)mutable{
        Renderer* r=(__bridge Renderer*)owner;
        auto& world=*r->jeepWorld;
        // Player ground contact at 41668d/41674d feeds 417140 a surface
        // switch. Its 28-tick clock only emits while the player supplies input.
        const uint64_t step=(uint64_t(world.frames())*91/75)/28;
        if(r->hasEagleFootsteps&&step!=lastStep&&world.playerState().alive&&!world.driving()&&!soldier.dead()
                &&soldier.state().support.hasContact()&&soldier.hasEagleMovementInput()&&!(soldier.lowerAnimation()->flags()&8)){
            const auto file=r->terrain.prefix+"/openbf42/steps/"+(soldier.state().support.terrain?"terrain":"solid")+".ssc";
            [r playCollectibleSound:file at:soldier.state().object.worldPosition()];
        }
        lastStep=step;
        if(r->hasEagleMovementSounds&&r->vehicleAudio){
            constexpr uint64_t voiceOwner=(uint64_t(4)<<60)+6;
            const unsigned pose=soldier.eagleWaterOrFallPose();
            const bool live=world.playerState().alive&&!world.driving()&&!soldier.dead();
            const unsigned cue=live&&!soldier.parachuteOpen()?(pose==11?2u:pose==12&&(soldier.lowerAnimation()->flags()&8)?1u:0u):0u;
            bf::GameplaySoundEvent sound;sound.owner=voiceOwner;sound.position=soldier.state().object.worldPosition();
            if(cue!=previousCue){
                if(previousCue==2&&soldier.parachuteOpen()){
                    const auto audible=r->vehicleAudio->audibleGameplaySources();
                    if(std::any_of(audible.begin(),audible.end(),[=](const auto& v){return v.owner==voiceOwner;}))
                        [r playCollectibleSound:"objects/ce/player/pust.ssc" at:sound.position];
                }
                r->vehicleAudio->stopGameplaySounds(voiceOwner);
            }
            if(cue){
                sound.performance=cue==1?"objects/ce/player/cswim.ssc":"objects/ce/player/grfall.ssc";
                sound.continuous=true;r->vehicleAudio->sound(sound);
            }
            previousCue=cue;
        }
        if(!r->collectibles&&!r->eagleCtf)return;
        std::optional<bf::GeometryBounds> actor;
        const auto model=world.drivenModel();
        if(!world.playerState().alive||soldier.dead()||soldier.removed()){
            if(r->collectibles)r->collectibles->clearSupplies();
        }
        else if(model){
            auto& vehicle=world.dynamics(*model);
            if(const auto* mesh=vehicle.graph.geometryMesh(0)){
                auto& root=vehicle.graph.nodes.front()->object;
                const auto bounds=mesh->bounds.rescaled(bf::V3{1,1,1},vehicle.graph.model.nodes[0].meshScale);
                actor=bf::MapCollectibles::sweptBox(bounds,root.worldTransform(),vehicle.body.linear.velocity/30.f);
            }
        }else if(!soldier.seated()){
            const auto position=soldier.state().object.worldPosition();
            const auto priorPosition=position-soldier.state().physics.velocity/30.f;
            actor=bf::GeometryBounds{simd_min(priorPosition,position)+bf::V3{-.4f,-1,-.4f},
                                     simd_max(priorPosition,position)+bf::V3{.4f,.8f,.4f}};
        }
        if(r->eagleCtf&&r->eagleCtf->playing){
            const auto tick=world.eagleWorldTick();
            for(auto& flag:r->eagleCtf->flags)if(flag.wave)flag.wave->advance(tick);
            const auto apply=[&](const bf::RespawnPlayer& player,bool alive,bool foot,const std::optional<bf::GeometryBounds>& bounds){
                auto event=r->eagleCtf->update(player.id,player.team,alive,foot,bounds);
                if(!event)return;
                auto& wave=r->eagleCtf->flags[event->flagTeam].wave;
                if(wave&&event->action!=bf::EagleCtf::Action::Take)wave->reset(tick);
                if(event->points)r->personalScores.event(player.id,event->action==bf::EagleCtf::Action::Capture?
                    bf::PlayerScoreEvent::FlagCapture:bf::PlayerScoreEvent::Attack,1,event->points);
                const auto cue=bf::EagleCtf::cue(*event);
                if(auto line=r->eagleCtf->dialogue.find(cue);line!=r->eagleCtf->dialogue.end()){
                    [r presentChatText:line->second team:player.team];
                    [r playCollectibleSound:"sound/ce/ctf/"+cue+".ssc" at:std::nullopt];
                }
            };
            apply(world.playerState(),actor.has_value(),!model,actor);
            for(const auto* owner:world.hostedDamagePlayers){
                if(!owner||owner->player.id==world.playerState().id)continue;
                auto* actor=owner->soldier();auto* object=owner->controlledObject();
                if(!object&&actor)object=&actor->state().object;
                const bool alive=owner->player.alive&&actor&&!actor->dead()&&!actor->removed()&&object;
                const bool foot=alive&&object==&actor->state().object;
                std::optional<bf::GeometryBounds> bounds;
                if(alive){
                    const auto p=object->worldPosition();const auto old=foot?p-actor->state().physics.velocity/30.f:p;
                    bounds=bf::GeometryBounds{simd_min(p,old)+bf::V3{-.4f,-1,-.4f},simd_max(p,old)+bf::V3{.4f,.8f,.4f}};
                }
                apply(owner->player,alive,foot,bounds);
            }
            if(const auto winner=r->eagleCtf->roundResult(r->personalScores.teamCurrent(),world.eagleWorldTick()))
                world.conquestState()->finishExternalObjective(*winner);
        }
        if(!r->collectibles)return;
        r->collectibles->step(time,actor,[&](const bf::MapCollectibles::Definition& item){
            using Kind=bf::MapCollectibles::Resource;
            if(model&&item.vehicleSupply())return bool([r applyVehicleSupply:item vehicle:world.dynamics(*model)]);
            if(item.vehicleSupply()||item.resource==Kind::Parachute){
                if(model||!r->collectibles->carry(item))return false;
            }else if(item.resource==Kind::Armor){
                if(model||!soldier.takeEagleArmor(item.amount,item.absorption))return false;
            }else if(item.resource==Kind::Health){
                if(model)return false;
                auto* armor=soldier.obstacleArmor();
                if(!armor||armor->hitpoints<=0||armor->hitpoints>=armor->maxHitpoints)return false;
                armor->heal(armor->maxHitpoints*float(item.amount)/float(item.capacity));
            }else{
                if(model&&uint32_t(item.resource)>=16)return false;
                auto* inventory=world.soldierInventory();
                if(!inventory)return false;
                // REFSetVehicleStat adds to the seated player's 16-bit ammo store.
                // Only the on-foot script sends the separate authored capacity command.
                const unsigned limit=model?unsigned(INT16_MAX):item.capacity;
                const bool supplied=inventory->collectEagleEquipment(uint32_t(item.resource),item.amount,limit);
                if(model)return true;
                if(!supplied)return false;
            }
            if(!item.message.empty())r->conquestMessages.gameInfo(item.message,world.playerState().team);
            [r playCollectibleSound:item.performance at:std::nullopt];
            return true;
        });
    };
}
