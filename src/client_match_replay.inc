// SPDX-License-Identifier: GPL-3.0-or-later
- (double)worldSeconds {
    if(demoApplying&&demoFrame.player){
        const auto& samples=demoFrame.player->times;
        if(demoInput<samples.size()&&!samples[demoInput].weaponTime.empty()){
            const auto& times=samples[demoInput].weaponTime;
            return times[std::min(demoWeaponTime++,times.size()-1)];
        }
        return demoSeconds;
    }
    const double t=demoReader?demoSeconds:std::chrono::duration<double>(std::chrono::steady_clock::now()-environmentStart).count();
    if(demoWriter&&!remoteLevel){
        if(!demoFrame.player)demoFrame.player.emplace();
        demoFrame.player->recordTimes(demoFrame.hosted.size()).weaponTime.push_back(t);
    }
    return t;
}
- (void)bindReplayDamage {
    if(demoReader)jeepWorld->replayTickFinished=[owner=(__bridge void*)self]{[(__bridge Renderer*)owner deliverRecordedHits];};
    jeepWorld->replayDamageFilter=[owner=(__bridge void*)self](bf::SoldierPreview& soldier,float amount,bf::V3 at,
            const bf::DamageAttribution& who,bool collision){
        auto* r=(__bridge Renderer*)owner;
        if(&soldier!=r->physicsPreview.get()||r->demoDeliveringHit)return true;
        auto& frame=r->demoFrame;
        if(r->demoWriter){
            if(!frame.player)frame.player.emplace();
            frame.player->hits.push_back({uint32_t(frame.hosted.size()),amount,at,who,collision});
        }else if(r->demoApplying&&frame.player){
            // Replay an identical hit at its original point in the simulation.
            // Deliver any remaining recorded hits at the end of this fixed tick.
            if(r->demoHit>=frame.player->hits.size())return false;
            const auto& hit=frame.player->hits[r->demoHit];
            if(hit.inputCount!=r->demoInput||hit.amount!=amount||!simd_all(hit.place==at)||hit.collision!=collision||
                hit.who.player!=who.player||hit.who.weaponTemplate!=who.weaponTemplate||
                hit.who.delivery!=who.delivery||hit.who.weaponKnown!=who.weaponKnown||hit.who.canTeamKill!=who.canTeamKill)return false;
            ++r->demoHit;
        }
        return true;
    };
}
- (void)deliverRecordedHits {
    if(!demoApplying||!demoFrame.player)return;
    const auto& hits=demoFrame.player->hits;
    while(demoHit<hits.size()&&hits[demoHit].inputCount<=demoInput){
        const auto& hit=hits[demoHit++];
        demoDeliveringHit=true;
        try{jeepWorld->damageSoldier(*physicsPreview,hit.amount,hit.place,hit.who,hit.collision);}
        catch(...){demoDeliveringHit=false;throw;}
        demoDeliveringHit=false;
    }
}
- (void)changeVehicleCamera:(bf::VehicleCameraCommand)command {
    if(demoWriter)demoFrame.actions.push_back({bf::demo::Gesture::VehicleCamera,0,0,int(command)});
    jeepWorld->selectCamera(command);
}
- (void)recordMatchHeader:(bf::demo::Header)head {
    if(demoReader||![clientPreferences boolForKey:@"OpenBF42RecordMatches"])return;
    try{
#if TARGET_OS_IPHONE
        NSString* base=[NSString stringWithUTF8String:openbf42ReplayFolder().c_str()]; // in the Files app, next to Data
#else
        NSString* base=[NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory,NSUserDomainMask,YES).firstObject stringByAppendingPathComponent:@"OpenBF42/Replays"];
#endif
        NSString* testDir=[clientPreferences stringForKey:@"OpenBF42ReplayAuditDirectory"];
        std::filesystem::path directory=testDir?testDir.fileSystemRepresentation:base.fileSystemRepresentation;
        std::filesystem::create_directories(directory);
        NSDateFormatter* date=[NSDateFormatter new];date.dateFormat=@"yyyy-MM-dd HH-mm-ss";
        NSString* filename=[NSString stringWithFormat:@"%@ %@ %@.obf42demo",[date stringFromDate:[NSDate date]],
            [NSString stringWithUTF8String:head.map.c_str()],[NSUUID.UUID.UUIDString substringToIndex:8]];
        demoOutput=directory/filename.fileSystemRepresentation;
#if TARGET_OS_IPHONE
        if(!head.remote&&weather!=bf::Weather::Clear){ // the playback gets the same weather, and the sea where it is now (0.24.0)
            demoSea=openbf42RisingSea();
            head.weather=bf::demo::WeatherStart{uint8_t(weather),weatherPlan.changing,weatherPlan.seed,weatherSeconds,groundWet,snowCover,
                demoSea,seaMotion.rise,seaMotion.swell,surfaceState.x};
        }
#endif
        demoWriter=std::make_unique<bf::demo::Writer>(demoOutput,std::move(head));demoFrame={};
    }catch(const std::exception& e){demoError=e.what();demoWriter.reset();NSApp.keyWindow.subtitle=[NSString stringWithUTF8String:demoError.c_str()];}
}
- (std::vector<std::pair<std::string,std::string>>)replayTargets {
    std::vector<std::pair<std::string,std::string>> out;
    if(remoteLevel&&remoteLevel->remoteWorld()){
        auto* world=remoteLevel->remoteWorld();
        out.emplace_back("local","Your player");
        for(int id=0;id<256;++id)if(auto* p=world->player(uint8_t(id));p&&p!=world->localPlayer())
            out.emplace_back("p"+std::to_string(id),bf::menuByteStringUTF8(p->identity().name()));
        for(const auto& [id,node]:world->network().objects()){
            if(!node||&node->root()!=node)continue;
            const auto* owner=world->simpleOwner(*node);
            if(owner&&bf::canonical(owner->definition()->type)=="playercontrolobject")
                out.emplace_back("v"+std::to_string(id),owner->definition()->name+" #"+std::to_string(id));
        }
    }else if(jeepWorld){
        out.emplace_back("local",localPlayerName.empty()?"Local player":localPlayerName+" (you)");
        if(wakeRoster)for(size_t i=0;i<wakeRoster->botCount();++i)out.emplace_back("p"+std::to_string(i),bf::menuByteStringUTF8(wakeRoster->botName(i)));
        for(size_t i=0;i<jeepWorld->modelCount();++i)if(!jeepWorld->modelRemoved(i))
            out.emplace_back("v"+std::to_string(i),jeepWorld->modelDefinition(i).name+" #"+std::to_string(i));
    }
    return out;
}
- (BOOL)replayPosition:(const std::string&)key at:(bf::V3*)position {
    if(key.empty()||key=="free")return NO;
    if(key=="local"){
        if(remoteLevel&&remoteLevel->remoteWorld()){
            auto* world=remoteLevel->remoteWorld();auto* p=world->localPlayer();
            auto* node=p?p->controlState().controlled:nullptr;
            if(!node)return NO;
            *position=world->displayTransform(*node).columns[3].xyz+bf::V3{0,1,0};return YES;
        }
        if(!physicsPreview||!jeepWorld)return NO;
        if(auto i=jeepWorld->drivenModel())*position=jeepWorld->modelWorld(*i,0).columns[3].xyz+bf::V3{0,1,0};
        else *position=physicsPreview->state().object.worldPosition()+bf::V3{0,.9f,0};
        return YES;
    }
    const auto id=std::stoul(key.substr(1));bf::ObjectNode* node=nullptr;
    if(remoteLevel&&remoteLevel->remoteWorld()){
        auto* w=remoteLevel->remoteWorld();
        if(key.front()=='p'){auto* p=w->player(uint8_t(id));if(p)node=p->controlState().controlled;}
        else if(auto it=w->network().objects().find(uint16_t(id));it!=w->network().objects().end())node=it->second;
        if(!node)return NO;
        *position=w->displayTransform(*node).columns[3].xyz+bf::V3{0,1,0};return YES;
    }
    if(!jeepWorld)return NO;
    if(key.front()=='v'){
        if(id>=jeepWorld->modelCount()||jeepWorld->modelRemoved(id))return NO;
        *position=jeepWorld->modelWorld(id,0).columns[3].xyz+bf::V3{0,1,0};return YES;
    }
    if(!wakeRoster||id>=wakeRoster->botCount())return NO;
    auto& bot=wakeRoster->bot(id);
    if(!bot.player.alive||!bot.controlledObject())return NO;
    *position=bot.controlledObject()->worldPosition()+bf::V3{0,.9f,0};return YES;
}
- (bf::M4)replayCameraPose {
    if(demoTarget=="free")return demoFreeCamera;
    if(!demoTarget.empty()){
        bf::V3 point;
        if([self replayPosition:demoTarget at:&point]){demoLastTarget=point;demoHaveTarget=true;}
        if(demoHaveTarget)return demoOrbit.camera(terrain,demoLastTarget);
    }
    return demoOriginalCamera;
}
- (float)replayTargetRadius:(const std::string&)key {
    if(key.size()<2||key.front()!='v')return 1.5f;
    const auto id=std::stoul(key.substr(1));
    if(jeepWorld&&id<jeepWorld->modelCount()){
        const auto& model=jeepWorld->modelDefinition(id);
        float radius=0;
        for(const auto& node:model.nodes){
            auto it=vehicleModels.meshes.find(node.mesh);if(it==vehicleModels.meshes.end())continue;
            const auto& bounds=it->second.bounds;
            radius=std::max(radius,simd_length(node.model.columns[3].xyz)+bounds.originRadius()*simd_reduce_max(simd_abs(node.meshScale)));
        }
        return radius;
    }
    if(remoteLevel&&remoteLevel->remoteWorld()){
        const auto& objects=remoteLevel->remoteWorld()->network().objects();
        if(auto it=objects.find(uint16_t(id));it!=objects.end())return it->second->cachedBoundingRadius.value_or(4);
    }
    return 4;
}
- (void)reconcileReplaySoldier {
    if(!jeepWorld||!physicsPreview)return;
    auto& actor=*physicsPreview;
    const auto& saved=demoFrame.player;
    if(saved){
        bf::demand(saved->alive==jeepWorld->playerState().alive,"Co-op replay diverged from the recorded player life");
        bf::demand(demoHit==saved->hits.size(),"Co-op replay missed a recorded damage event");
        if(auto* armor=actor.obstacleArmor();saved->alive&&armor&&!armor->destroyed&&armor->hitpoints!=saved->hitpoints)
            armor->setHitpoints(saved->hitpoints);
        if(saved->independentRoot&&!actor.state().object.parent&&simd_any(actor.state().object.worldPosition()!=saved->position))
            actor.restoreReplayRootPosition(saved->position);
        return;
    }
    // Version 1 retained the eye, not the soldier root. A matching eye basis
    // and a residual within a soldier's bounds identify a local on-foot correction.
    if(!demoLegacyDiverged){
        const auto position=jeepWorld->playerCamera(actor).columns[3].xyz;
        const auto error=simd_distance(position,demoFrame.camera.columns[3].xyz);
        demoCameraMismatchTime=error>5.f?demoCameraMismatchTime+demoFrame.seconds:0;
        demoLegacyDiverged=demoCameraMismatchTime>=1.;
    }
    if(!jeepWorld->playerState().alive||jeepWorld->driving()||actor.dead()||actor.seated())return;
    auto eye=actor.cameraWorld();const auto& recorded=demoFrame.camera;
    const bf::V3 delta=recorded.columns[3].xyz-eye.columns[3].xyz;
    const float error=simd_length_squared(delta);
    auto& object=actor.state().object;
    const float radius=object.cachedBoundingRadius.value_or(simd_distance(eye.columns[3].xyz,object.worldPosition()));
    if(error<=1.e-8f||error>radius*radius)return;
    for(unsigned i=0;i<3;++i)if(simd_dot(eye.columns[i].xyz,recorded.columns[i].xyz)<.9999f)return;
    auto pose=object.worldTransform();pose.columns[3].xyz+=delta;actor.relocateLiving(pose);
}
- (void)applyReplayAction:(const bf::demo::Action&)action {
    using G=bf::demo::Gesture;
    switch(action.kind){
        case G::MenuClick:[self menuClick:bf::V2{action.x,action.y} button:action.value];break;
        case G::MenuEnter:[self menuEnter];break;
        case G::VehicleCamera:
            if(jeepWorld&&jeepWorld->driving()&&action.value>=0&&action.value<=int(bf::VehicleCameraCommand::Cycle))
                jeepWorld->selectCamera(bf::VehicleCameraCommand(action.value));
            break;
        case G::NightToggle:[self nightTap:demoSeconds];break;
        case G::ToggleGear:if(jeepWorld&&jeepWorld->piloting())jeepWorld->togglePilotLandingGear();break;
        case G::ToggleHover:
            if(jeepWorld&&jeepWorld->piloting())if(auto i=jeepWorld->drivenModel())
                if(auto* plane=dynamic_cast<bf::PassiveVehiclePhysics*>(&jeepWorld->dynamics(*i)))plane->toggleHoverMode();
            break;
        case G::MusicToggle:vehicleMusic.toggle();break;
        case G::MusicClose:vehicleMusic.close();break;
        case G::CycleSupply:[self useCarriedVehicleSupply:YES];break;
        case G::UseSupply:[self useCarriedVehicleSupply:NO];break;
        case G::MusicStop:vehicleMusic.stop();break;
        case G::MusicTrack:
            if(modExtensions&&action.value>=0)vehicleMusic.play(size_t(action.value),modExtensions->vehiclePlaylist());
            break;
        default:throw std::runtime_error("Unknown match replay action");
    }
}
- (void)advanceReplaySeek {
    if(!demoSeekTarget)return;
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(12);
    do {
        const double remaining=*demoSeekTarget-demoSeconds;
        // Stop on the last complete recorded frame at or before the requested time.
        if(demoEnded||(nextDemoFrame&&nextDemoFrame->seconds>remaining)||remaining<=0){
            demoSeekTarget.reset();demoBudget=0;demoPaused=demoEnded||demoPauseAfterSeek;
            demoPrevious=std::chrono::steady_clock::now();
            vehicleMusic.pauseForReplay(demoPaused);
            if(vehicleAudio){vehicleAudio->setMenuMuted(demoPaused||demoMuteAfterSeek);vehicleAudio->enable(!demoPaused);}
            break;
        }
        [self advanceReplay:std::clamp(remaining-demoBudget,0.,.25)];
    }while(std::chrono::steady_clock::now()<deadline);
}
- (void)advanceReplay:(double)elapsed {
    if(!demoReader)return;
    if(!demoSeekTarget&&demoTarget=="free"&&!demoFreeKeys.empty()&&demoHaveCamera){
        auto& c=demoFreeCamera;const float scale=float(std::clamp(elapsed,0.,.1))*(demoFreeBoost?88.f:22.f);
        auto held=[&](int key){return int(demoFreeKeys.count(key));};
        auto movement=c.columns[2].xyz*(held(13)-held(1))+c.columns[0].xyz*(held(2)-held(0))+bf::V3{0,float(held(14)-held(12)),0};
        if(simd_length_squared(movement)>0)c.columns[3].xyz+=simd_normalize(movement)*scale;
        c.columns[3].y=std::max(float(c.columns[3].y),terrain.facetedCollisionSurfaceAt(c.columns[3].x,c.columns[3].z).height+.32f);
    }
    if(demoPaused||demoEnded)return;
    try{
        demoBudget+=std::clamp(elapsed,0.,.25)*(demoSeekTarget?1:demoSpeed);
        for(int consumed=0;consumed<128;++consumed){
            if(!nextDemoFrame){
                nextDemoFrame.emplace();
                if(!demoReader->next(*nextDemoFrame)){
                    bf::demand(demoHaveCamera,"Recording contains no complete frames");
                    nextDemoFrame.reset();demoEnded=demoPaused=true;break;
                }
            }
            if(demoHaveCamera&&nextDemoFrame->seconds>demoBudget)break;
            demoFrame=std::move(*nextDemoFrame);nextDemoFrame.reset();
            demoOriginalCamera=demoFrame.camera;
            demoBudget=std::max(0.,demoBudget-demoFrame.seconds);demoSeconds+=demoFrame.seconds;
            demoApplying=true;demoInput=demoBudgetSample=demoWeaponTime=demoHit=0;if(remoteLevel)++remoteRenderFrame;
            if(remoteBridge&&!demoFrame.packets.empty()){
                bf::demand(remoteBridge->receive(remoteGeneration,std::move(demoFrame.packets),demoFrame.serverTime),"Replay world rejected pending server events");
                if(demoReceive)demoReceive();
                if(!remoteBridge->isOpen(remoteGeneration))throw std::runtime_error(remoteBridge->error(remoteGeneration));
            }
            for(const auto& action:demoFrame.actions)[self applyReplayAction:action];
            if(demoFrame.player)[self deliverRecordedHits];
            spawnMenu.visible=demoFrame.menu;scoreboardHeld=demoFrame.score;
            if(eagleHud)eagleMapHeld=demoFrame.map;else gameplayMap.fullscreen=demoFrame.map;
            const bool focus=focused;focused=demoFrame.focused;
            [self updateMovement];focused=focus;
            if(!previewProblem.empty())throw std::runtime_error(previewProblem);
            [self reconcileReplaySoldier];
            bf::demand(demoInput==(remoteLevel?demoFrame.online.size():demoFrame.hosted.size()),"Playback used a different number of simulation ticks");
            bf::demand(demoFrame.inFramePackets.empty(),"Missed recorded network delivery phase");
            if(remoteBridge&&!remoteBridge->isOpen(remoteGeneration))throw std::runtime_error(remoteBridge->error(remoteGeneration));
            if(remoteLevel){
                // Old captures can contain the exact inactive personal camera
                // pose after a missed secondary-seat handoff. Only repair that
                // signature when the server has a live soldier in control.
                auto* world=remoteLevel->remoteWorld();
                auto* player=world?world->localPlayer():nullptr;
                if(player&&player->alive()){
                    const auto& state=player->controlState();
                    auto* personal=state.defaultCamera.value_or(nullptr);
                    if(personal&&state.controlled&&state.controlled!=personal&&state.selectedCamera&&
                       state.selectedCamera->parent==state.controlled&&state.controlled==player->identity().defaultVehicle()&&
                       world->soldierLife(*state.controlled)){
                        const auto recorded=personal->worldTransform();
                        if(simd_distance_squared(recorded.columns[3].xyz,demoOriginalCamera.columns[3].xyz)<1e-6f&&
                           simd_distance_squared(recorded.columns[2].xyz,demoOriginalCamera.columns[2].xyz)<1e-6f)
                            world->cameraTransform(demoOriginalCamera,0,true);
                    }
                }
                [self prepareRemoteModels];
            }
            [self prepareWorldFrame];
            objectManagerCameraPosition=demoOriginalCamera.columns[3].xyz;
            renderViewFieldOfView=demoFrame.fov;
            if(remoteLevel)if(auto* camera=remoteLevel->cachedManagerCamera())camera->setRootAbsoluteTransformation(demoOriginalCamera);
            [self finishMenuFrame];[self finishWorldFrame];
            demoApplying=false;
            if(!demoHaveCamera)demoFreeCamera=demoOriginalCamera;
            demoHaveCamera=true;
            if(remoteBridge)remoteBridge->takeCommands(remoteGeneration);
        }
    }catch(const std::exception& e){
        demoError=e.what();demoEnded=demoPaused=true;demoApplying=false;
    }
    if(demoPaused){
        vehicleMusic.pauseForReplay(true);
        if(vehicleAudio){vehicleAudio->setMenuMuted(true);vehicleAudio->enable(false);}
    }
}
