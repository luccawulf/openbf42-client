// SPDX-License-Identifier: GPL-3.0-or-later
// UI ownership stays on the main queue. The session and checksum work have
// separate workers so neither a key dialog nor loading stalls transport timers.
- (void)applyFrontRemotePackets:(uint64_t)generation forGameUpdate:(BOOL)gameUpdate {
    if(generation!=frontServerGeneration||!frontRemoteBridge||!frontRemoteBridge->isOpen(generation))return;
    auto active=self.renderer;
    auto drawing=active->frontBackdrop?active->frontBackdrop:active;
    auto renderer=frontNext?frontNext:drawing;
    if(!renderer->remoteLevel||!renderer->remoteLevel->loaded())return;
    // The loading screen must construct the database before its first world frame.
    // Once drawing it, only GameClient::update consumes that world's packets.
    if(!gameUpdate&&renderer==drawing&&renderer->remoteLevel->remoteWorld()->databaseReady())return;
    try{
        const bool playing=renderer==self.renderer&&!frontMenu;
        const bool hadControl=playing&&[self isFirstPerson];
        renderer->remoteLevel->receive(*frontRemoteBridge,generation,[&](const bf::net::StartupEvent& event){
            if(auto* rules=std::get_if<bf::net::ServerGameRulesEvent>(&event))renderer->crosshair.centerPoint=rules->crosshairCenterPoint;
            if(auto* map=std::get_if<bf::net::ServerMapEvent>(&event))renderer->remoteVotes.addMap(*map);
            if(auto* vote=std::get_if<bf::net::ServerVoteEvent>(&event)){
                auto* world=renderer->remoteLevel->remoteWorld();
                if(auto* player=world->localPlayer()){
                    auto* target=world->player(vote->target);
                    renderer->remoteVotes.receive(*vote,uint8_t(player->identity().id()),target?std::optional<int>{target->team()}:std::nullopt,
                        player->team(),clientSystemClock.getExactTime());
                }
            }
            if(auto* fragment=std::get_if<bf::net::ServerChatFragment>(&event))[renderer receiveRemoteChat:*fragment];
            if(auto* radio=std::get_if<bf::net::ServerRadioMessageEvent>(&event))[renderer receiveRemoteRadio:*radio];
            if(auto* change=std::get_if<bf::net::ServerSetPlayerNameEvent>(&event)){
                const auto* local=renderer->remoteLevel->remoteWorld()->localPlayer();
                if(local&&local->identity().id()==change->playerId){
                    const auto nickname=bf::originalValidPlayerName(bf::menuByteStringUTF8(change->name),
                        bf::menuUTF8(frontLexicon->at("DEFAULT_PLAYER_NAME")));
                    renderer->localPlayerName=nickname;
                    self.renderer->localPlayerName=nickname;
                    frontEdit=nickname;
                    [clientPreferences setObject:[NSString stringWithUTF8String:nickname.c_str()] forKey:@"OpenBF42PlayerName"];
                    [self writeSelectedProfileNickname:nickname];
                }
            }
            if(auto* departed=std::get_if<bf::net::ServerDestroyPlayerEvent>(&event))
                renderer->nameTags.players.erase(departed->playerId);
            if(auto* hit=std::get_if<bf::net::ServerHitFromPosEvent>(&event))
                bf::bindDamageHudEvent(renderer->damageHudNumbers,{hit->hudDirection(),hit->hudAlpha()});
            if(auto* score=std::get_if<bf::net::ServerScoreMessageEvent>(&event)){
                renderer->remoteLevel->remoteWorld()->presentScore(*score,renderer->conquestMessages,renderer->lexicon);
                const int mode=int(renderer->remoteLevel->runtime().content().level.gamePlayMode);
                if(const auto ctf=bf::ctfScoreAnnouncement(score->reason,mode))[renderer presentCtf:*ctf player:score->playerId];
            }
            if(auto* flag=std::get_if<bf::net::ServerFlagEvent>(&event))
                [renderer presentCtf:bf::ctfFlagAnnouncement(flag->taken) player:flag->playerId];
        });
        [renderer prepareRemoteModels];
        if(playing){
            const bool hasControl=[self isFirstPerson];
            if(!hadControl&&hasControl)[self requestMouseCapture];
            else if(hadControl&&!hasControl)[self releaseMouseCapture];
        }
        const bool preparing=frontMenu&&frontPage==bf::RetailFrontPage::Loading&&frontLevelReady&&
            renderer==frontNext&&!self.renderer->frontBackdrop;
        if(preparing&&frontRemoteBridge->ready(generation)&&renderer->remoteLevel->menuStateReady()){
            [renderer updateMovement];
            [renderer finishWorldFrame];
        }
        if(preparing&&[self frontBriefingReady]){
            self.renderer->frontBackdrop=frontNext;
            self.window.subtitle=@"";
            [self refreshFront];
        }
    }catch(const bf::net::NetworkReadError& error){frontRemoteBridge->close(generation,error.what(),error.fault);}
    catch(const std::exception& error){frontRemoteBridge->close(generation,error.what());}
}
- (void)loadRememberedNetworkKeys {
    if(frontAuditMuted||frontServerCredentials)return;
    auto credentials=std::make_shared<bf::net::SessionAuthCredentials>();int32_t status=0;
    const bool loaded=bf::loadSavedAuthCredentials(*credentials,status);
    frontCredentialLoadStatus=loaded?0:status;
    if(loaded&&
       !credentials->get(bf::net::AuthCredentialKind::Battlefield1942).empty())frontServerCredentials=std::move(credentials);
}
- (void)requestFrontServerKey:(const bf::net::Endpoint&)endpoint {
    const auto target=endpoint;
    auto alert=[NSAlert new];alert.messageText=@"Multiplayer CD keys";
    alert.informativeText=[NSString stringWithFormat:@"%s Hyphens and spaces are accepted. Leave a field blank to keep its saved key.",cdKeyPlace];
    [alert addButtonWithTitle:target.port?@"Save and Connect":@"Save Keys"];[alert addButtonWithTitle:@"Cancel"];
    auto fields=[[NSView alloc] initWithFrame:NSMakeRect(0,0,360,105)];
    NSMutableArray<NSSecureTextField*>* inputs=[NSMutableArray array];
    NSArray<NSString*>* labels=@[@"Battlefield 1942 CD key",@"Road to Rome CD key (optional)",@"Secret Weapons of WWII CD key (optional)"];
    for(size_t i=0;i<3;++i){auto field=[[NSSecureTextField alloc] initWithFrame:NSMakeRect(0,75-35*i,360,24)];
        field.placeholderString=labels[i];[inputs addObject:field];[fields addSubview:field];}
    alert.accessoryView=fields;
    const uint64_t generation=frontServerGeneration;
    [alert beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if(response==NSAlertFirstButtonReturn&&generation==frontServerGeneration){
            auto credentials=std::make_shared<bf::net::SessionAuthCredentials>();bool valid=true;int32_t status=0;
            if(frontAuditMuted){
                // Isolated synthetic fixture: never read or write the real key file.
                valid=inputs[0].stringValue.length>0;
                for(size_t i=0;valid&&i<inputs.count;++i){
                    NSData* field=[inputs[i].stringValue dataUsingEncoding:NSUTF8StringEncoding];
                    if(field.length)valid=credentials->set(static_cast<bf::net::AuthCredentialKind>(i),
                        {static_cast<const char*>(field.bytes),field.length});
                }
            }else{
                std::array<std::string,3> normalized;
                for(size_t i=0;i<3;++i){NSData* bytes=[inputs[i].stringValue dataUsingEncoding:NSUTF8StringEncoding];
                    if(bytes.length&&!bf::normalizeGameKey({static_cast<const char*>(bytes.bytes),bytes.length},normalized[i]))valid=false;}
                if(valid)valid=bf::saveGameKeys({normalized[0],normalized[1],normalized[2]},status);
                for(auto& key:normalized)bf::eraseCredentialText(key);
                if(valid)valid=bf::loadSavedAuthCredentials(*credentials,status)&&
                    !credentials->get(bf::net::AuthCredentialKind::Battlefield1942).empty();
            }
            for(NSSecureTextField* field in inputs)field.stringValue=@"";
            if(valid){frontCredentialLoadStatus=0;frontServerCredentials=std::move(credentials);if(target.port)[self beginFrontServerConnection:target];}
            else [self showFrontServerNotice:status?cdKeySaveProblem:"Enter a Battlefield 1942 key using letters and numbers, with optional spaces or hyphens."];
        }else for(NSSecureTextField* field in inputs)field.stringValue=@"";
    }];
    [alert.window makeFirstResponder:inputs[0]];
}
- (void)editNetworkKey:(id)sender {
    (void)sender;
    if(frontServerConnecting){[self showFrontServerNotice:"Finish or cancel the current connection before changing its key."];return;}
    [self requestFrontServerKey:bf::net::Endpoint{}];
}
- (void)bindFrontRemoteLevel:(Renderer*)renderer files:(const std::shared_ptr<bf::Vfs>&)files
                       content:(const bf::net::NetworkJoinContent&)content generation:(uint64_t)generation
                  loadPictures:(const bf::RetailLoadMenuPictures&)loadPictures mainPictures:(const bf::net::MainMenuListPictures&)mainPictures
                     menuRoute:(bf::net::InternetJoinMenu)menuRoute {
    bf::net::NetworkClientLevelServices143 services;
    __weak TerrainView* weakView=self;
    services.receiveGamePackets=[weakView,generation]{[weakView applyFrontRemotePackets:generation forGameUpdate:YES];};
    auto raw=(__bridge void*)renderer;auto owner=[raw]{return (__bridge Renderer*)raw;};
    services.terrainSize={renderer->terrain.worldSize,renderer->terrain.worldSize};
    services.remote.infantryTerrain=&renderer->terrain;
    // The client simulates unnetworked shot effects; combat results still
    // arrive over the player's ordinary server connection.
    renderer->remoteProjectiles=std::make_unique<bf::VehicleProjectileWorld>(renderer->weaponCatalog,renderer->terrain,renderer->contactProfile.materials,&renderer->effectRandom);
    auto& shots=*renderer->remoteProjectiles;
    shots.controlledObjectForPlayer=[owner](int id)->bf::ObjectNode*{
        auto* world=owner()->remoteLevel->remoteWorld();
        auto* player=world&&id>=0&&id<256?world->player(uint8_t(id)):nullptr;
        return player?player->controlState().controlled:nullptr;
    };
    shots.pointCandidates=[owner](const bf::PointProjectileFrame& frame,bf::ObjectNode& source,bf::ObjectNode* controlled,uint32_t groups,bf::PointProjectileContacts& contacts){
        owner()->remoteLevel->gatherLocalProjectileContacts(frame,source,groups,contacts,controlled);
    };
    shots.event=[owner](const bf::VehicleWeaponEvent& e){[owner() presentWeaponEvent:e encounter:NO];};
    shots.soundEvent=[owner](const bf::GameplaySoundEvent& e){auto* r=owner();if(r->vehicleAudio)r->vehicleAudio->sound(e);};
    shots.impact=[owner](uint64_t id,const auto&,bf::V3,bf::ObjectNode& source,const bf::PointProjectileHit& hit,bf::VehicleDynamics*,size_t,bool){
        const auto contact=bf::originalProjectileContactKinematics(hit.relativeVelocity,hit.normal);
        bf::VehicleWeaponEvent effect;effect.kind=bf::VehicleWeaponEvent::Kind::Impact;effect.owner=id;
        effect.world=bf::collisionEffectTransform(source.worldPosition()+hit.relativePoint(),hit.normal);
        effect.velocity=hit.relativeVelocity;effect.attackerMaterial=hit.sourceMaterial;effect.targetMaterial=hit.targetMaterial;
        effect.speed=contact.speed;effect.angle=effect.effectSelectionAngle=contact.absoluteCosine;
        [owner() presentWeaponEvent:effect encounter:NO];
    };
    shots.detonation=[owner](uint64_t id,const bf::VehicleProjectileDefinition& definition,bf::ObjectNode& source){
        auto* r=owner();bf::VehicleWeaponEvent effect;effect.kind=bf::VehicleWeaponEvent::Kind::EndEffect;effect.owner=id;
        effect.effect=definition.endEffect;effect.world.columns[3].xyz=source.worldPosition();
        if(definition.useMMOnEndEffect)if(auto material=r->remoteProjectiles->endEffectMaterial(id)){
            effect.materialEffect=true;effect.attackerMaterial=uint32_t(definition.secondaryMaterial);effect.targetMaterial=uint32_t(*material);effect.effectSelectionAngle=1;
        }
        [r presentWeaponEvent:effect encounter:NO];
    };
    services.construction.common.projectile.localProjectilePosition=[owner](uint64_t id){
        return owner()->remoteProjectiles->objectPosition(id);
    };
    services.construction.common.projectile.localShot=[owner](const bf::VehicleWeaponShot& shot,std::optional<int> firingPlayer)->std::optional<uint64_t>{
        auto* r=owner();const auto found=r->weaponCatalog.projectiles.find(bf::canonical(shot.projectile));
        if(found==r->weaponCatalog.projectiles.end())return {};
        const auto& definition=found->second;
        if(!definition.networkableInfo.empty()||!definition.model.spawnChildren.empty()||definition.sticky)return {};
        const auto time=clientSystemClock.getExactTime();
        const auto worldTime=std::chrono::duration<double>(std::chrono::steady_clock::now()-r->environmentStart).count();
        return r->remoteProjectiles->spawn(definition,shot,nullptr,time,worldTime,std::nullopt,firingPlayer);
    };
    services.updateScenery=[owner](float step){
        auto* r=owner();
        if(r->particles&&r->remoteLevel)if(auto* world=r->remoteLevel->remoteWorld())
            r->remoteVehicleEffects.update(r->remoteLevel->worldObjects(),[world](bf::ObjectNode& n){return world->simpleOwner(n);},*r->particles);
        if(r->sceneAnimation){
            r->sceneAnimation->updateNormal(step);
            if(r->vehicleAudio)r->vehicleAudio->sampleScenerySounds(*r->sceneAnimation);
        }
    };
    services.updateParticles=[owner](float step){
        auto* r=owner();
        try{if(r->particles)r->particles->update(step,bf::Player::gravity,r->remoteLevel->runtime().physicsWind());}
        catch(const std::exception& e){r->particleProblem=e.what();r->particles.reset();}
    };
    services.integrateParticleObjects=[owner](float step){
        auto* r=owner();
        if(auto* shots=r->remoteProjectiles.get()){
            shots->wind=r->remoteLevel->runtime().physicsWind();
            const auto time=clientSystemClock.getExactTime();
            const auto worldTime=std::chrono::duration<double>(std::chrono::steady_clock::now()-r->environmentStart).count();
            shots->updateNormal(step,time,worldTime);
            shots->integrate();r->remoteLevel->worldObjects().drainGrid();
            shots->gatherWorld();shots->solveWorld();shots->finishFrame();
        }
        try{if(r->particles)r->particles->integrateObjects(step,bf::Player::gravity,r->remoteLevel->runtime().physicsWind());}
        catch(const std::exception& e){r->particleProblem=e.what();r->particles.reset();}
    };
    services.construction.common.playSpawnerEffect=[owner](const bf::ObjectTemplateDeclaration& effect,bf::V3 position){
        bf::VehicleWeaponEvent event;event.kind=bf::VehicleWeaponEvent::Kind::EndEffect;
        event.effect=effect.name;event.world.columns[3].xyz=position;
        [owner() presentWeaponEvent:event encounter:NO];
    };
    services.construction.common.projectile.present=[owner](const bf::VehicleWeaponEvent& e){[owner() presentWeaponEvent:e encounter:NO];};
    services.construction.common.projectile.waterLevel=[owner]{return owner()->terrain.waterLevel;};
    services.construction.kitDropTerrain=[owner](float x,float z){
        const auto sample=owner()->terrain.facetedCollisionSurfaceAt(x,z);return std::make_pair(sample.height,sample.normal);
    };
    services.sharedRandom=&renderer->effectRandom;
    [self loadFrontProfiles];
    services.activeVideoProfile=bf::FrontProfiles::folderName(frontProfiles->rows.at(frontProfiles->selected).name);
    services.world.namesEqual=[](const auto& a,const auto& b){return strcasecmp(a.c_str(),b.c_str())==0;};
    // These are real empty remote-only registries; no offline server owns or
    // queues object messages before this level receives its database.
    services.removeMessages=[](bf::ObjectNode&){};
    auto shared=frontResources;
    const auto& startupProfiles=menuRoute==bf::net::InternetJoinMenu::Restart?frontProfiles:frontStartupProfiles;
    services.initialResources=[shared,data=content.activation.dataDirectory(),profiles=startupProfiles,levelPictures=loadPictures,listPictures=mainPictures,menuRoute](auto& level){
        level.textureResources().textures().setMovieOpener([data](const std::string& direct)->std::optional<std::pair<uint32_t,uint32_t>>{
            const auto path=bf::gameModFile(data,bf::originalArchivePath(direct));
            if(path.empty())return {};
            bf::FrontMovie movie;
            if(movie.open(path))if(const auto* frame=movie.frame(0))return std::pair{frame->width,frame->height};
            throw bf::net::UnsupportedTextureLoading("Native Bink decoder could not establish movie texture: "+direct);
        });
        level.textureResources().bindIngameMapResources(&level.pictures(),false,4);
        NSURL* documents=[[NSFileManager defaultManager] URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
        const auto userGame=documents?std::filesystem::path(documents.fileSystemRepresentation)/"Battlefield 1942":std::filesystem::path{};
        const auto& menu=level.loadStartupMenuPrefix(*shared,"English",menuRoute,profiles?&*profiles:nullptr,&levelPictures,&listPictures,userGame);
        std::clog<<"Remote startup menu: route="<<(menuRoute==bf::net::InternetJoinMenu::Restart?"restart":"browser")
            <<" streams="<<menu.opened.size()<<" handles="<<menu.resources
            <<" updates="<<menu.rootUpdates<<" rendererFonts="<<menu.worldFontsLoaded<<" releasedMainPictures="<<menu.releasedMainPictures
            <<" archiveTextureReloads="<<menu.archiveTextureReloads<<" levelPictureRequests="<<menu.levelPictureRequests
            <<" paintedTextureReloads="<<menu.paintedTextureReloads<<" interactiveListPictures="<<menu.interactiveListPictures
            <<" settingsFiles="<<menu.startupSettingsFiles.size()<<" consoleAliases="<<menu.consoleAliases
            <<" virtualProfileFiles="<<menu.virtualProfileFiles<<" profileQuality="<<menu.startupProfileQuality
            <<" videoMipSkip="<<menu.videoMipSkip<<" videoTextureReloads="<<menu.videoTextureReloads
            <<" activeObjectLightmaps="<<(menu.activeObjectLightmaps?(*menu.activeObjectLightmaps?"on":"off"):"unknown")
            <<" levelMenuSources="<<menu.levelMenuSources.size()<<" levelMenuTextures="<<menu.levelMenuTextureRequests
            <<" boundary="<<(menu.boundary.empty()?menu.unverifiedStartup:menu.boundary)<<'\n';
        return menu.boundary.empty()&&menu.unverifiedStartup.empty();
    };
    auto settings=std::make_shared<bf::ObjectConstructionSoundSettings>();
    renderer->remoteSounds=std::make_shared<bf::ObjectGameplaySound>(files,[owner]{return owner()->soundRandom.next();});
    auto sound=renderer->remoteSounds;
    if(renderer->vehicleAudio)renderer->vehicleAudio->bindObjectSounds(sound);
    auto scripts=sound->scripts([settings]{return settings->disabled()!=0;},
        [owner]{auto r=owner();bf::demand(bool(r->remoteLevel),"No retained remote console");return r->remoteLevel->runtime().console().workingPath;});
    services.console.soundScripts=scripts;
    auto& common=services.construction.common;
    common.exactTime=[]{return clientSystemClock.getExactTime();};
    common.soldierAnimationRandom=[owner]{return owner()->soundRandom.next();};
    common.framesBeforeSleep=[]{return uint8_t(100);};common.pointFramesBeforeSleep=common.framesBeforeSleep;
    common.aiMainPresent=[]{return false;};
    __weak Renderer* particleRenderer=renderer;
    common.armorParticles.start=[particleRenderer](const std::string& effect,const bf::M4& pose,bf::V3 velocity,float damage)->uint64_t{
        Renderer* r=particleRenderer;if(!r||!r->particles)return 0;
        const uint64_t id=(uint64_t(3)<<60)|++r->weaponEffectSerial;
        r->particles->start(id,effect,pose,velocity,damage);return id;
    };
    common.armorParticles.move=[particleRenderer](uint64_t id,const bf::M4& pose,bf::V3 velocity,float damage){
        Renderer* r=particleRenderer;if(r&&r->particles&&id)r->particles->move(id,pose,velocity,damage);
    };
    common.armorParticles.stop=[particleRenderer](uint64_t id){
        Renderer* r=particleRenderer;if(r&&r->particles&&id)r->particles->stop(id);
    };
    common.armorPlayerPresent=[owner](int id){auto r=owner();return r->remoteLevel&&r->remoteLevel->remoteWorld()&&r->remoteLevel->remoteWorld()->player(uint8_t(id));};
    common.effects.particlesDisabled=[]{return false;};common.effects.hasGameServer=[]{return false;};
    common.lodRenderView=[owner]{return std::function<float()>{[owner]{return owner()->renderViewFieldOfView;}};};
    common.effects.cameraPosition=[owner]{return owner()->objectManagerCameraPosition;};
    common.effects.rendererFrame=[owner]{return owner()->remoteRenderFrame;};
    common.sound.disabled=[settings]{return settings->disabled()!=0;};common.sound.reload=[settings]{return settings->reload()!=0;};
    common.sound.setupHasMenu=[]{return true;};common.sound.scripts=scripts;
    common.sound.createSoundObject=[sound]{return sound->create();};
    const auto languageOptions=[self musicPlayer].soundLanguageOptions();
    services.console.command=[sound,languageOptions](auto&,const auto& command){
        return bf::originalSetupSoundLanguageCommand(command,languageOptions,"English",sound->directories);
    };
    common.controlPointTeamSet=[owner](const bf::ConquestControlPointDefinition& point,size_t index,int oldTeam,int newTeam){
        bf::ConquestControlEvent event;
        event.point=index;event.previousTeam=oldTeam;event.team=newTeam;event.teamChanged=true;
        [owner() presentCapture:point event:event];
    };
    common.configureSoldierSoundLanguage=[owner,sound,languageOptions](const std::string& name){
        auto& templates=owner()->remoteLevel->runtime().objects();
        bf::ObjectSoundLanguageServices language;
        language.soundOptions=[&]() -> const bf::ObjectSoundLanguageOptions& {return languageOptions;};
        language.setupLanguage=[]{return std::string("English");};
        language.findTemplateRadioLanguage=[&](const std::string& key)->std::optional<std::string>{
            if(auto soldier=templates.find(key))return soldier->radioLanguage;
            return {};
        };
        bf::originalConfigureSoldierSoundLanguage(name,language,sound->directories);
    };
    services.construction.rendererFrame=common.effects.rendererFrame;
    services.construction.pointFramesBeforeSleep=common.pointFramesBeforeSleep;
    renderer->remoteView=std::make_unique<bf::PlayerRenderView>(renderer->remoteViewShared);
    renderer->remoteView->setFieldOfView(renderer->startupWorldFieldOfView);
    renderer->remoteView->setViewDistance(renderer->fog.viewDistance);
    services.remote.localView=renderer->remoteView.get();
    services.remote.playerDisconnected=[owner](const std::string& name){
        auto r=owner();
        r->conquestMessages.radio(bf::menuByteStringUTF8(name)+" "+bf::menuUTF8(r->lexicon.at("DISCONNECTED")),0);
    };
    services.remote.clientsidePrediction=true;
    services.remote.viewDistance=[owner]{return owner()->fog.viewDistance;};
    services.remote.localScoutPlaced=[owner](uint8_t player,int team){
        auto* r=owner();if(!r)return;
        r->conquestMessages.gameInfo(bf::menuUTF8(r->lexicon.at("PLAYER_CALLED_FOR_ARTILLERY")),team);
        if(auto command=r->radioControls.sendRadioMessage(59))
            [r submitRemoteRadio:bf::net::ServerRadioMessageEvent{uint16_t(command->message),command->radio,player}];
    };
    renderer->movementLog=frontRemoteLoad?frontRemoteLoad->movementLog:nullptr;
    services.remote.movementLog=renderer->movementLog;
    services.remote.presentationTime=common.exactTime;
    services.remote.worldTime=[owner]{return std::chrono::duration<double>(std::chrono::steady_clock::now()-owner()->environmentStart).count();};
    services.remote.aiMainPresent=common.aiMainPresent;services.remote.sound=common.sound;
    services.remote.languageDirectoryUpdate=[owner,files,sound,languageOptions]{
        auto r=owner();auto& runtime=r->remoteLevel->runtime();
        auto* player=r->remoteLevel->remoteWorld()->localPlayer();
        if(!player)return;
        bf::originalUpdateTeamSoundLanguage(player->team(),runtime.game(),runtime.objects(),languageOptions,
            "English",sound->directories,sound->voiceLanguage,[&]{
                if(r->vehicleAudio)r->vehicleAudio->reloadTeamSounds(*files,sound->directories);
            });
    };
    services.remote.networkClass=bf::originalClientNetworkClass150;
    services.remote.playerClass=[](uint32_t id)->std::optional<bf::PlayerManagerClassInfo>{return id==bf::PlayerConstruction::classId?std::optional<bf::PlayerManagerClassInfo>{{id,0x8c425c}}:std::nullopt;};
    renderer->remoteBridge=frontRemoteBridge;renderer->remoteGeneration=generation;
    renderer->remoteLevel=std::make_shared<bf::net::NetworkClientLevel143>(files,content,std::move(services));
    if(!frontPhysicsWind)frontPhysicsWind=std::make_shared<bf::V3>(bf::V3{});
    renderer->remoteLevel->runtime().bindPhysicsWind(frontPhysicsWind);
    auto& cameraSpeeds=renderer->remoteLevel->runtime().game().freeCameraSpeeds;
    if(frontFreeCameraSpeeds)cameraSpeeds=frontFreeCameraSpeeds;
    else frontFreeCameraSpeeds=cameraSpeeds;
    if(frontAuditMuted&&std::getenv("OPENBF42_AUDIT_DDS_READS")){
        renderer->remoteLevel->textureResources().onDdsChecksumRead=[](const auto& request,uint32_t crc){
            std::cout<<"Remote DDS read: "<<request.span.offset<<' '<<request.span.size<<' '
                <<crc<<' '<<request.file<<'\n';
        };
    }
    renderer->remoteLevel->load();
    if(renderer->remoteLevel->loaded()){
        const size_t bound=renderer->remoteLevel->bindTreeSway(renderer->scene);
        if(std::getenv("OPENBF42_AUDIT_TREE_SWAY"))
            std::cout<<"Remote tree sway bindings="<<bound<<'\n';
    }
#if TARGET_OS_IPHONE
    renderer->fog=renderer->weatherBaseFog; // the level's own over the map's own, then the weather's over both
#endif
    renderer->remoteLevel->renderSettings().applyTo(renderer->fog,renderer->standardMeshLighting);
#if TARGET_OS_IPHONE
    renderer->weatherBaseFog=renderer->fog;[renderer applyWeatherFog];
#endif
    renderer->remoteView->setViewDistance(renderer->fog.viewDistance);
}
- (void)loadFrontRemoteModResources:(const bf::GameModActivation&)activation {
    if(!frontMod||frontMod->mod().id!=activation.mod().id)frontMusic.reset();
    frontMod=activation;frontResources=std::make_shared<bf::Vfs>();frontMod->mountShared(*frontResources);
    frontGraph=bf::RetailFrontMenu::load(*frontResources);frontLexicon=bf::MenuLexicon::load(*frontResources);
    frontSettings.reset();frontCreate.reset();frontAir.reset();[self loadFrontSettings];
    frontCatalog=bf::FrontLevel::catalog(*frontMod);frontLevels=frontCatalog;
}
- (void)loadFrontRemoteContent:(const bf::net::NetworkJoinContent&)content
                   generation:(uint64_t)generation result:(const std::shared_ptr<FrontRemoteLoadResult>&)result {
    if(generation!=frontServerGeneration){result->error="Connection cancelled";result->done.store(true);return;}
    const auto loadResult=result;auto old=self.renderer;
    // Names acquired under another mod must not be replayed against these archives.
    const bool sameMod=frontMod&&frontMod->mod().id==content.activation.mod().id;
    if(frontMod&&!sameMod){
        // Windows 1.61 XpackUtils permits an expansion frontend to join
        // the base game inline. Other installed-game changes relaunch Setup.
        const auto active=bf::canonical(frontMod->mod().id);
        const bool expansionToBase=bf::canonical(content.activation.mod().id)=="bf1942"&&(active=="xpack1"||active=="xpack2");
        if(!expansionToBase)loadResult->menuRoute=bf::net::InternetJoinMenu::Restart;
    }
    const auto mainPictures=sameMod&&loadResult->menuRoute==bf::net::InternetJoinMenu::Browser?frontListPictures:bf::net::MainMenuListPictures{};
    auto assets=std::make_shared<bf::Vfs>();
    frontRemoteContent=content;frontRemoteLoad=result;frontLoadActive=true;frontLoadCancelled=false;
    frontLevelReady=false;frontNext=nil;frontLoadFrames=0;frontLoadStat.reset();frontLoadClock={};
    frontLoadEpoch=std::chrono::steady_clock::now();frontNumbers["Load/LoadPercent"]=0;
    auto progress=[self,generation]{
        if(generation!=frontServerGeneration||frontLoadCancelled)throw std::runtime_error("Remote map loading cancelled");
        const float now=std::chrono::duration<float>(std::chrono::steady_clock::now()-frontLoadEpoch).count();
        if(!frontLoadClock.begin(now))return;
        try{
            if(NSApp.running)while(NSEvent* event=[NSApp nextEventMatchingMask:NSEventMaskAny untilDate:NSDate.distantPast inMode:NSDefaultRunLoopMode dequeue:YES])[NSApp sendEvent:event];
            if(generation!=frontServerGeneration||frontLoadCancelled)throw std::runtime_error("Remote map loading cancelled");
            frontNumbers["Load/LoadPercent"]=frontLoadStat.percent();++frontLoadFrames;
            [self refreshFront];[self draw];
        }catch(...){frontLoadClock.end();throw;}
        frontLoadClock.end();
    };
    try{
        [self loadFrontRemoteModResources:content.activation];
        const auto selected=std::find_if(frontLevels.begin(),frontLevels.end(),[&](const auto& level){return level.archive==content.levelArchive;});
        bf::demand(selected!=frontLevels.end(),"The server's installed map has no loading-screen definition");
        frontSelection=size_t(selected-frontLevels.begin());frontCreateLoading=false;
        // restartInternetJoin selects screen 3/state 1. SetLevel subsequently
        // changes TransitionEffect to 6 and restarts the load-screen callback.
        bf::SpawnMenuView joining;
        joining.numbers=frontNumbers;
        joining.numbers["StartingGame"]=2;
        joining.numbers["Load/LoadState"]=1;
        joining.numbers["TransitionEffect"]=6;
        // initLevels leaves its last accepted Level selected before SetLevel.
        // This owner belongs to the active catalogue, even on a fresh restart.
        if(!frontCatalog.empty())joining.numbers["Load/ShowDefaultLoadingPicture"]=1;
        joining.strings["Load/LoadPicture"]=selected->loadPicture;
        loadResult->loadMenuValues=frontGraph->immediateLoadActions(joining);
        if(!frontCatalog.empty())loadResult->loadMenuValues.try_emplace("Load/ShowDefaultLoadingPicture",1);
        loadResult->loadMenuValues.try_emplace("TransitionEffect",6);
        // The connection is deliberately retained across this Internet→Loading transition.
        [self goFront:bf::RetailFrontPage::Loading];[self playFrontMusic:bf::FrontMusicTrack::Loading];[self draw];
        const auto loadPictures=frontLayout.loadPictures;
        bf::net::mountNetworkJoinContent(*assets,content);
        frontLoadStat.reset(bf::loadOriginalLoadCounter(*assets,content.levelPrefix).value_or(0));
        assets->loadingRead=[self](const std::string&,uint64_t bytes){frontLoadStat.recordRead(bytes);};assets->loadingCallback=progress;
        auto terrain=bf::Terrain::load(*assets,content.levelName);
        frontNext=loadMapRenderer(terrain,*assets,content.levelArchive,NO,false,&content.activation,nullptr,&content);
        frontNext->levelAssetsOwner=assets;frontNext->levelMusic=selected->backgroundMusic;
        // No startDeployment: server database/ghost registration owns actors.
        bf::demand(!frontNext->jeepWorld&&!frontNext->wakeRoster&&!frontNext->physicsPreview,"Remote loader created a local match");
        [self bindFrontRemoteLevel:frontNext files:assets content:content generation:generation loadPictures:loadPictures mainPictures:mainPictures menuRoute:loadResult->menuRoute];
        frontNext->spawnMenu.activate(true);
        if(frontNext->vehicleAudio)frontNext->vehicleAudio->setMenuMuted(true);
        loadResult->contentChecksum=frontNext->remoteLevel->verifiedChecksum(loadResult->challenge);
        loadResult->contentBoundary=frontNext->remoteLevel->loadingBoundary();
        frontLoadStat.finish();frontLoadClock.next=0;progress();assets->loadingCallback={};assets->loadingRead={};
        frontLoadActive=false;frontLevelReady=true;if([self frontBriefingReady])old->frontBackdrop=frontNext;
        [self refreshFront];[self draw];
        if(frontAuditMuted&&std::getenv("OPENBF42_AUDIT_FRONT_JOIN131"))
            bf::demand(std::none_of(frontLayout.buttons.begin(),frontLayout.buttons.end(),[](const auto& button){
                return button.action=="InfoMenu/DeActivateInfoMenu";
            }),"Ready appeared before the player database could receive the map receipt");
        self.window.subtitle=loadResult->contentChecksum?@"Map loaded. Waiting for player and vehicle data…":@"Server map loaded. Content verification is incomplete.";
    }catch(const std::exception& error){
        assets->loadingCallback={};assets->loadingRead={};frontLoadActive=false;frontNext=nil;frontLevelReady=false;
        loadResult->error=error.what();
        if(frontLoadCancelled){
            [self cancelFrontServerWork];old->frontBackdrop=nil;frontRemoteContent.reset();frontRemoteLoad.reset();
            [self playFrontMusic:bf::FrontMusicTrack::Menu];[self goFront:bf::RetailFrontPage::Internet];
            [self setFrontServerStatus:"Remote map loading cancelled."];
        }
    }
    loadResult->done.store(true,std::memory_order_release);
}
#if !TARGET_OS_IPHONE // audits
#include "client_remote_deployment_audit161.inc"
#include "../tools/viewer_infantry_session_check.inc"
- (void)auditFrontRemoteJoin:(NSString*)output {
    frontAuditMuted=YES;[self showStartupMenu];[self musicPlayer].setVolume(0);
    const char* portText=std::getenv("OPENBF42_AUDIT_GAME_PORT");
    bf::demand(frontAuditMuted&&portText,"Remote join audit requires an isolated loopback fixture");
    const long port=strtol(portText,nullptr,10);bf::demand(port>0&&port<=65535,"Invalid loopback fixture port");
    [self requestFrontServerKey:bf::net::Endpoint{}];
    auto sheet=self.window.attachedSheet;bf::demand(sheet!=nil,"Secure key sheet did not open");
    std::vector<NSSecureTextField*> secureFields;
    std::function<void(NSView*)> findFields=[&](NSView* view){if([view isKindOfClass:NSSecureTextField.class])secureFields.push_back(static_cast<NSSecureTextField*>(view));for(NSView* child in view.subviews)findFields(child);};
    findFields(sheet.contentView);bf::demand(secureFields.size()==3,"Key entry is not using secure fields");
    secureFields[0].stringValue=@"synthetic-loopback-key";
    secureFields[1].stringValue=@"synthetic-rome-key";
    secureFields[2].stringValue=@"synthetic-weapons-key";
    [self.window endSheet:sheet returnCode:NSAlertFirstButtonReturn];
    const auto inputDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while(!frontServerCredentials&&std::chrono::steady_clock::now()<inputDeadline)
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
    bf::demand(frontServerCredentials&&secureFields.front().stringValue.length==0,"Secure entry was not consumed and cleared");
    bf::demand([clientPreferences.dictionaryRepresentation.description rangeOfString:@"synthetic-loopback-key"].location==NSNotFound,"Key entry persisted credential material");
    if(std::getenv("OPENBF42_AUDIT_AFTER_SKIRMISH")){
        using Page=bf::RetailFrontPage;
        [self goFront:Page::InstantBattle];
        bf::demand(!frontLevels.empty(),"The installed game has no Instant Battle choices");
        frontCreateLoading=NO;[self beginFrontLoadWithBots:1];[self finishFrontLoad];
        bf::demand(self.renderer->jeepWorld||self.renderer->infantryEncounter,"Hosted round did not start");
        [self returnToFrontAfterRound];
        bf::demand(frontPage==Page::InstantBattle&&frontListPictures.returningToSkirmish&&
            !frontLevels.empty()&&frontSelection==0&&frontListPictures.initialSkirmishThumbnail==frontLevels.front().thumbnail,
            "DoneSkirmish did not restore the first localized row of the Instant Battle menu");
        [self draw];
        NSString* menuPicture=[[output stringByDeletingPathExtension] stringByAppendingString:@"-skirmish.png"];
        [self.renderer snapshot:menuPicture width:1280 height:900];
        std::cout<<"Hosted return: rows="<<frontLevels.size()<<" selected="<<frontLevels.front().directory<<'\n';
        if(std::string(std::getenv("OPENBF42_AUDIT_AFTER_SKIRMISH"))=="options"){
            [self goFront:Page::Options];[self draw];
        }
        [self goFront:Page::Multiplayer];[self draw];
    }
    if(std::getenv("OPENBF42_AUDIT_CUSTOM_GAME_VISIT")){
        using Page=bf::RetailFrontPage;
        const auto active=frontMod->mod().id;
        [self frontAction:"MainNavigationCustomGame"];
        bf::demand(frontPage==Page::CustomGame,"Custom Game did not open");
        auto list=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[](const auto& widget){
            return widget.enabled&&widget.binding=="CustomGame/CustomGameList";
        });
        bf::demand(list!=frontLayout.widgets.end(),"Missing Custom Game list");
        const auto& games=frontMods->mods();
        const size_t end=std::min(games.size(),frontModFirst+list->visibleRows);
        size_t row=frontModFirst;
        while(row<end&&games[row].id==active)++row;
        bf::demand(row<end,"Install a second game for the Custom Game browsing check");
        [self clickFront:bf::V2{list->rectangle[0]+22,list->firstRowY+list->rowHeight*(float(row-frontModFirst)+.5f)}];
        bf::demand(frontModSelection==row&&frontMod->mod().id==active,"Highlighting a game changed the active content");
        [self frontAction:"MainNavigationMultiplayer"];
    }
    [self goFront:bf::RetailFrontPage::Internet];
    const char* soldierTemplate=std::getenv("OPENBF42_AUDIT_DEPLOY161");
    auto join=[&](uint16_t gamePort,bool deploy=false){
        [self beginFrontServerConnection:bf::net::Endpoint{"127.0.0.1",gamePort}];
        bf::demand(frontPage==bf::RetailFrontPage::Loading&&![self frontBriefingReady]&&
            std::none_of(frontLayout.buttons.begin(),frontLayout.buttons.end(),[](const auto& b){return b.action=="InfoMenu/DeActivateInfoMenu";}),
            "Joining did not enter the pre-map connection screen");
        bf::demand(std::any_of(frontLayout.draws.begin(),frontLayout.draws.end(),[&](const auto& draw){
            return draw.text.find(frontJoinAddress)!=std::string::npos;
        }),"The original connecting screen did not paint the target address");
        [self.renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-connecting.png"] width:1280 height:900];
        auto joinToken=frontServerCancel;const auto joining=frontServerGeneration;
        [self cancelFrontDiscovery];
        bf::demand(joinToken&&!joinToken->load()&&frontServerGeneration==joining,"Cancelling browser queries disconnected the game transport");
        unsigned frames=0;const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(90);
        auto deploymentReady=[&]{return deploy&&[self frontBriefingReady];};
        while(frontServerConnecting&&!deploymentReady()&&std::chrono::steady_clock::now()<end){
            [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.01]];[self draw];++frames;
        }
        bf::demand(!frontServerConnecting||deploymentReady(),"Remote join audit timed out");
        if(std::getenv("OPENBF42_AUDIT_DATABASE_ROOTS")&&frontRemoteBridge)
            std::cout<<"Remote database connection: "<<frontRemoteBridge->error(joining)<<'\n';
        if(frontRemoteLoad&&!frontRemoteLoad->error.empty())throw std::runtime_error("Authenticated map load failed: "+frontRemoteLoad->error);
        bf::demand(frontRemoteContent&&frontNext&&frontNext->remoteLevel&&frontRemoteLoad&&frontRemoteLoad->done,"Authenticated server map was not loaded");
        return frames;
    };
    if(const char* firstPortText=std::getenv("OPENBF42_AUDIT_PREVIOUS_GAME_PORT")){
        const long firstPort=strtol(firstPortText,nullptr,10);
        bf::demand(firstPort>0&&firstPort<=65535&&firstPort!=port,"Prior join requires a distinct loopback fixture port");
        join(uint16_t(firstPort));
        bf::demand(frontLevelReady&&frontNext->remoteLevel->loaded()&&frontRemoteLoad->contentChecksum.has_value(),
            "Prior server level never completed content verification");
        const auto& previous=frontNext->remoteLevel->runtime().checksums();
        std::cout<<"Prior remote join: map="<<frontRemoteContent->activation.mod().id<<"/"<<frontRemoteContent->levelName
            <<" fingerprint="<<bf::net::mergeNetworkJoinChecksums(previous.ddsValue(),previous.consoleValue())<<'\n';
        [self leaveFrontPage];
        bf::demand(frontPage==bf::RetailFrontPage::Internet&&!frontNext&&!frontRemoteContent&&!self.renderer->frontBackdrop,
            "Leaving the earlier server did not release the level and return to the Internet browser");
        std::cout<<"Beginning second loopback join"<<std::endl;
    }
    const unsigned frames=join(uint16_t(port),soldierTemplate!=nullptr);
    bf::demand(frontLevelReady&&frontNext->remoteWorld&&!frontNext->jeepWorld&&!frontNext->physicsPreview&&!frontNext->wakeRoster,"Remote map created a counterfeit local match");
    bf::demand(frontNext->vehicleModels.vehicles.empty(),"Remote client spawned vehicles without a server announcement");
    bf::demand(frontRemoteContent->startupInvocation().args[0]=="join","Remote load lost original join mode");
    bf::demand(frontNext->remoteLevel&&!frontNext->remoteLevel->runtime().sources().empty(),"Remote client did not execute its actual retained ordered loader");
    const bool ready=frontNext->remoteLevel->loaded();
    bf::demand(ready==frontRemoteLoad->contentChecksum.has_value()&&ready==frontRemoteLoad->contentBoundary.empty(),
        "Content receipt and original load result disagree");
    std::cout<<"Remote content receipt ready: "<<int(ready)<<'\n';
    size_t scaledInstances=0,scaledTrees=0,namedSuns=0,sunVertices=0;
    std::map<int32_t,size_t> spawnerTeams;
    using PlacedKey=std::tuple<std::string,float,float,float>;
    std::map<PlacedKey,size_t> placedRoots,scriptControlPoints;
    const auto makeKey=[](const std::string& name,bf::V3 position){
        return PlacedKey{bf::canonical(name),float(position.x),float(position.y),float(position.z)};
    };
    auto& loadedLevel=*frontNext->remoteLevel;
    if(auto* world=loadedLevel.remoteWorld()){
        if(std::getenv("OPENBF42_AUDIT_DATABASE_ROOTS")){
            std::map<bf::ObjectNode*,uint16_t> roots;
            for(const auto& [id,object]:world->network().objects())if(!object->parent)roots.emplace(object,id);
            world->visitObjects([&](bf::ObjectNode& object,const bf::ObjectTemplateDeclaration& definition){
                auto found=roots.find(&object);
                if(found!=roots.end()){
                    const auto position=object.worldPosition();
                    std::cout<<"Remote database root: "<<found->second<<' '<<definition.id()<<' '<<definition.name
                        <<' '<<position.x<<' '<<position.y<<' '<<position.z<<'\n';
                }
            });
        }
        auto* selected=world->localPlayer()?world->localPlayer()->controlState().selectedCamera:nullptr;
        for(const auto& [networkId,object]:world->network().objects()){
            if(object!=selected)continue;
            auto* camera=world->camera(networkId);
            if(!camera)continue;
            auto* component=camera->networkable();
            if(component&&component->info())
                std::cout<<"Remote player camera: template="<<camera->definition().id()<<" network="<<networkId<<" descriptor="<<component->info()->name()<<'\n';
        }
    }
    for(const auto& entry:loadedLevel.identities().allRegisteredObjects()){
        auto* object=loadedLevel.contentObjects().simpleOwner(*entry.second);
        if(!object)continue;
        if(!entry.second->parent){
            const auto key=makeKey(object->definition()->name,entry.second->worldPosition());
            ++placedRoots[key];
            if(object->controlPoint())++scriptControlPoints[key];
        }
        if(entry.second->templateClass==0x94a1)++spawnerTeams[object->spawnerTeam()];
        if(object->definition()->lensFlare&&(entry.second->flags&8u)){
            ++namedSuns;sunVertices+=loadedLevel.contentObjects().flareVertexCount(*entry.second);
        }
        auto* mesh=object->geometryInstance();
        if(mesh&&simd_any(mesh->scale()!=mesh->declaration().scale)){
            if(mesh->declaration().geometryClass==bf::SceneryGeometryClass::TreeMesh)++scaledTrees;
            else ++scaledInstances;
        }
    }
    // A mod may place points unconditionally in its join script. The
    // presentation catalogue must match those executed placements, without
    // borrowing server-announced actors to satisfy this check.
    for(const auto& point:frontNext->conquestCatalog.points){
        auto found=scriptControlPoints.find(makeKey(point.name,point.position));
        bf::demand(found!=scriptControlPoints.end()&&found->second,
            ("Remote control-point projection disagrees with the join script at "+point.source).c_str());
        --found->second;
    }
    std::cout<<"Remote control points from join script: "<<frontNext->conquestCatalog.points.size()<<'\n';
    std::cout<<"Remote scaled non-tree meshes: "<<scaledInstances<<"\nRemote scaled trees: "<<scaledTrees<<'\n';
    std::cout<<"Remote named suns: "<<namedSuns<<", vertices: "<<sunVertices<<'\n';
    for(const auto& [team,count]:spawnerTeams)std::cout<<"Remote vehicle spawners on team "<<team<<": "<<count<<'\n';
    const auto authoredObjects=bf::parsePlacements(frontNext->levelAssetsOwner->text(frontRemoteContent->levelPrefix+"/StaticObjects.con"));
    size_t matchedObjects=0;
    for(const auto& placement:authoredObjects){
        auto found=placedRoots.find(makeKey(placement.name,placement.position));
        if(found!=placedRoots.end()&&found->second){++matchedObjects;--found->second;}
    }
    std::cout<<"Remote static placements matching map positions: "<<matchedObjects<<'/'<<authoredObjects.size()<<'\n';
    size_t authoredPoints=0,matchingPoints=0;
    auto unmatched=loadedLevel.spawnPoints().points();
    for(const auto& file:loadedLevel.runtime().sources()){
        const auto path=std::filesystem::path(bf::canonical(file.resolved));
        if(path.filename()!="soldierspawns.con")continue;
        for(const auto& placement:bf::parsePlacements(frontNext->levelAssetsOwner->text(file.resolved))){
            ++authoredPoints;
            const auto match=std::find_if(unmatched.begin(),unmatched.end(),[&](auto* node){
                auto* owner=loadedLevel.contentObjects().simpleOwner(*node);
                return owner&&bf::canonical(owner->definition()->name)==placement.name&&simd_all(node->worldPosition()==placement.position);
            });
            if(match!=unmatched.end()){++matchingPoints;unmatched.erase(match);}
        }
    }
    const auto& requests=loadedLevel.textureResources().textures().requests();
    const auto movies=std::count_if(requests.begin(),requests.end(),[](const auto& request){
        return request.loaded&&!request.cacheHit&&!request.dds&&std::filesystem::path(bf::canonical(request.file)).extension()==".bik";
    });
    std::cout<<"Remote menu movie textures opened: "<<movies<<'\n';
    const auto waterSpans=std::count_if(requests.begin(),requests.end(),[](const auto& request){
        return request.inPlace&&request.span.status==bf::net::DdsChecksumSpan::Status::Selected;
    });
    std::cout<<"Remote water surface DDS reads: "<<waterSpans<<'\n';
    size_t treeBuilds=0,treeReuses=0;
    for(const auto& geometry:loadedLevel.geometry().requests()){
        if(geometry.geometryClass!=bf::SceneryGeometryClass::TreeMesh||!geometry.built)continue;
        if(geometry.alreadyBuilt)++treeReuses;else ++treeBuilds;
    }
    std::cout<<"Remote tree templates built: "<<treeBuilds<<", reused: "<<treeReuses<<'\n';
    std::cout<<"Remote soldier spawn placements matching map positions: "<<matchingPoints<<'/'<<authoredPoints<<'\n';
    size_t spawnerPlacements=0;
    for(const auto& group:frontNext->remoteLevel->spawnPoints().objectSpawnerGroups())spawnerPlacements+=group.second.size();
    std::cout<<"Remote map soldier spawn points registered: "<<frontNext->remoteLevel->spawnPoints().points().size()<<'\n';
    std::cout<<"Remote map vehicle spawners assigned to groups: "<<spawnerPlacements<<'\n';
    std::cout<<"Remote mounted content: "<<frontRemoteContent->activation.mod().id<<"/"<<frontRemoteContent->levelName<<'\n';
    const auto modeScript=bf::canonical(frontRemoteContent->startupInvocation().file);
    bf::demand(std::any_of(loadedLevel.runtime().sources().begin(),loadedLevel.runtime().sources().end(),
        [&](const auto& source){return bf::canonical(source.resolved)==modeScript;}),("Announced mode script never opened. "+frontRemoteLoad->contentBoundary).c_str());
    std::cout<<"Remote startup script: "<<std::filesystem::path(modeScript).filename().string()<<'\n';
    size_t scriptsHashed=0,bytesHashed=0;
    for(const auto& source:loadedLevel.runtime().sources()){
        if(!source.crcActive||!source.byteCount)continue;
        ++scriptsHashed;
        bytesHashed+=source.byteCount+1; // OldConsole appends one LF per nonempty source.
    }
    std::cout<<"Remote hashed level scripts: files="<<scriptsHashed<<" bytes="<<bytesHashed<<'\n';
    const auto& measured=loadedLevel.runtime().checksums();
    std::cout<<"Remote checksum streams: scripts="<<measured.consoleValue()<<" textures="<<measured.ddsValue()<<'\n';
    std::cout<<"Remote local content measurement: "<<bf::net::mergeNetworkJoinChecksums(measured.ddsValue(),measured.consoleValue())<<'\n';
    std::cout<<"Remote ordered loader: sources="<<frontNext->remoteLevel->runtime().sources().size()
        <<" textures="<<frontNext->remoteLevel->textureResources().textures().requests().size()
        <<" registeredObjects="<<frontNext->remoteLevel->identities().allRegisteredObjects().size()
        <<" boundary="<<frontRemoteLoad->contentBoundary<<'\n';
    if(frontNext->remoteSounds){
        const auto& directories=frontNext->remoteSounds->directories.entries();
        if(auto language=directories.find("@Language");language!=directories.end())
            std::cout<<"Remote soldier voice directory: "<<language->second<<'\n';
    }
    bf::demand(frontRemoteContent->rules&&frontRemoteContent->rules->soldierFriendlyFireRatio==.5f&&
        !frontRemoteContent->rules->allowNoseCam&&frontRemoteContent->rules->ticketRatioOrRounds==1.5f,"Remote loading screen lost actual server rules");
    bf::demand(frames>2,"Authentication blocked menu rendering");
    if(std::getenv("OPENBF42_AUDIT_BERLIN_SCENERY173"))
        auditBerlinScenery(frontNext,output.stringByDeletingPathExtension);
    if(std::getenv("OPENBF42_AUDIT_REMOTE_SANDBAG173"))
        auditRemoteSandbag(frontNext,output.stringByDeletingPathExtension);
    if(std::getenv("OPENBF42_AUDIT_REMOTE_CLOTH173"))
        auditRemoteCloth(frontNext,output.stringByDeletingPathExtension);
    [self.renderer snapshot:output width:1280 height:900];
    if(soldierTemplate){
        [self auditRemoteDeployment161:output templateId:uint32_t(std::stoul(soldierTemplate))];
    }else{
        [self leaveFrontPage];bf::demand(frontPage==bf::RetailFrontPage::Internet&&!self.renderer->frontBackdrop,"Remote load did not return to browser");
    }
    frontServerCredentials.reset();
    std::cout<<"PASS secure synthetic authentication through local UDP, real archive checksum, server-selected map loading, "<<frames<<" render frames, original loading screen and clean return; no local world, public requests or real keys\n";
}
#endif
