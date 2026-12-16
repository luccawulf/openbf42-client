// SPDX-License-Identifier: GPL-3.0-or-later
// Main-thread presentation of real received owners. All requests go back to
// the worker's reliable sender; no local soldier or hosted world is created.
- (void)receiveRemoteChat:(const bf::net::ServerChatFragment&)fragment {
    auto message=remoteChatInbox.receive(fragment);if(!message)return;
    if(message->serverNotice){
        remoteServerMessage=bf::menuByteStringUTF8(message->bytes);remoteBannerNumbers["ServerMessage/ShowServerMessage"]=1;
        return;
    }
    auto* world=remoteLevel->remoteWorld();
    auto* sender=world&&!message->anonymous&&message->sender>=0?world->player(uint8_t(message->sender)):nullptr;
    if(!sender)[self presentChatText:bf::menuByteStringUTF8(message->bytes) team:0];
    else{
        const bf::ChatMessage chat{message->teamOnly?bf::ChatChannel::Team:bf::ChatChannel::All,
            {message->sender,sender->team(),bf::menuByteStringUTF8(sender->identity().name())},message->bytes};
        [self presentChatText:bf::originalChatText(chat,lexicon) team:sender->team()];
    }
}
- (void)submitRemoteRadio:(const bf::net::ServerRadioMessageEvent&)event {
    if(!remoteBridge||!remoteBridge->submit(remoteGeneration,bf::net::serializeRadioMessage(event)))return;
    // The wire has no per-call sequence number. Retain one entry per actual
    // send for one connection receive-timeout interval, within this map only.
    const auto now=std::chrono::steady_clock::now();
    while(!submittedRadio.empty()&&submittedRadio.front().expires<=now)submittedRadio.pop_front();
    submittedRadio.push_back({event,now+std::chrono::seconds(30)});
    [self presentRemoteRadio:event];
}
- (void)receiveRemoteRadio:(const bf::net::ServerRadioMessageEvent&)event {
    const auto now=std::chrono::steady_clock::now();
    auto echoed=std::find_if(submittedRadio.begin(),submittedRadio.end(),[&](const auto& sent){
        return sent.expires>now&&sent.event.sender==event.sender&&sent.event.message==event.message&&sent.event.broadcast==event.broadcast;
    });
    if(echoed!=submittedRadio.end()){submittedRadio.erase(echoed);return;}
    [self presentRemoteRadio:event];
}
- (void)presentRemoteRadio:(const bf::net::ServerRadioMessageEvent&)event {
    auto* world=remoteLevel->remoteWorld();if(!world)return;
    auto* sender=world->player(event.sender);auto* local=world->localPlayer();
    if(!sender||!local||!sender->alive()||!local->alive())return;
    bf::RadioMessageInput input;input.senderExists=input.localExists=true;input.senderAlive=input.localAlive=true;
    input.senderId=sender->identity().id();input.localId=local->identity().id();input.senderTeam=sender->team();
    input.senderName=bf::menuByteStringUTF8(sender->identity().name());input.gameMode=radioControls.gameMode;
    auto* controlled=sender->controlState().controlled;
    if(!event.broadcast){
        auto* soldier=sender->identity().defaultVehicle();
        const auto output=bf::originalLocalRadioMessage(event.message,input,local->team(),controlled==soldier,
            remoteLevel->runtime().game().teamSkin(sender->team()),lexicon);
        if(!output)return;
        if(output->blinkPlayer){
            gameplayMap.radio.receive(gameplayMapProfile,*output->blinkPlayer);
            nameTags.request(*output->blinkPlayer,event.message,world->observerKitType(),local->team()==sender->team());
        }
        if(output->text)conquestMessages.radio(*output->text,output->team);
        if(output->voicePatch&&soldier)world->playSoldierVoice(*soldier,*output->voicePatch);
        return;
    }
    if(!controlled)return;
    input.controlledPosition=controlled->worldPosition();
    if(event.message>=22&&event.message<=28){
        world->updateMapControlPoints(spawnMapProfile,remoteLevel->identities());
        const auto wanted=size_t(event.message-22);
        for(const auto& point:spawnMapProfile.controlPoints)if(point.controlPointIndex==wanted){
            input.controlPoint=bf::RadioMessageInput::Point{point.position,point.team,bf::menuUTF8(lexicon.at(point.label))};break;
        }
    }
    [self presentRadioBroadcast:event.message input:input];
}
- (bf::CrosshairState)remoteCrosshairState {
    bf::CrosshairState state;
    state.shown=remoteHud.alive&&!spawnMenu.visible&&!scoreboardHeld;
    state.centerPoint=crosshair.centerPoint;
    state.scopeIndex=remoteHud.scope.scopeIndex;
    state.periscope=submarineHud.periscope;
    return state;
}
- (void)prepareRemoteModels {
    if(!remoteLevel||!remoteLevel->remoteWorld())return;
    auto& world=*remoteLevel->remoteWorld();
    const auto revision=world.geometryRevision();
    if(preparedRemoteGeometryRevision==revision&&lastRemoteSkinCount==remoteSkinDraws.size())return;
    for(auto it=remoteSkinDraws.begin();it!=remoteSkinDraws.end();){
        if(it->first.expired())it=remoteSkinDraws.erase(it);
        else ++it;
    }
    lastRemoteSkinCount=remoteSkinDraws.size();
    if(preparedRemoteGeometryRevision==revision)return;
    world.visitMeshes([&](bf::ObjectNode&,const bf::StandardMeshInstance& instance){
        const auto& geometry=instance.sharedDeclaration();
        if(geometry->geometryClass==bf::SceneryGeometryClass::SkeletonCollisionMesh||
            geometry->geometryClass==bf::SceneryGeometryClass::PatchTerrain)return;
        const auto key="remote:"+bf::canonical(geometry->name);
        if(vehicleBatches.count(key))return;
        // This is a draw projection of a genuinely constructed object. Loading
        // GPU data never participates in or certifies the original checksum.
        const auto& path=remoteLevel->geometry().builtMeshFile(geometry);
        auto mesh=geometry->geometryClass==bf::SceneryGeometryClass::TreeMesh?
            bf::decodeTreeMesh(modelAssets->read(bf::resolveLevelFile(*modelAssets,modelAssets->levelPrefix(),path))):bf::loadVehicleMesh(*modelAssets,path,false);
        std::map<std::string,bf::Mesh> meshes;meshes.emplace(key,std::move(mesh));
        [self loadMeshBatches:meshes];
        if(std::getenv("OPENBF42_AUDIT_DATABASE_ROOTS")){
            size_t partIndex=0;
            for(const auto& part:meshes.at(key).parts){
                if(part.indices.empty())continue;
                const auto& draw=vehicleBatches.at(key).at(partIndex++);
                const auto* uploaded=static_cast<const Vertex*>(draw.vertices.contents);
                size_t nonfinite=0,triangles=0;std::set<uint32_t> words;
                for(size_t i=0;i<part.vertices.size();++i)for(unsigned axis=0;axis<2;++axis){
                    const float value=part.vertices[i].uv[axis],onGpu=uploaded[i].uv[axis];
                    if(std::isfinite(value))continue;
                    uint32_t bits;std::memcpy(&bits,&value,sizeof bits);words.insert(bits);++nonfinite;
                    bf::demand(std::memcmp(&value,&onGpu,sizeof value)==0,"Nonfinite authored UV changed in the Metal vertex buffer");
                }
                if(!nonfinite)continue;
                for(size_t i=0;i<part.indices.size();i+=3){
                    bool found=false;
                    for(size_t j=0;j<3;++j){const auto uv=part.vertices[part.indices[i+j]].uv;found|=!std::isfinite(uv.x)||!std::isfinite(uv.y);}
                    triangles+=found;
                }
                bf::demand(draw.count==part.indices.size()&&std::memcmp(draw.indices.contents,part.indices.data(),draw.count*sizeof(uint32_t))==0,
                    "A triangle changed in the Metal index buffer");
                std::cout<<"Remote mesh UV: "<<path<<" material="<<part.material<<" components="<<nonfinite
                    <<" affectedTriangles="<<triangles<<" uploadedTriangles="<<draw.count/3<<" words="<<std::hex;
                for(auto word:words)std::cout<<word<<' ';std::cout<<std::dec<<'\n';
            }
        }
    },false,true);
    preparedRemoteGeometryRevision=revision;
}
- (BOOL)showingRemoteResults {
    auto* world=remoteLevel?remoteLevel->remoteWorld():nullptr;
    if(!world)return NO;
    auto status=world->gameStatus();
    return status==2||(status==5&&remoteResultsActive);
}
- (bf::SpawnMenuFrame)remoteResultsFrame {
    bf::SpawnMenuView result;result.numbers=debriefingProfile.numericDefaults();
    result.numbers["StartingGame"]=2;result.numbers["ShowDebriefing"]=1;
    const auto& scores=remoteLevel->scores();auto* world=remoteLevel->remoteWorld();
    const auto* player=world->localPlayer();
    const auto key=player?bf::roundDebriefingHeading(scores.winner(),scores.victoryType(),player->team(),
        remoteLevel->runtime().content().level.gamePlayMode):std::string{};
    result.numbers["Debriefing/ShowHeading"]=!key.empty();
    result.strings["Debriefing/DebriefingHeading"]=key.empty()?"":bf::menuUTF8(lexicon.at(key));
    const auto& allied=spawnMapProfile.teams.at(2).teamFlagIcon;
    const auto& axis=spawnMapProfile.teams.at(1).teamFlagIcon;
    result.strings["AlliedTicketFlagLoad"]=allied;result.strings["AxisTicketFlagLoad"]=axis;
    // Score::outputScore produces the same mode-specific ticket/flag/score strings for the two menus.
    bf::SpawnMenuView totals;
    if(scores.bindHud(totals,remoteLevel->runtime().content().level.gamePlayMode,false,spawnMapProfile,false)){
        result.strings["AlliedTicket"]=totals.strings.at("AlliedTicket");result.strings["AxisTicket"]=totals.strings.at("AxisTicket");
    }else{result.strings["AlliedTicket"]={};result.strings["AxisTicket"]={};}
    if(player&&scores.victoryType()!=4)world->bindDebriefingPlayers(result,allied,axis);
    return debriefingProfile.paint(result);
}
- (void)updateRemoteResults:(float)dt {
    if(![self showingRemoteResults]){
        if(remoteResultsActive){
            remoteResultsActive=false;remoteResultsToggled=false;remoteResultsScoreboard=false;
            remoteResultMusicPlayed=false;remoteResultsClock=0;deviceHeld.clear();devicePresses.clear();
            if(remoteResultMusic)remoteResultMusic(bf::FrontMusicTrack::Level);
        }
        return;
    }
    if(!remoteResultsActive){
        remoteResultsActive=true;spawnMenu.activate(false);ingameChat.cancel();scoreboardHeld=false;
        remoteMouseDelta={};deviceHeld.clear();devicePresses.clear();scoreboardOffset={};
        if(menuVisibilityChanged)menuVisibilityChanged(true);
    }
    // handleDebriefing checks the old clock before advancing it.
    if(!remoteResultsToggled&&!remoteResultsScoreboard){
        if(remoteResultsClock>6)remoteResultsScoreboard=true;
        else remoteResultsClock+=dt;
    }
    const auto& score=remoteLevel->scores();
    const auto* local=remoteLevel->remoteWorld()->localPlayer();
    if(!remoteResultMusicPlayed&&local&&score.victoryType()>0&&score.victoryType()<4&&remoteResultMusic){
        remoteResultMusicPlayed=true;
        remoteResultMusic(score.winner()==local->team()?bf::FrontMusicTrack::Win:bf::FrontMusicTrack::CampaignLose);
    }
}
- (bf::SpawnMenuFrame)remoteMenuFrame {
    if(!remoteLevel||!remoteLevel->menuStateReady()||!remoteBridge||!remoteBridge->ready(remoteGeneration))return {};
    const auto p=remoteLevel->menuPlayer();bf::SpawnMenuView state;
    state.shown=spawnMenu.visible&&spawnMap.panelReady();state.alive=p.alive;state.team=p.team;
    state.includeTeamSelection=true;state.mouseX=menuMouse.x;state.mouseY=menuMouse.y;
    state.numbers["ChangeTeam/AllowTeamChange"]=float(spawnMenu.teamChanges);
    state.numbers["ShowSpawnText"]=spawnMenu.showSpawnText;
    state.numbers["ShowLostSpawnPoint"]=spawnMenu.lostSpawnPoint;
    state.numbers["Timer"]=p.alive?0:bf::SpawnMenuState::countdown(p.remaining);
    state.strings["SpawnText"]=bf::menuUTF8(lexicon.at(spawnMenu.spawnTextKey(p)));
    state.strings["TimerText"]=bf::menuUTF8(lexicon.at(bf::SpawnMenuState::countdownKey(p.gameState)));
    if(state.shown)kitProfile.bind(state,kitInteraction.selectedKit,remoteLevel->remoteWorld()->kitClassCounts());
    kitInteraction.bind(state);
    kitInteraction.move(spawnMenuProfile.paint(state),menuMouse.x,menuMouse.y);kitInteraction.bind(state);
    return spawnMenuProfile.paint(state);
}
- (void)remoteMenuClick:(bf::V2)point button:(int)button {
    menuMouse=point;if([self showingRemoteResults]||scoreboardHeld||spawnMenu.mapVote||!remoteLevel||!remoteLevel->menuStateReady()||!remoteBridge||!spawnMenu.visible||button!=1)return;
    const bool before=spawnMenu.visible;const auto remotePlayer=remoteLevel->menuPlayer();
    for(const auto& control:[self remoteMenuFrame].buttons)if(control.contains(point.x,point.y)){
        if(control.selectedKit>=0&&kitProfile.hasKit(remotePlayer.team,control.selectedKit)&&kitInteraction.select(control)){
            spawnMenu.selectedKit=kitInteraction.selectedKit;
        }
        if(control.action=="Kit/ChangeKit"){
            remoteLevel->requestKit(*remoteBridge,remoteGeneration,uint8_t(spawnMenu.selectedKit));
        }else if(control.selectedTeam>=0){
            if(spawnMenu.requestTeam(control.selectedTeam,remotePlayer.team))remoteLevel->requestTeam(*remoteBridge,remoteGeneration,control.selectedTeam);
        }else if(control.action=="Kit/CloseSpawnInterface")spawnMenu.close();
        else if(control.action=="Kit/DoneSpawnInterface"){
            if(auto selected=spawnMenu.confirm(remotePlayer.alive))remoteLevel->requestSpawn(*remoteBridge,remoteGeneration,*selected,spawnMenu.playerKit);
        }else if(control.action=="Suicide/Suicide")remoteBridge->submit(remoteGeneration,bf::net::serializeSuicideRequest());
        if(spawnButtonSound)spawnButtonSound(control.action);
        [self syncMenuVisibility:before];return;
    }
    spawnMenu.click(point,button,remotePlayer,remoteLevel->spawnGroups(),spawnMap);
    if(!remotePlayer.alive)remoteLevel->remoteWorld()->localPlayer()->setKit(spawnMenu.playerKit);
}
- (void)sampleRemoteRadio:(const bf::AiPlayerInput&)input world:(bf::RemoteGameWorld&)world step:(float)seconds {
    bf::RadioKeySample keys;
    keys.showRadioIcons=radioControls.showIcons;
    keys.active=uint8_t(input.enabled>>34);
    for(unsigned i=0;i<keys.values.size();++i)keys.values[i]=input.get(34+i);
    keys.alternate8Active=(input.enabled&(uint64_t(1)<<48))!=0;keys.alternate8=input.get(48);
    const auto selected=radioKeyState.sample(radioInputTime,keys);radioInputTime+=seconds;
    if(!selected)return;
    auto* p=world.localPlayer();auto* node=p?p->controlState().controlled:nullptr;
    if(!node||!p->alive())return;
    const auto context=[self radioContext];
    if(const auto command=radioControls.press(*selected,context))[self dispatchRadio:*command context:context];
}
- (void)updateRemoteMenu:(double)elapsed {
    // The presentation interval can be bounded independently of the input clock.
    const float dt=remoteFrameSeconds=float(std::min(elapsed,.25));
    remoteSubmarineFrameSeconds=float(elapsed);
    [self updateRemoteResults:dt];
    gameplayMap.radio.advance(gameplayMapProfile,dt);
    scoutMapState.advance(dt);
    remoteHud={};remoteCombatWarning={};
    radioControls.updateMessageTime(dt);[self advanceRadioMenu:dt];
    damageHudProfile.updateNumbers(damageHudNumbers,dt,{});
    ingameChat.advance(dt);conquestMessages.advance(dt);
    if(!remoteServerMessage.empty())remoteBannerProfile.updateNumbers(remoteBannerNumbers,dt,[&](const std::string& function){
        if(function=="ServerMessage/TimeOutServerMessage"){remoteServerMessage.clear();remoteBannerNumbers["ServerMessage/ShowServerMessage"]=0;}
    });
    if(remoteBridge&&remoteBridge->ready(remoteGeneration)){
        auto now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if(auto fragment=remoteChatOutbox.next(now))remoteBridge->submit(remoteGeneration,bf::net::serializeChatFragment(*fragment));
    }
    bf::V2 mouseAxes{};
    std::optional<int> replayTicks;
    if(demoApplying){
        const auto* world=remoteLevel->remoteWorld();
        if(demoFrame.remoteTicks)replayTicks=*demoFrame.remoteTicks;
        else if(!demoFrame.online.empty()||(world&&world->simulationActive()&&world->localPlayer()&&
            world->controlMap()!=bf::RemoteControlMap::None&&!remoteResultsActive)){
            // Older recordings saved the input polls but could re-enter the update from the loading screen.
            replayTicks=int(std::max(demoFrame.online.size(),size_t(!demoFrame.inFramePackets.empty())));
        }
    }
    const int simulationFrames=remoteLevel?remoteLevel->updateObjectLifetime(elapsed,[&](bf::RemoteGameWorld& world,float step,float deviceInterval){
        if(remoteResultsActive||!remoteBridge||!remoteBridge->ready(remoteGeneration))return;
        auto* player=world.localPlayer();if(!player)return;
        auto mode=world.controlMap();if(mode==bf::RemoteControlMap::None)return;
        bf::AiPlayerInput input;
        // updatePlayers (0x406ff8) also sends numbered idle actions while
        // the default camera owns the local player, before first deployment.
        if((mode!=bf::RemoteControlMap::Camera||world.localFreeCameraEnabled())&&focused&&mouseCaptured&&!spawnMenu.visible){
            const bool air=mode==bf::RemoteControlMap::Air,land=mode==bf::RemoteControlMap::LandSea;
            const float sensitivity=air?airViewSettings.mouseSensitivity:land?vehicleViewSettings.mouseSensitivity:mouseSettings.sensitivity;
            const bool invert=air?airViewSettings.invert:land?vehicleViewSettings.invert:mouseSettings.invert;
            // MouseDevice::update (0x2843cc..0x2844d0) preserves the first
            // poll's X and Y rates on zero-time polls in the same batch.
            if(deviceInterval>0)mouseAxes={bf::soldierMouseAxis(remoteMouseDelta.x,deviceInterval,sensitivity,false),
                bf::soldierMouseAxis(remoteMouseDelta.y,deviceInterval,sensitivity,invert)};
            input=gameplayBindings.sample(air?"Air":land?"LandSea":"Infantry",deviceHeld,devicePresses,mouseAxes.x,mouseAxes.y);
        }
        if(ingameChat.active())bf::originalChatInput(input,ingameChat.openingThrottle());
        if(!ingameChat.active())[self sampleRemoteRadio:input world:world step:step];
        if(mode==bf::RemoteControlMap::LandSea||mode==bf::RemoteControlMap::Air){
            if(input.test(8)&&world.scoutViewActive())bf::rememberArtilleryDirectionHud(artilleryNumbers);
            world.filterArtilleryInput(input,[&](bf::net::EncodedStartupReply reply){remoteBridge->submit(remoteGeneration,std::move(reply));});
        }
        world.filterLocalInfantryInput(input);
        if(demoApplying){
            if(!demoFrame.remoteTicks&&demoFrame.online.empty())return;
            bf::demand(demoInput<demoFrame.online.size(),"Replay remote action count differs from recorded match");
            input=demoFrame.online[demoInput++];
        }
        if(demoWriter)demoFrame.online.push_back(input);
        if(remoteBridge->storePlayerInput(remoteGeneration,player->identity().actions(),input)){
            if(mode==bf::RemoteControlMap::Infantry)
                world.applyLocalInfantryInput(bf::originalServerActionInput(player->identity().actions().queuedActions().back().payload),step);
            else if(mode==bf::RemoteControlMap::Air||mode==bf::RemoteControlMap::LandSea)
                world.applyLocalStationInput(bf::originalServerActionInput(player->identity().actions().queuedActions().back().payload),step);
            else if(mode==bf::RemoteControlMap::Camera)
                world.applyLocalCameraInput(bf::originalServerActionInput(player->identity().actions().queuedActions().back().payload),step);
            devicePresses.clear();remoteMouseDelta={};
        }
    },replayTicks):0;
    if(demoWriter)demoFrame.remoteTicks=uint8_t(simulationFrames);
    if(movementLog)movementLog->draw(elapsed,simulationFrames,focused);
    if(remoteBridge)remoteBridge->noteSimulationFrames(remoteGeneration,simulationFrames);
    if(remoteLevel&&remoteLevel->remoteWorld())
        remoteInfantryView=remoteLevel->remoteWorld()->updateLocalInfantryView(dt,bool(demoReader));
    auto* remoteCameraWorld=remoteLevel?remoteLevel->remoteWorld():nullptr;
    bf::M4 listener;
    const bool hasCamera=remoteCameraWorld&&remoteCameraWorld->cameraTransform(listener,dt,true);
    if(remoteSounds&&remoteLevel){
        auto* remoteManagerCamera=remoteLevel->cachedManagerCamera();
        if(hasCamera||remoteManagerCamera){
            if(!hasCamera)listener=remoteManagerCamera->worldTransform();
            if(demoReader&&demoHaveCamera)listener=[self replayCameraPose];
            remoteSounds->update(dt,listener,remoteManagerCamera?std::optional<bf::V3>(remoteManagerCamera->worldPosition()):std::nullopt,
                [&](bf::ObjectNode& root)->bf::V3{return remoteCameraWorld?remoteCameraWorld->soundRootVelocity(root):bf::V3{0,0,0};},
                [&](bf::ObjectNode& source){return remoteCameraWorld?remoteCameraWorld->displayTransform(source):source.worldTransform();});
            if(vehicleAudio)try{vehicleAudio->updateRemote(dt,listener,remoteCameraWorld?remoteCameraWorld->environmentSoundEnabled():std::nullopt);}
            catch(const std::exception& error){audioProblem=error.what();vehicleAudio.reset();}
        }
    }
    if(!remoteLevel||!remoteLevel->menuStateReady()||!remoteBridge||!remoteBridge->ready(remoteGeneration))return;
    if(remoteResultsActive)return;
    const bool before=spawnMenu.visible,wasAlive=spawnMenu.wasAlive;const auto p=remoteLevel->menuPlayer();
    radioControls.updatePlayerVisibility(p.alive);
    spawnMenu.update(dt,p,remoteLevel->spawnGroups());
    spawnMenu.updateLostPointTimeout(dt);[self syncMenuVisibility:before];
    scoreHudFullscreen=committedMapFullscreen;
    committedMapFullscreen=gameplayMap.expanded(spawnMenu.visible);
    auto* world=remoteLevel->remoteWorld();
    const bool nearFlag=world&&world->updateMapControlPoints(spawnMapProfile,remoteLevel->identities());
    if(world&&world->bindLocalHud(remoteHud,&kitProfile)){
        remoteHud.nearCapturableFlag=nearFlag;
        remoteHud.spawnMenu=spawnMenu.visible;remoteHud.spawnPanelReady=spawnMap.panelReady();
    }else remoteHud={};
    auto* receivingPlayer=world?world->localPlayer():nullptr;
    if(receivingPlayer&&receivingPlayer->controlState().controlled){
        remoteCombatWarning={int(receivingPlayer->replicatedState().outsideWorldElapsed),remoteLevel->runtime().content().level.timeAllowedOutsideWorld};
        if(hasCamera)[self updateCombatWarningVoice:remoteCombatWarning listener:listener team:receivingPlayer->team()];
    }
    auto* crewControl=remoteHud.occupied?world->localPlayer()->controlState().controlled:nullptr;
    vehicleCrewHud.observe(crewControl,remoteHud.seats);
    hudProfile.updateCrew(vehicleCrewHud,dt,remoteHud.alive&&remoteHud.occupied&&!(spawnMenu.visible&&spawnMap.panelReady()));
    remoteHud.vehiclePlayersVisible=vehicleCrewHud.visible();
    if(wasAlive&&!p.alive)gameplayMap.fullscreen=false;
    if(hasCamera){
        if(bf::updateRemoteSubmarineHud(*world,*remoteLevel,submarineHud,listener.columns[2].xyz,terrain))gameplayMap.fullscreen=false;
    }else submarineHud.hide();
    [self updateSubmarineMenu:dt crosshair:(p.alive&&remoteHud.occupied&&world->localCameraShowsCrosshair())];
    const auto local=world?world->localMapPlayer(false):bf::GameplayMapPlayer{};
    if(local.hasControlObject)gameplayMap.update(spawnMap,dt,local.pose.columns[3].xyz,local.pose.columns[2].xyz,p.alive,spawnMenu.visible,staticMinimap);
    else spawnMap.updateExpansion(dt,gameplayMap.expanded(spawnMenu.visible));
    radioControls.updateSpawnMenuVisibility(spawnMenu.visible,spawnMap.expansion);
}
