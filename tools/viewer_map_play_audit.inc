// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_bot_construction.hpp"
// Exercise the same server and display-frame phases as the joined client.
static bool auditHostedMap(Renderer* r,NSString* paratrooperSnapshot=nil){
    bf::demand(r->wakeRoster&&r->wakeRoster->botCount()==r->wakeBotCount,"Selected map did not start its configured bot roster");
    auto& bots=*r->wakeRoster;auto& world=*r->jeepWorld;auto& soldier=*r->physicsPreview;
    if(std::getenv("OPENBF42_AUDIT_GUIDED")){
        auto step=[&]{world.step(soldier,{});bots.updateDisplayFrame(1.f/30);bots.finishDisplayFrame(1.f/30);
            world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);};
        auditHostedGuided(r,step);
        if(const char* count=std::getenv("OPENBF42_AUDIT_AFTER_GUIDED_TICKS")){
            const auto start=bots.ticks();
            const auto requested=std::stoul(count);
            for(unsigned i=0;i<requested&&world.conquestState()->playing();++i)step();
            bf::demand(bots.ticks()-start==requested,"Co-op stopped before completing the post-launch playtest");
            std::cout<<"Hosted world continued "<<requested<<" updates after guided control returned\n";
        }
        return world.playerState().alive;
    }
    const char* requestedTicks=std::getenv("OPENBF42_AUDIT_HOSTED_TICKS");
    // Include the configured initial spawn wait, then exercise90 actual
    // playing ticks. An explicit tick count still controls focused fixtures.
    const unsigned ticks=requestedTicks?std::stoul(requestedTicks):
        unsigned(std::ceil(std::max(0.f,world.playerState().remaining)*30.f))+90u;
    std::array<std::set<int>,3> deployed;std::map<int,bf::V3> firstPositions;bool moved=false;
    bool capturedParatrooper=false,localDeployed=world.playerState().alive;
    const char* requestedKit=std::getenv("OPENBF42_AUDIT_BOT_FIRE_KIT");
    std::optional<size_t> encounterBot;
    std::map<std::string,uint16_t> initialShots;
    if(requestedKit){
        for(size_t j=0;j<bots.botCount()&&!encounterBot;++j){
            auto& b=bots.bot(j);
            if(!b.soldier()||!b.player.alive||b.player.team==world.playerState().team||
               !b.hand.inventory||!b.hand.inventory->kit()||bf::canonical(b.hand.inventory->kit()->name)!=bf::canonical(requestedKit))continue;
            if(b.soldier()->seated()&&!bots.auditBotVehicleExit(j))continue;
            auto forward=b.soldier()->cameraWorld().columns[2].xyz;forward.y=0;
            if(simd_length(forward)<.01f)continue;
            forward=simd_normalize(forward);
            const auto start=soldier.state().object.worldPosition();
            float best=std::numeric_limits<float>::infinity();bf::V3 chosenTarget{},chosenGunner{};
            for(float x=12;x<r->terrain.worldSize;x+=24)for(float z=12;z<r->terrain.worldSize;z+=24){
                bf::V3 target{x,0,z};auto gunner=target-forward*15.f;
                target.y=r->terrain.facetedCollisionSurfaceAt(target.x,target.z).height+.1f;
                gunner.y=r->terrain.facetedCollisionSurfaceAt(gunner.x,gunner.z).height+.1f;
                const float distance=simd_length_squared(target-start);
                if(std::min(target.y,gunner.y)<r->terrain.waterLevel+2||std::abs(target.y-gunner.y)>1||distance>=best)continue;
                chosenGunner=gunner;chosenTarget=target;best=distance;
            }
            if(!std::isfinite(best))continue;
            b.soldier()->state().object.setPhysicsPosition(chosenGunner);b.soldier()->inheritVehicleExitVelocity({0,0,0});
            soldier.state().object.setPhysicsPosition(chosenTarget);soldier.inheritVehicleExitVelocity({0,0,0});
            for(const auto& [slot,item]:b.hand.inventory->items()){
                const auto& gun=item->firearms().definition();
                if(!gun.velocityDependentOnHeat&&(gun.heatPerFire!=0||gun.coolingPerSecond!=0))initialShots[gun.name]=b.shotsFired(gun);
            }
            encounterBot=j;
        }
        bf::demand(encounterBot&&!initialShots.empty(),"Could not place an opposing bot with a heated weapon from the selected kit");
    }
    if(std::getenv("OPENBF42_AUDIT_BOT_PRONE_MUZZLE")){
        bf::demand(encounterBot.has_value(),"Prone muzzle check requires an opposing gunner");
        auto& owner=bots.bot(*encounterBot);auto& gunner=*owner.soldier();
        const auto previous=world.weaponEvent;
        struct Restore {bf::JeepLiveWorld& world;decltype(world.weaponEvent) fn;~Restore(){world.weaponEvent=fn;}} restore{world,previous};
        const uint64_t first=(owner.hand.presentationOwner|(uint64_t(1)<<59))+1;
        std::optional<bf::VehicleWeaponEvent> shot,refresh;
        world.weaponEvent=[&](const auto& event){
            if(previous)previous(event);
            if(event.owner!=first)return;
            if(event.kind==bf::VehicleWeaponEvent::Kind::Muzzle)shot=event;
            if(event.kind==bf::VehicleWeaponEvent::Kind::MuzzlePose)refresh=event;
        };
        for(unsigned n=0;n<ticks&&owner.player.alive&&!shot;++n){
            world.step(soldier,{});bots.updateDisplayFrame(1.f/30);[r updateWakeRosterVisuals];
            bots.finishDisplayFrame(1.f/30);world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        }
        bf::demand(shot.has_value(),"Hosted gunner did not start a muzzle effect");
        auto sample=[&]{
            refresh.reset();bots.refreshWeaponVisualPoses();
            bf::demand(refresh.has_value()&&refresh->owner==shot->owner,"Rendered flash has a different owner from the firing bot");
            const auto& draw=r->rosterDraws.at(*gunner.worldGridObjectId());
            const auto* item=owner.hand.inventory->selectedItem();
            const auto& child=item->firearms().definition().childEffects.at(0);
            auto held=bf::originalMatrixMultiply(draw.weapon->root(),gunner.state().object.worldTransform());
            auto expected=bf::originalMatrixMultiply(child.relative,held);
            bf::demand(simd_distance(expected.columns[3].xyz,refresh->world.columns[3].xyz)<.001f,"Muzzle departed from the rendered gun");
            return expected.columns[3].y-gunner.state().object.worldPosition().y;
        };
        const auto advancePose=[&](bool toggle){
            bf::SoldierPreviewInput control;control.prone=toggle;
            bf::demand(gunner.beginPlayerSimulation(control),"Unable to apply prone input to the firing soldier");
            gunner.integratePlayerSimulation();
            const auto members=bf::SoldierPreview::prepareGridCohort({&gunner});bf::SoldierPreview::finishGridCohort(members);
            gunner.finishPlayerSimulation(unsigned(gunner.frames()+1));gunner.visualUpdate(1.f/30);
            [r updateWakeRosterVisuals];gunner.finishAnimationFrame();
        };
        for(int n=0;n<45;++n)advancePose(false);
        const bool startedProne=gunner.pose()==2;
        const auto before=gunner.lowerAnimation()->name();
        const float firstHeight=sample();
        advancePose(true);
        for(int n=0;n<90;++n)advancePose(false);
        const auto after=gunner.lowerAnimation()->name();
        std::cout<<"Observed firing soldier poses "<<before<<" -> "<<after<<std::endl;
        bf::demand((gunner.pose()==2)!=startedProne,"Prone input did not switch firing stance");
        const float secondHeight=sample();
        const float prone=startedProne?firstHeight:secondHeight,standing=startedProne?secondHeight:firstHeight;
        bf::demand(standing-prone>.45f,"Muzzle did not descend with the gunner");
        std::cout<<"PASS hosted muzzle tracks the gun in standing and prone poses; height change "<<standing-prone<<" m"<<std::endl;
        return true;
    }
    if(const char* transition=std::getenv("OPENBF42_AUDIT_BOT_GUN_LOOP")){
        bf::demand(encounterBot.has_value(),"Gun loop check requires an opposing bot with the requested kit");
        auto& actor=bots.bot(*encounterBot);
        bf::GameplaySoundBank bank;
        for(const auto& [slot,item]:actor.hand.inventory->items())
            for(const auto& script:item->firearms().definition().soundScripts)bank.load(*r->modelAssets,script,"");
        std::set<std::string> loaded;
        for(const auto& entry:bank.performances)loaded.insert(entry.first);
        bf::GameplaySoundScene mixer(std::move(bank),[]{return 1u;});
        const auto hand=actor.hand.presentationOwner,server=hand|(uint64_t(1)<<59);
        const auto previous=world.weaponSound;
        struct Restore {bf::JeepLiveWorld& world;decltype(world.weaponSound) callback;~Restore(){world.weaponSound=std::move(callback);}} restore{world,previous};
        world.weaponSound=[&](const bf::GameplaySoundEvent& e){
            if(previous)previous(e);
            if((e.owner==hand||e.owner==server)&&loaded.count(e.performance))mixer.event(e);
        };
        std::vector<float> pcm(2940);
        auto mix=[&]{mixer.update(1.f/30,soldier.cameraWorld());mixer.mix(pcm.data(),1470,44100);};
        const bool board=std::string_view(transition)=="board";
        bf::demand(board||std::string_view(transition)=="death","Unknown firing-loop transition");
        std::string sample;
        for(unsigned i=0;i<ticks&&actor.player.alive&&sample.empty();++i){
            world.step(soldier,{});bots.updateDisplayFrame(1.f/30);bots.finishDisplayFrame(1.f/30);
            world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);mix();
            for(const auto& voice:mixer.audibleSources()){
                if(voice.owner!=server||!voice.loop||voice.patch!=5)continue;
                if(board){
                    if(!actor.hand.inventory->selectedItem()->canChange(actor.hand.recoil.remaining))continue;
                    const auto previousPosition=actor.soldier()->state().object.worldPosition();
                    for(size_t m=0;m<world.modelCount()&&!actor.soldier()->seated();++m){
                        if(world.modelDestroyed(m)||world.modelRemoved(m))continue;
                        auto& graph=world.dynamics(m).graph;
                        for(const auto& position:bf::vehiclePositions(graph)){
                            if(!bf::vehicleEntryPoint(graph,position.owner))continue;
                            actor.soldier()->state().object.setPhysicsPosition(graph.nodes[position.owner]->object.worldPosition());
                            if(bots.auditBotVehicleEntry(*encounterBot,m,position.owner))break;
                        }
                    }
                    if(!actor.soldier()->seated()){actor.soldier()->state().object.setPhysicsPosition(previousPosition);continue;}
                }
                sample=voice.recording;break;
            }
        }
        bf::demand(!sample.empty(),"Could not trigger the requested transition with an audible loop from the installed kit");
        if(!board){
            world.damageSoldier(*actor.soldier(),actor.soldier()->obstacleArmor()->maxHitpoints+1,actor.soldier()->state().object.worldPosition(),{});
            bf::demand(!actor.player.alive&&!actor.hand.inventory,"Bot death did not drop the firing kit");
        }
        // Stop mixing at the last listener pose. Silence must come from the real
        // lifecycle event, even when no later player input or distance change occurs.
        for(unsigned i=0;i<300;++i)mix();
        bf::demand(mixer.audibleSources().empty(),"Firing loop survived the loss of its active infantry owner");
        std::cout<<"PASS hosted "<<transition<<" released "<<sample<<" on "<<r->terrain.name<<std::endl;
        return world.playerState().alive;
    }
    std::map<std::string,unsigned> fired;
    const bool checkPilotChanges=std::getenv("OPENBF42_AUDIT_PILOT_CHANGES")!=nullptr;
    struct PilotApproach {
        const bf::ObjectNode* station=nullptr;
        std::weak_ptr<bf::AiPlanStatement> plan;
        bf::V3 start{};
    };
    std::vector<PilotApproach> approach(checkPilotChanges?bots.botCount():0);
    std::set<int> changingPilots;
    float greatestPilotTravel=0;
    const bool checkBotSpots=std::getenv("OPENBF42_AUDIT_BOT_ARTILLERY_SPOTS")!=nullptr;
    std::set<int> spotters;

    const bool checkTraffic=std::getenv("OPENBF42_AUDIT_BOT_TRAFFIC")!=nullptr;
    std::vector<const bf::ObjectNode*> lastRoot(checkTraffic?bots.botCount():0);
    std::vector<bool> lastAlive(checkTraffic?bots.botCount():0);
    std::map<const bf::ObjectNode*,size_t> byRoot;
    std::map<std::pair<int,std::string>,unsigned> entries,births;
    auto nearestFlag=[&](bf::V3 p){
        const auto& points=r->conquestCatalog.points;
        if(points.empty())return std::string{"none"};
        auto at=std::min_element(points.begin(),points.end(),[&](const auto& a,const auto& b){
            return simd_distance_squared(a.position.xz,p.xz)<simd_distance_squared(b.position.xz,p.xz);
        });
        return at->name;
    };
    for(unsigned i=0;i<ticks&&world.conquestState()->playing();++i){
        world.step(soldier,{});bots.updateDisplayFrame(1.f/30);bots.finishDisplayFrame(1.f/30);
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        localDeployed=localDeployed||world.playerState().alive;
        if(checkTraffic){
            for(size_t m=byRoot.size();m<world.modelCount();++m)byRoot.emplace(&world.dynamics(m).graph.nodes.front()->object,m);
            const bool sample=(i+1)%1800==0||i+1==ticks||!world.conquestState()->playing();
            std::map<std::pair<int,std::string>,unsigned> groundObjectives;
            for(size_t j=0;j<bots.botCount();++j){
                auto& actor=bots.bot(j);auto* controlled=actor.controlledObject();
                const bool alive=actor.player.alive&&actor.soldier()&&controlled;
                auto* root=alive&&actor.soldier()->seated()?&controlled->root():nullptr;
                if(alive&&!lastAlive[j])++births[{actor.player.team,nearestFlag(controlled->worldPosition())}];
                if(root&&root!=lastRoot[j]){
                    auto it=byRoot.find(root);
                    if(it!=byRoot.end())++entries[{actor.player.team,nearestFlag(root->worldPosition())+"/"+world.modelDefinition(it->second).name}];
                }
                if(sample&&alive){
                    const auto* route=dynamic_cast<const bf::AiMoveToWaypoints*>(bots.auditBotController(j).waypoints.get());
                    if(route&&!route->points().empty())++groundObjectives[{actor.player.team,nearestFlag(route->points().back().position)}];
                }
                lastAlive[j]=alive;lastRoot[j]=root;
            }
            if(sample){
                std::cout<<"TRAFFIC end="<<bots.ticks()<<" hulls="<<world.modelCount();
                for(const auto& [key,count]:births)std::cout<<" spawn("<<key.first<<","<<key.second<<")="<<count;
                for(const auto& [key,count]:entries)std::cout<<" boarding("<<key.first<<","<<key.second<<")="<<count;
                for(const auto& [key,count]:groundObjectives)std::cout<<" route("<<key.first<<","<<key.second<<")="<<count;
                std::cout<<std::endl;births.clear();entries.clear();
            }
        }
        if(checkBotSpots)for(const auto& camera:world.scoutCameras()){
            if(camera.player!=world.playerState().id&&deployed.at(camera.team).count(camera.player))
                spotters.insert(camera.player);
        }
        for(size_t j=0;j<bots.botCount();++j){
            auto& b=bots.bot(j);if(!b.soldier()||!b.player.alive)continue;
            deployed.at(b.player.team).insert(b.player.id);
            if(checkPilotChanges){
                const auto& plan=bots.auditBotController(j).plan.plan;
                auto* station=b.controlledObject();
                auto& prior=approach[j];
                if(!station||!b.soldier()->seated()||!plan||plan->infoType()!=7)prior={};
                else if(prior.station==station&&prior.plan.lock()==plan){
                    greatestPilotTravel=std::max(greatestPilotTravel,simd_length(station->worldPosition()-prior.start));
                }else if(auto model=world.modelForObject(*station)){
                    const auto& graph=world.dynamics(*model).graph;
                    if(bf::vehicleControlMap(graph.model.nodes[graph.index(*station)])==bf::VehicleControlMap::Air){
                        prior={station,plan,station->worldPosition()};changingPilots.insert(b.player.id);
                    }else prior={};
                }
            }
            if(encounterBot==j&&b.hand.inventory)for(const auto& [slot,item]:b.hand.inventory->items()){
                const auto& gun=item->firearms().definition();
                if(const auto entry=initialShots.find(gun.name);entry!=initialShots.end()){
                    const auto count=b.shotsFired(gun);
                    fired[gun.name]+=uint16_t(count-entry->second);
                    entry->second=count;
                }
            }
            const auto p=b.soldier()->state().object.worldPosition();
            auto [it,created]=firstPositions.emplace(b.player.id,p);
            if(paratrooperSnapshot&&created&&p.y-r->terrain.facetedCollisionSurfaceAt(p.x,p.z).height>20)
                std::cout<<"Airborne spawn "<<b.player.id<<" height "<<p.y<<" open "<<b.soldier()->parachuteOpen()<<" state "
                    <<(b.soldier()->parachuteAnimation()?b.soldier()->parachuteAnimation()->name():"absent")<<std::endl;
            if(!created&&simd_length(p-it->second)>2.f)moved=true;
            auto* airborne=b.soldier();
            if(paratrooperSnapshot&&!capturedParatrooper&&airborne->parachuteOpen()){
                const auto target=p+bf::V3{0,2,0};
                const auto priorCamera=r->snapshotCamera;
                r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(target+bf::V3{18,4,-25},target));
                [r snapshot:paratrooperSnapshot width:1280 height:900];r->snapshotCamera=priorCamera;
                const auto& draw=r->rosterDraws.at(*airborne->worldGridObjectId());
                bf::demand(draw.submitted&&draw.canopy&&!draw.canopyBuffers.batches.empty()&&r->previewProblem.empty(),
                    "Hosted paratrooper did not reach the shared soldier/canopy render path");
                capturedParatrooper=true;
            }
        }
    }
    std::cout<<"Hosted "<<r->terrain.name<<": "<<bots.ticks()<<" updates, Axis deployed "<<deployed[1].size()<<", Allied deployed "<<deployed[2].size()<<", observed travel "<<moved<<std::endl;
    if(checkPilotChanges){
        std::cout<<"Pilots executing equipment changes: "<<changingPilots.size()<<", longest travel within one plan: "<<greatestPilotTravel<<" m\n";
        bf::demand(greatestPilotTravel>2.f,"No pilot travelled under an equipment-change plan during the round");
    }
    if(checkBotSpots){
        std::cout<<"Deployed bots that placed an artillery spot: "<<spotters.size()<<'\n';
        bf::demand(!spotters.empty(),"No deployed bot placed an artillery spot in the hosted world");
    }
    if(requestedKit){
        unsigned total=0;
        for(const auto& [name,count]:fired)if(count){std::cout<<"Bot hand weapon "<<name<<": "<<count<<" shots\n";total+=count;}
        bf::demand(total>0,"No bot fired a handheld weapon with authored heating or cooling");
    }
    if(ticks>=300)bf::demand(!deployed[1].empty()&&!deployed[2].empty()&&moved,"Expected both teams to deploy and move");
    if(paratrooperSnapshot){
        bf::demand(capturedParatrooper,"Paratrooper screenshot requires an actually deployed airborne bot");
        std::cout<<"PASS authored airborne bot body and canopy rendered on "<<r->terrain.name<<std::endl;
    }
    // A long encounter may kill the idle human. Deployment is an observed
    // event during the round, not a requirement to survive its final frame.
    std::cout<<"Local deployment observed "<<localDeployed<<", alive at end "<<world.playerState().alive<<std::endl;
    return localDeployed;
}

static void auditAircraftRespawn(Renderer* r,const std::string& requested){
    [r startDeployment];auto& world=*r->jeepWorld;
    const auto count=world.modelCount();
    size_t target=0;
    while(target<count&&world.modelDefinition(target).name!=requested)++target;
    bf::demand(target<count,"The selected map did not spawn the requested vehicle");
    auto* armor=world.dynamics(target).armorFor(0);bf::demand(armor,"Target has no root armor");
    armor->damage(armor->hitpoints+1);
    for(unsigned n=0;n<7200;++n){
        world.finishCameraFrame(1.f/30);
        for(size_t index=count;index<world.modelCount();++index)if(world.modelDefinition(index).name==requested){
            bf::demand(r->mountedSoldierIk.size()==world.modelCount()&&r->vehicleAudio,"Respawn lost vehicle presentation or audio");
            r->vehicleAudio->sampleEngines(world);
            std::cout<<"PASS "<<requested<<" respawned with audio on "<<r->terrain.name<<" after "<<n+1<<" frames"<<std::endl;
            return;
        }
    }
    throw std::runtime_error("No replacement for the destroyed "+requested);
}
