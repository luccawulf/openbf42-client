// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the same server and display-frame phases as the joined client.
static bool auditHostedMap(Renderer* r,NSString* paratrooperSnapshot=nil){
    bf::demand(r->wakeRoster&&r->wakeRoster->botCount()==r->wakeBotCount,"Selected map did not start its configured bot roster");
    auto& bots=*r->wakeRoster;auto& world=*r->jeepWorld;auto& soldier=*r->physicsPreview;
    if(std::getenv("OPENBF42_AUDIT_GUIDED")){
        auditHostedGuided(r,[&]{world.step(soldier,{});bots.updateDisplayFrame(1.f/30);bots.finishDisplayFrame(1.f/30);
            world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);});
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
    std::map<std::string,unsigned> fired;

    for(unsigned i=0;i<ticks&&world.conquestState()->playing();++i){
        world.step(soldier,{});bots.updateDisplayFrame(1.f/30);bots.finishDisplayFrame(1.f/30);
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        localDeployed=localDeployed||world.playerState().alive;
        for(size_t j=0;j<bots.botCount();++j){
            auto& b=bots.bot(j);if(!b.soldier()||!b.player.alive)continue;
            deployed.at(b.player.team).insert(b.player.id);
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
