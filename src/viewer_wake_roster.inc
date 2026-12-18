// SPDX-License-Identifier: GPL-3.0-or-later
- (void)configureWakeRoster {
    bf::demand(rosterMode&&jeepWorld&&!wakeRoster&&jeepWorld->conquestState(),"Hosted round requires an initialized Coop deployment");
#if TARGET_OS_IPHONE
    const auto pixels=openbf42DisplayPixels;
#else
    NSScreen* screen=NSApp.keyWindow.screen;
    if(!screen)screen=NSScreen.mainScreen;
    NSNumber* screenNumber=screen.deviceDescription[@"NSScreenNumber"];
    const auto display=screenNumber?screenNumber.unsignedIntValue:CGMainDisplayID();
    CGDisplayModeRef mode=CGDisplayCopyDisplayMode(display);
    bf::demand(mode!=nullptr,"The hosted round could not read the active display mode");
    const std::array<uint32_t,2> pixels={uint32_t(CGDisplayModeGetPixelWidth(mode)),uint32_t(CGDisplayModeGetPixelHeight(mode))};
    CGDisplayModeRelease(mode);
#endif
    wakeStartSeed=hostedSpawnRandomState;
    auto next=std::make_unique<bf::AiHostedRound>(*modelAssets,levelArchive,terrain,vehicleModels,*jeepWorld->conquestState(),*jeepWorld,pixels,wakeBotCount,hostedSpawnRandomState,25,&vehicleViewSettings.fieldOfView,frontMatchSettings?&*frontMatchSettings:nullptr);
    for(size_t i=0;i<jeepWorld->modelCount();++i)
        bf::demand(next->vehicle(i)==&jeepWorld->dynamics(i),"Hosted AI and the client disagree on a vehicle identity");
    auto* live=next.get();
    if(demoWriter||(demoReader&&demoReader->version>=2)){
        live->setBudgetSampler([owner=(__bridge void*)self](double measured){
            Renderer* r=(__bridge Renderer*)owner;
            if(r->demoApplying){
                const auto& samples=r->demoFrame.player->times;
                const auto poll=r->demoBudgetSample++;
                if(r->demoInput>=samples.size())return measured;
                const auto& times=samples[r->demoInput].aiBudget;
                if(poll<times.size())return times[poll];
                // If a different branch polls again, exhaust this tick's budget.
                // Nested deadline checks also need a clock that keeps advancing.
                return (times.empty()?0.:times.back())+(poll-times.size()+1)/30.;
            }
            if(r->demoWriter){
                if(!r->demoFrame.player)r->demoFrame.player.emplace();
                r->demoFrame.player->recordTimes(r->demoFrame.hosted.size()).aiBudget.push_back(measured);
            }
            return measured;
        });
    }
    for(size_t i=0;i<live->botCount();++i){
        const auto& p=live->bot(i).player;
        const auto displayName=bf::menuByteStringUTF8(live->botName(i));
        if(auto* record=personalScores.player(p.id)){record->team=p.team;record->name=displayName;}
        else personalScores.addPlayer(p.id,displayName,p.team,live->botConnectedTime(i));
    }
    jeepWorld->hostedSoldiers=[live]{
        std::vector<bf::SoldierPreview*> actors;
        for(const auto& life:live->soldierLives())actors.push_back(life.actor);
        return actors;
    };
    jeepWorld->appendHostedConquestPlayers=[live](auto& players){
        for(size_t i=0;i<live->botCount();++i){
            const auto& owner=live->bot(i);auto* object=owner.controlledObject();
            players.push_back({owner.player.id,owner.player.team,owner.player.alive,object?object->worldPosition():bf::V3{0,0,0}});
        }
    };
    jeepWorld->hostedVehicleStep=[live]{live->step();};
    wakeRoster=std::move(next);
    previous=std::chrono::steady_clock::now();
}
- (void)clearWakeRoster {
    royale.reset();royalePack=royaleUsed=false;royaleAsk={};
    if(!wakeRoster)return;
    if(jeepWorld){
        jeepWorld->hostedVehicleStep={};
        jeepWorld->hostedSoldiers={};
        jeepWorld->appendHostedConquestPlayers={};
    }
    rosterDraws.clear();
    wakeRoster.reset();
}
- (void)updateWakeRosterVisuals {
    if(!wakeRoster)return;
    std::set<uint32_t> present;
    for(const auto& life:wakeRoster->soldierLives()){
        const auto* actor=life.actor;
        const auto* body=life.body;
        bf::demand(body&&actor->worldGridObjectId(),"Hosted bot lost its animated body or world identity");
        const auto id=*actor->worldGridObjectId();
        present.insert(id);
        auto [entry,added]=rosterDraws.try_emplace(id);
        auto& draw=entry->second;
        draw.life=life;
        if(added){
            for(const auto& part:body->parts)draw.parts.push_back([self soldierBuffers:part.geometry.mesh name:part.definition.mesh]);
            if(body->face)draw.face=[self soldierBuffers:body->face->geometry.mesh name:body->face->definition.mesh];
        }
        auto* inventory=life.owner?life.owner->hand.inventory.get():nullptr;
        const auto* kit=inventory?inventory->kit():nullptr;
        auto* held=inventory?inventory->selectedItem():nullptr;
        const std::string kitName=kit?kit->name:std::string{};
        const std::string itemName=held?bf::canonical(held->definition().name):std::string{};
        const bool changed=draw.kitName!=kitName||draw.itemName!=itemName;
        if(kitName!=draw.kitName){
            draw.kit=kit?std::make_unique<bf::SoldierKitVisualModel>(*modelAssets,*kit):nullptr;
            draw.kitName=kitName;
        }
        if(itemName!=draw.itemName){
            auto found=handheldModels.find(itemName);
            draw.weapon=found==handheldModels.end()?nullptr:std::make_unique<bf::HandheldModel>(
                *modelAssets,found->second->definition,landAnimations.definitions);
            draw.itemName=itemName;
        }
        if(!changed&&draw.visualFrame==actor->visualFrames())continue;
        draw.visualFrame=actor->visualFrames();
        if(body->drawn&&draw.bends!=body->bends){ // his weapon below moves either way: his shots start from it
            draw.bends=body->bends; // 0.28.1: only a skin bent since (soldierSkinInterval)
            for(size_t p=0;p<draw.parts.size();++p)[self updateSoldierBuffers:draw.parts[p] mesh:body->parts[p].geometry.mesh];
            if(body->face)[self updateSoldierBuffers:draw.face mesh:body->face->geometry.mesh];
        }
        if(const auto* animation=actor->parachuteAnimation();animation&&actor->parachuteOpen()){
            if(!draw.canopy){
                const auto& parts=body->definition.parts;
                auto child=std::find_if(parts.begin(),parts.end(),[](const auto& p){return p.name=="parachute";});
                if(child!=parts.end()){
                    auto part=bf::resolveSoldierChildVisual(*modelAssets,*child);
                    draw.canopy=std::make_unique<bf::AnimatedBundleModel>(*modelAssets,part);
                    draw.canopyBuffers=[self soldierBuffers:draw.canopy->geometry.mesh name:part.mesh];
                }
            }
            if(draw.canopy&&body->drawn){
                draw.canopy->update(*animation);
                [self updateSoldierBuffers:draw.canopyBuffers mesh:draw.canopy->geometry.mesh];
            }
        }else draw.canopy.reset();
        const auto& pose=body->body.skeleton();
        if(draw.kit)draw.kit->update(pose,inventory);
        if(draw.weapon){
            const int hand=pose.find("Bip01 R Hand");
            bf::demand(hand>=0,"Hosted soldier lacks its weapon attachment bone");
            draw.weapon->selectChildVariants(held->childVariantNames());
            draw.weapon->update(pose.world.at(hand));
            auto& itemPose=held->objectPose();
            if(itemPose.parent()==&actor->state().object)itemPose.setSoldierRelative(draw.weapon->root());
        }
    }
    for(auto it=rosterDraws.begin();it!=rosterDraws.end();){
        if(present.count(it->first))++it;
        else it=rosterDraws.erase(it);
    }
}
