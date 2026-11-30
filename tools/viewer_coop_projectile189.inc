// SPDX-License-Identifier: GPL-3.0-or-later
// Hosted menu acceptance. A real bot must own the vehicle's running engine.
if(const char* launcher=std::getenv("OPENBF42_AUDIT_COOP_HOMING189")){
    auto& world=*active->jeepWorld;
    auto& human=*active->physicsPreview;
    auto& roster=*active->wakeRoster;
    auto& projectiles=world.weaponProjectiles();
    bf::demand(projectiles.modProjectileProfile&&projectiles.modRunningEngines,"Hosted projectile extension is absent");
    auto step=[&](const bf::JeepLiveInput& input){
        world.step(human,input);roster.updateDisplayFrame(1.f/30);[active updateWakeRosterVisuals];
        [active updateSpawnMenu:1.f/30];world.finishCameraFrame(1.f/30);
        human.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);roster.finishDisplayFrame(1.f/30);
    };
    const auto wanted=bf::canonical(launcher);
    const auto infantryStart=human.state().object.worldTransform();
    std::string kitName;int slot=0;
    for(const auto& [number,row]:active->kitProfile.teams.at(world.playerState().team)){
        const auto& kit=active->soldierInventoryCatalog.kits.at(bf::canonical(row.objectTemplate));
        for(const auto& [index,item]:kit.items)if(bf::canonical(item)==wanted){kitName=kit.name;slot=index;break;}
        if(slot)break;
    }
    bf::demand(slot!=0,"Selected team's installed kits do not contain the requested launcher");
    world.chooseSoldierKit(kitName);
    bf::JeepLiveInput equip;equip.seat=slot;step(equip);
    for(size_t i=0;i<70;++i)step({});
    auto* item=world.soldierInventory()->selectedItem();
    bf::demand(item&&bf::canonical(item->definition().name)==wanted,"Co-op did not equip requested launcher");
    auto round=item->firearms().definition().projectile;
    bf::demand(projectiles.modProjectileProfile(round).has_value(),"Selected ammunition has no active mod profile");
    const char* pilot=std::getenv("OPENBF42_AUDIT_LOCK_PILOT190");
    active->gameplayMap.fullscreen=false;active->spawnMenu.activate(false);active->spawnMenu.visible=false;
    const auto handRule=projectiles.modWeaponLockRules?projectiles.modWeaponLockRules(round,bf::ModWeaponStation::Hand):std::nullopt;
    const auto activeRule=pilot&&projectiles.modWeaponLockRules?projectiles.modWeaponLockRules("aim9",bf::ModWeaponStation::Aircraft):handRule;
    const bool checkLock=std::getenv("OPENBF42_AUDIT_WEAPON_LOCK190")||(activeRule&&activeRule->requireLockToFire);
    if(!pilot&&handRule&&handRule->requireScope){
        const auto ammo=item->firearms().totalAmmo();
        const auto serial=item->firearms().fireSerial();
        bf::JeepLiveInput hip;hip.fire=true;hip.soldier.fire=true;
        for(int i=0;i<12;++i)step(hip);
        bf::demand(!item->zoom().zoomed()&&!world.modWeaponLock().equipped&&
            item->firearms().totalAmmo()==ammo&&item->firearms().fireSerial()==serial,"Hip-fired shoulder missile");
        bf::JeepLiveInput raise;raise.altFire=true;step(raise);step({});
        bf::demand(item->zoom().zoomed()&&world.soldierZoomView()->scopeVisible,"Right-click did not raise the original scope");
        std::cout<<"PASS unscoped shoulder launcher refused fire; actual scope raised"<<std::endl;
    }
    if(pilot){
        bool entered=false;
        for(size_t own=0;own<world.modelCount()&&!entered;++own){
            if(bf::canonical(world.modelDefinition(own).name)!=bf::canonical(pilot)||world.modelRemoved(own)||world.modelDestroyed(own))continue;
            auto& graph=world.dynamics(own).graph;
            const auto door=bf::vehicleEntryPoint(graph,0);
            if(!door)continue;
            // Reserve the pilot station for the human in this staged encounter.
            // A nearby co-op bot can reach it during the infantry equip check.
            for(size_t slot=0;slot<roster.botCount();++slot){
                const auto& bot=roster.bot(slot);
                if(bot.player.team==world.playerState().team&&bot.controlledObject()==&graph.nodes.front()->object)
                    bf::demand(roster.auditBotVehicleExit(slot),"Friendly bot could not vacate the test pilot seat");
            }
            step({});
            auto pose=human.state().object.worldTransform();pose.columns[3].xyz=graph.nodes[*door]->object.worldPosition();
            human.relocateLiving(pose);
            bf::JeepLiveInput enter;enter.use=true;step(enter);
            if(world.drivenModel()==own&&world.occupiedControlNode()!=0){
                bf::JeepLiveInput firstSeat;firstSeat.seat=1;step(firstSeat);
            }
            entered=world.drivenModel()==own&&world.piloting()&&world.occupiedControlNode()==0;
            if(!entered&&world.driving()){step({});step(enter);}
        }
        bf::demand(entered,"Human did not take an available hosted aircraft's ordinary pilot seat");
    }
    size_t model=0,bot=0;bool found=false;
    const bool requireAir=std::getenv("OPENBF42_AUDIT_AIR_TARGET189")!=nullptr;
    const char* botAircraft=std::getenv("OPENBF42_AUDIT_LOCK_BOT190");
    const bool followRoute=std::getenv("OPENBF42_AUDIT_FOLLOW_REAL_ROUTE190")!=nullptr;
    const bool requireAirborne=std::getenv("OPENBF42_AUDIT_AIRBORNE_TARGET189")!=nullptr;
    for(unsigned i=0;i<3600&&!found;++i){
        const auto engines=projectiles.modRunningEngines();
        for(const auto& engine:engines){
            if(requireAir&&!engine.usesAirSetting)continue;
            auto& root=engine.component->root();
            const auto at=root.worldPosition();
            if(requireAirborne&&(!engine.usesAirSetting||at.y-active->terrain.heightAt(at.x,at.z)<(followRoute?75.f:12.f)))continue;
            for(bot=0;bot<roster.botCount();++bot){
                const auto& owner=roster.bot(bot);
                if(!owner.player.alive||owner.player.team==world.playerState().team||!owner.controlledObject()||
                   &owner.controlledObject()->root()!=&root)continue;
                for(model=0;model<world.modelCount();++model)
                    if(&world.dynamics(model).graph.nodes.front()->object==&root)break;
                if(model<world.modelCount()&&(!botAircraft||bf::canonical(world.modelDefinition(model).name)==bf::canonical(botAircraft))){found=true;break;}
            }
            if(found)break;
        }
        if(!found)step({});
    }
    bf::demand(found,"No enemy bot with a running vehicle engine observed");
    auto& body=world.dynamics(model);
    const auto forward=simd_normalize(human.cameraWorld().columns[2].xyz*bf::V3{1,0,1});
    const bf::V3 right={forward.z,0,-forward.x};
    const auto target=body.graph.nodes.front()->object.worldPosition();
    bf::V3 firingPoint=target-forward*100.f+right*6.f;
    firingPoint.y=active->terrain.heightAt(firingPoint.x,firingPoint.z)+.85f;
    if(!pilot)human.state().object.setPhysicsPosition(firingPoint);
    for(int i=0;i<2;++i)step({});
    std::cout<<"Co-op engine observation: enemy bot="<<roster.botName(bot)<<" vehicle="<<body.graph.model.name
        <<" kit="<<kitName<<" slot="<<slot<<" launcher="<<wanted<<" projectile="<<round
        <<" targetHeight="<<target.y-active->terrain.heightAt(target.x,target.z)<<" elevationDifference="<<target.y-firingPoint.y<<std::endl;
    std::optional<uint32_t> expectedLock;
    if(checkLock){
        const char* altitudeSetting=std::getenv("OPENBF42_AUDIT_AIR_HEIGHT190");
        const float altitude=altitudeSetting?std::stof(altitudeSetting):620.f;
        const bf::V3 center{active->terrain.worldSize/2,active->terrain.waterLevel+altitude,active->terrain.worldSize/2};
        auto stage=[](bf::VehicleDynamics& b,bf::V3 p){
            auto pose=matrix_identity_float4x4;pose.columns[3].xyz=p;
            b.graph.nodes.front()->object.setRootAbsoluteTransformation(pose);b.body.linear.position=p;
            b.body.linear.velocity={0,0,50};b.body.angular.velocity={0,0,0};
        };
        if(pilot){
            bf::demand(world.piloting()&&world.drivenModel().has_value(),"Waiting for enemy flight lost the pilot's station");
            auto& plane=world.dynamics(*world.drivenModel());
            const char* spacingSetting=std::getenv("OPENBF42_AUDIT_AIR_SPACING190");
            const float spacing=spacingSetting?std::stof(spacingSetting):1150.f;
            if(followRoute){
                // Move only the human. The opposing pilot keeps its current
                // real flight path, orientation, orders and engine state.
                auto targetPose=body.graph.nodes.front()->object.worldTransform();
                auto position=targetPose.columns[3].xyz-targetPose.columns[2].xyz*spacing;
                position.y=std::max(position.y,active->terrain.heightAt(position.x,position.z)+35.f);
                targetPose.columns[3].xyz=position;
                plane.graph.nodes.front()->object.setRootAbsoluteTransformation(targetPose);
                plane.body.linear.position=position;plane.body.linear.velocity=body.body.linear.velocity;
                plane.body.angular.velocity=body.body.angular.velocity;
            }else{
                stage(plane,center);stage(body,center+bf::V3{1,-34,spacing});
                plane.body.linear.velocity={0,0,120};
            }
            round="aim9";
        }else{
            auto camera=human.cameraObjectWorld();
            const auto eye=camera.columns[3].xyz;
            auto horizontal=simd_normalize(camera.columns[2].xyz*bf::V3{1,0,1});
            // Present a bot already in flight to the deployed player. Subsequent
            // movement, aim input, seek time and weapon activation use game ticks.
            stage(body,eye+horizontal*330.f+bf::V3{0,13,0});
        }
        for(const auto& engine:projectiles.modRunningEngines())
            if(&engine.component->root()==&body.graph.nodes.front()->object)expectedLock=engine.rootId;
        bf::demand(expectedLock.has_value(),"Bot aircraft lost its running registered engine");
        const bf::VehicleWeaponState* launcherState=&item->firearms();
        if(pilot){
            auto& graph=world.dynamics(*world.drivenModel()).graph;
            launcherState=nullptr;
            for(size_t n=0;n<graph.nodes.size();++n){
                if(graph.modelIndex.controlOwner(n)!=world.occupiedControlNode())continue;
                auto* gun=world.mountedFirearm(graph,n);
                if(gun&&gun->definition().projectile==round){launcherState=gun;break;}
            }
        }
        bf::demand(launcherState,"Pilot or soldier launch interlock test needs its own firearm");
        const auto initialAmmo=launcherState->totalAmmo();
        const auto initialFire=launcherState->fireSerial();
        bool recorded=false;
        for(unsigned tick=0;tick<245;++tick){
            if(world.modWeaponLock().acquired&&world.modWeaponLock().targetId==expectedLock)break;
            bf::JeepLiveInput input;
            const auto pose=pilot?world.cameraObjectWorld():human.cameraObjectWorld();
            const auto delta=body.graph.nodes.front()->object.worldPosition()-pose.columns[3].xyz;
            const float z=simd_dot(pose.columns[2].xyz,delta);
            const float x=simd_dot(pose.columns[0].xyz,delta),y=simd_dot(pose.columns[1].xyz,delta);
            if(!pilot){
                input.soldier.mouseX=std::clamp(std::atan2(x,z)*3.f,-.45f,.45f);
                input.soldier.mouseY=std::clamp(-std::atan2(y,z)*4.f,-.45f,.45f);
            }else{
                input.aircraft.throttle=1;
                // The pilot presses the same game controls available at the keyboard.
                input.aircraft.pitch=std::clamp(-8.f*y/std::max(z,1.f),-1.f,1.f);
                input.aircraft.yaw=std::clamp((followRoute?12.f:4.f)*x/std::max(z,1.f),-1.f,1.f);
            }
            if(tick<45){input.altFire=pilot!=nullptr;input.fire=!pilot;input.soldier.fire=!pilot;}
            step(input);
            bf::demand(launcherState->totalAmmo()==initialAmmo&&launcherState->fireSerial()==initialFire,
                "Attempt to fire before lock discharged the weapon");
            const auto& state=world.modWeaponLock();
            if(tick%30==0)std::clog<<"Neo lock tick "<<tick<<" equipped="<<state.equipped<<" id="<<state.targetId.value_or(0)
                <<" expected="<<*expectedLock<<" progress="<<state.progress<<" relative="<<x<<"/"<<y<<"/"<<z<<'\n';
            if(!recorded&&state.targetId==expectedLock&&state.progress>.2f&&!state.acquired){
                auditLockFeedback190(active,output,pilot?"air-tracking":"stinger-tracking",false);recorded=true;
            }
        }
        const auto& state=world.modWeaponLock();
        bf::demand(recorded&&state.targetId==expectedLock&&state.acquired,"Hosted continuous reticle did not lock the bot aircraft");
        auditLockFeedback190(active,output,pilot?"air-locked":"stinger-locked",true);
    }
    capture(@"coop-aa-target");
    struct Launch {uint64_t identity=0;bf::V3 position{},forward{};std::optional<uint32_t> target;};
    const auto launch=std::make_shared<Launch>();
    const auto notify=projectiles.aiFired;
    projectiles.aiFired=[notify,launch,player=world.playerState().id,round](const auto& shot){
        if(notify)notify(shot);
        if(shot.firingPlayer==player&&shot.definition->name==round){
            launch->identity=shot.identity;launch->position=shot.object->worldPosition();launch->target=shot.modLockedActor;launch->forward=shot.object->worldTransform().columns[2].xyz;
        }
    };
    const auto before=world.weaponShots();
    bf::JeepLiveInput trigger;trigger.fire=!pilot;trigger.soldier.fire=!pilot;trigger.altFire=pilot!=nullptr;
    for(int i=0;i<20&&!launch->identity;++i)step(trigger);
    projectiles.aiFired=notify;
    bf::demand(world.weaponShots()>before&&launch->identity,"Human co-op launcher did not create its game projectile");
    if(checkLock)bf::demand(launch->target==expectedLock,"Fired round lost the exact locked bot game object");
    float traveled=0;
    for(int i=0;i<4;++i){
        for(const auto& visual:world.projectileVisuals())if(visual.owner==launch->identity){
            traveled=simd_length(visual.world.columns[3].xyz-launch->position);
            if(traveled>1){capture(@"coop-aa-flight");break;}
        }
        if(traveled>1)break;
        step({});
    }
    bf::demand(traveled>1,"Human co-op round did not reach a visible frame after launch");
    std::cout<<"PASS human-owned "<<round<<" in co-op at bot vehicle: distance at first visible frame "
        <<traveled<<std::endl;
    if(checkLock&&pilot){
        // Follow the actual rendered round against the moving opponent. A correct ID
        // alone cannot detect a rocket flying away from the selected vehicle.
        auto& targetRoot=body.graph.nodes.front()->object;
        const float startDistance=simd_length(targetRoot.worldPosition()-launch->position);
        const auto camera=world.cameraObjectWorld();
        const auto direction=simd_normalize(targetRoot.worldPosition()-launch->position);
        std::cout<<"AIR_LAUNCH targetAlign="<<simd_dot(simd_normalize(launch->forward),direction)
                 <<" cameraAlign="<<simd_dot(simd_normalize(camera.columns[2].xyz),direction)
                 <<" shooterOffset="<<simd_length(launch->position-camera.columns[3].xyz)<<std::endl;
        struct Contact {bool direct=false;std::optional<float> explosionDistance;};
        const auto contact=std::make_shared<Contact>();
        const auto hitReceiver=projectiles.impact;
        projectiles.impact=[hitReceiver,contact,id=launch->identity,targetBody=&body](uint64_t fired,const auto& definition,
            bf::V3 start,bf::ObjectNode& source,const auto& hit,bf::VehicleDynamics* other,size_t node,bool objectHit){
            if(fired==id&&other==targetBody)contact->direct=true;
            if(hitReceiver)hitReceiver(fired,definition,start,source,hit,other,node,objectHit);
        };
        const auto blastReceiver=projectiles.detonation;
        projectiles.detonation=[blastReceiver,contact,id=launch->identity,tracked=&targetRoot](uint64_t fired,const auto& definition,bf::ObjectNode& source){
            if(fired==id)contact->explosionDistance=simd_length(source.worldPosition()-tracked->worldPosition());
            if(blastReceiver)blastReceiver(fired,definition,source);
        };
        const auto* armor=body.armorFor(0);
        const float beforeHealth=armor?armor->hitpoints:0;
        float closest=startDistance;unsigned observed=0;bf::V3 prior=launch->position;
        bf::JeepLiveInput holdingCourse;holdingCourse.aircraft.throttle=1;
        for(unsigned frame=0;frame<390;++frame){
            std::optional<float> separation;
            for(const auto& v:world.projectileVisuals())if(v.owner==launch->identity){
                const auto position=v.world.columns[3].xyz;
                const auto toward=targetRoot.worldPosition()-position;
                const auto displacement=position-prior;
                separation=simd_length(toward);
                if(std::getenv("OPENBF42_AUDIT_NEO_BODY190")&&(frame<3||frame%10==0))std::cout<<"AIR_PATH frame="<<frame<<" d="<<*separation<<" step="<<simd_length(displacement)
                    <<" forward="<<simd_dot(simd_normalize(displacement),direction)
                    <<" toward="<<simd_dot(simd_normalize(displacement),simd_normalize(toward))
                    <<" where="<<position.x<<"/"<<position.y<<"/"<<position.z
                    <<" target="<<targetRoot.worldPosition().x<<"/"<<targetRoot.worldPosition().y<<"/"<<targetRoot.worldPosition().z<<std::endl;
                prior=position;break;
            }
            if(!separation)break;
            closest=std::min(closest,*separation);++observed;
            if(contact->explosionDistance||contact->direct||body.removed()||body.destroyed(0))break;
            step(holdingCourse);
        }
        projectiles.detonation=blastReceiver;projectiles.impact=hitReceiver;
        if(contact->explosionDistance)closest=std::min(closest,*contact->explosionDistance);
        std::cout<<"AIR_INTERCEPT observed="<<observed<<" initial="<<startDistance<<" closest="<<closest
            <<" direct="<<contact->direct<<" explosionDistance="<<contact->explosionDistance.value_or(-1.f)
            <<" targetHP="<<beforeHealth<<"/"<<(armor?armor->hitpoints:0)<<std::endl;
        bf::demand(observed>=5&&closest<25,"Air-launched round did not pass close to its actual moving target");
        if(std::getenv("OPENBF42_AUDIT_REQUIRE_DAMAGE190"))
            bf::demand((contact->direct||contact->explosionDistance)&&armor&&armor->hitpoints<beforeHealth,
                "The launched round did not contact or detonate and damage the selected aircraft");
        if(std::getenv("OPENBF42_AUDIT_NEO_HIT_BALANCE")){
            const auto rule=projectiles.modProjectileProfile(round);
            bf::demand(armor&&rule&&projectiles.modDirectHitFraction,"Local impact rules were not installed");
            const auto fraction=projectiles.modDirectHitFraction(rule->impactProfile,body.graph.model.nodes.front());
            bf::demand(fraction&&std::abs(armor->hitpoints-std::max(0.f,beforeHealth-*fraction*armor->maxHitpoints))<.01f,
                "The hit aircraft received the wrong health loss");
        }
    }
    if(checkLock){
        bf::JeepLiveInput release;
        if(pilot&&world.piloting()){
            release.use=true;step(release);step({});
            bf::demand(!world.piloting()&&!world.modWeaponLock().acquired,"Exiting the pilot station kept the old lock");
            // Inventory input is disabled while falling. Stage the dismounted
            // pilot on the airfield before the independent hand-weapon check.
            if(auto inventory=world.soldierInventory();inventory&&world.playerState().alive){
                human.relocateLiving(infantryStart);
                for(unsigned n=0;n<60&&world.playerState().alive;++n)step({});
            }
        }
        if(world.playerState().alive&&world.soldierInventory()){
            // A deployed sidearm makes cue loss unambiguous even if the Stinger
            // carried by a dismounted pilot can see the same aircraft immediately.
            release={};release.seat=2;
            for(int i=0;i<180&&world.playerState().alive&&world.soldierInventory()&&world.soldierInventory()->selectedIndex()==slot;++i)step(release);
            bf::demand(!world.playerState().alive||!world.soldierInventory()||world.soldierInventory()->selectedIndex()!=slot,
                "Hosted player did not change away from the launcher");
        }
        for(int i=0;i<12&&world.modWeaponLock().targetId;++i)step({});
        bf::demand(!world.modWeaponLock().targetId,"Changing the active station or kit item retained the game lock");
        auditClearLockFeedback190(active);
    }
    if(std::getenv("OPENBF42_AUDIT_COOP_OBSERVE_BOT_SHOT189")){
        // The isolated observer mod draws a marker only after a round used
        // exclusively by carried infantry weapons has been created.
        bool observed=false;
        for(unsigned i=0;i<1800&&!observed;++i){
            if(i%60==0&&world.playerState().alive){
                for(size_t n=0;n<roster.botCount();++n){
                    auto& enemy=roster.bot(n);
                    if(!enemy.player.alive||enemy.player.team==world.playerState().team||!enemy.soldier()||
                       enemy.controlledObject()!=&enemy.soldier()->state().object||!enemy.hand.inventory)continue;
                    auto gun=enemy.hand.inventory->selectedItem();
                    if(!gun)continue;
                    const auto bullet=gun->firearms().definition().projectile;
                    if(bullet!="762x39_projectile"&&bullet!="556_projectile")continue;
                    auto at=enemy.controlledObject()->worldPosition()+enemy.soldier()->cameraWorld().columns[2].xyz*16.f;
                    at.y=active->terrain.heightAt(at.x,at.z)+.8f;
                    human.state().object.setPhysicsPosition(at);
                    break;
                }
            }
            step({});
            observed=!active->modExtensions->dispatch("hudDraw",{}).empty();
        }
        bf::demand(observed,"Isolated observer mod did not receive an infantry rifle projectile");
        capture(@"coop-bot-infantry-event");
        std::cout<<"PASS bot infantry projectile dispatched to local mod while the human withheld fire"<<std::endl;
    }
}
