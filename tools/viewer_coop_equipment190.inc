// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_COOP_EQUIPMENT190")){
    auto& world=*active->jeepWorld;auto& human=*active->physicsPreview;auto& roster=*active->wakeRoster;
    const auto startTick=roster.ticks();
    active->gameplayMap.fullscreen=false;active->spawnMenu.activate(false);active->spawnMenu.visible=false;
    auto step=[&](bf::JeepLiveInput input={}){
        human.setFirstPersonAnimation(!world.driving()||world.firstPersonVehicleCamera());
        world.step(human,input);human.visualUpdate(1.f/30);[active updateSoldierModels];
        roster.updateDisplayFrame(1.f/30);[active updateWakeRosterVisuals];[active updateSpawnMenu:1.f/30];
        world.finishCameraFrame(1.f/30);human.finishAnimationFrame();[active finishSoldierModelFrame];
        world.finishSoldierWeaponFrame(1.f/30);roster.finishDisplayFrame(1.f/30);
        bf::demand(world.playerState().alive,"Equipment test soldier died during hosted round");
    };
    std::string kitName;int slot=0;
    for(const auto& [_,row]:active->kitProfile.teams.at(world.playerState().team)){
        const auto& kit=active->soldierInventoryCatalog.kits.at(bf::canonical(row.objectTemplate));
        for(const auto& [idx,item]:kit.items)if(bf::canonical(item)=="mortar_weap"||bf::canonical(item)=="mortar_deploy"){
            kitName=kit.name;slot=idx;break;
        }
        if(slot)break;
    }
    bf::demand(slot,"Team has no carried mortar");
    world.chooseSoldierKit(kitName);
    // Start clear of the real dropped kit. The ordinary pickup action gives that kit priority.
    auto pose=human.state().object.worldTransform();const auto at=pose.columns[3].xyz;
    auto spot=at+bf::V3{8,0,8};spot.y=active->terrain.heightAt(spot.x,spot.z)+1.3f;
    if(std::getenv("OPENBF42_AUDIT_EQUIPMENT_BARE_GROUND")){
        bool found=false;
        for(int x=-32;x<=32&&!found;x+=4)for(int z=-32;z<=32&&!found;z+=4){
            auto p=at+bf::V3{float(x),0,float(z)};const float h=active->terrain.heightAt(p.x,p.z);p.y=h+1.3f;
            if(h>active->terrain.waterLevel+.5f&&active->terrain.collisionNormalAt(p.x,p.z).y>.995f&&
               std::abs(active->scene.floorAt(p,h)-h)<.01f){spot=p;found=true;}
        }
        bf::demand(found,"No bare ground near the co-op spawn for equipment validation");
    }
    pose.columns[3].xyz=spot;human.relocateLiving(pose);
    bf::JeepLiveInput equip;equip.seat=slot;step(equip);for(unsigned i=0;i<70;++i)step();
    auto* item=world.soldierInventory()->selectedItem();
    bf::demand(item&&item->definition().itemIndex==slot&&item->firearms().ammo()==1,"Co-op failed to equip carried mortar");
    const auto deploy=world.itemDeploy(item->definition().name,item->firearms().definition().projectile);
    bf::demand(deploy.has_value(),"Neo placement hook is absent");
    const auto first=world.modelCount();bf::JeepLiveInput fire;fire.fire=true;fire.soldier.fire=true;step(fire);
    for(unsigned i=0;i<65;++i)step();
    size_t model=first;
    while(model<world.modelCount()&&bf::canonical(world.modelDefinition(model).name)!=bf::canonical(deploy->vehicleTemplate))++model;
    bf::demand(model<world.modelCount()&&roster.vehicle(model)==&world.dynamics(model),"Hosted placement failed to register the deployed mortar");
    auto* original=roster.vehicle(model);
    auto& graph=original->graph;auto* root=&graph.nodes.front()->object;
    const auto p=root->worldPosition();
    const float terrainHeight=active->terrain.heightAt(p.x,p.z);
    const float floor=active->scene.floorAt(p,terrainHeight);
    auto support=std::find_if(graph.model.nodes.begin(),graph.model.nodes.end(),[&](const auto& node){
        return node.name==deploy->supportMeshNode;
    });
    const size_t supportIndex=support==graph.model.nodes.end()?0:size_t(support-graph.model.nodes.begin());
    bool checkedSupport=false;
    for(size_t n=0;n<graph.nodes.size();++n){
        const auto& part=graph.model.nodes[n];
        if(!part.initiallyVisible()||part.mesh.empty())continue;
        const auto& mesh=active->vehicleModels.meshes.at(part.mesh);
        float low=INFINITY,high=-INFINITY;
        for(const auto& material:mesh.parts)for(const auto& vertex:material.vertices){
            const auto point=simd_mul(world.modelWorld(model,n),simd_make_float4(vertex.position*part.meshScale,1)).xyz;
            float clearance=point.y-std::max(floor,active->terrain.heightAt(point.x,point.z));
            low=std::min(low,clearance);high=std::max(high,clearance);
        }
        if(std::isfinite(low))std::cout<<"EQUIPMENT_GROUND "<<part.name<<" bottom="<<low<<" top="<<high<<" root="<<p.y-floor
            <<" surfaceAboveTerrain="<<floor-terrainHeight<<std::endl;
        if(n==supportIndex){bf::demand(std::abs(low)<.05f,"Deployed equipment base is buried or floating");checkedSupport=true;}
    }
    bf::demand(checkedSupport,"The deployed equipment base was never observed");
    std::cout<<"COOP_EQUIPMENT placed="<<model<<" next="<<world.modelCount()<<" tick="<<roster.ticks()<<std::endl;
    bf::JeepLiveInput use;use.use=true;auto door=bf::vehicleEntryPoint(graph,0);
    bf::demand(door.has_value(),"Mortar has no authored entry");
    pose.columns[3].xyz=graph.nodes[*door]->object.worldPosition();human.relocateLiving(pose);step(use);
    bf::demand(world.drivenModel()==model,"Human could not use the co-op mortar");
    bf::VehicleWeaponState* mounted=nullptr;
    for(size_t i=0;i<graph.nodes.size()&&!mounted;++i)mounted=world.mountedFirearm(graph,i);
    bf::demand(mounted,"Emplaced equipment did not register its mounted weapon");
    auto shootMounted=[&]{
        const auto serial=mounted->fireSerial();
        for(unsigned i=0;i<65;++i)step();
        step(fire);
        for(unsigned i=0;i<75&&mounted->fireSerial()==serial;++i)step();
        bf::demand(mounted->fireSerial()==serial+1,"Co-op gunner could not fire the emplaced equipment");
    };
    shootMounted();for(unsigned i=0;i<75;++i)step();
    auto gunAmmo=world.weaponAmmo(model,"mortar_fire");step(use);
    bf::demand(!world.driving(),"Could not leave the deployed mortar");
    for(unsigned i=0;i<65;++i)step();
    pose.columns[3].xyz=root->worldPosition()+bf::V3{0,1,0};human.relocateLiving(pose);
    bf::JeepLiveInput pickup;pickup.pickup=true;step(pickup);
    bf::demand(world.modelRemoved(model)&&item->firearms().ammo()==1,"Ordinary pickup did not withdraw equipment");
    step(equip);for(unsigned i=0;i<75;++i)step();
    std::cout<<"COOP_EQUIPMENT picked_up="<<model<<" next="<<world.modelCount()<<" tick="<<roster.ticks()<<std::endl;
    pose.columns[3].xyz=spot;human.relocateLiving(pose);
    bf::demand(world.soldierInventory()->selectedItem()==item&&item->enabled(),"Recovered equipment was not selected");
    // Carried FireArms keep their authored heat across the kit transition.
    // Wait while that same hand item cools, then press primary once.
    for(unsigned i=0;i<900&&item->firearms().heat()>=1.f;++i)step();
    bf::demand(item->firearms().heat()<1.f&&item->primaryReady(),"Recovered equipment did not cool down");
    step(fire);for(unsigned i=0;i<90&&world.modelRemoved(model);++i)step();
    bf::demand(!world.modelRemoved(model)&&roster.vehicle(model)==original&&&original->graph.nodes.front()->object==root&&
        world.weaponAmmo(model,"mortar_fire")==gunAmmo,"Failed to restore the retained equipment and its remaining rounds");
    std::cout<<"COOP_EQUIPMENT restored="<<model<<" mounted_ammo="<<gunAmmo.value_or(-1)<<" tick="<<roster.ticks()<<std::endl;
    pose.columns[3].xyz=graph.nodes[*door]->object.worldPosition();human.relocateLiving(pose);step(use);
    bf::demand(world.drivenModel()==model,"Republished equipment lost its entry or host station");
    shootMounted();
    // Retire an unrelated, unoccupied initial placement through its normal Armor
    // path. The authored spawner must still publish a fresh ID after the reused one.
    size_t old=first;float delay=std::numeric_limits<float>::max();
    for(size_t i=0;i<first;++i){
        const auto& def=world.modelDefinition(i);const auto& spawner=def.spawnPlacement;
        if(!spawner||spawner->parent||!spawner->definition.active||spawner->definition.numberToSpawn!=-1||
            spawner->definition.useButtonRadius>0||world.latestVehicleForPlacement(i)!=i||world.modelRemoved(i)||
            world.modelDestroyed(i)||!world.dynamics(i).armorFor(0))continue;
        auto* body=roster.vehicle(i);auto* candidate=&body->graph.nodes.front()->object;
        if(simd_distance(candidate->worldPosition(),root->worldPosition())<80.f)continue;
        bool occupied=false;
        for(size_t j=0;j<roster.botCount();++j)if(auto* object=roster.bot(j).controlledObject())
            if(&object->root()==candidate)occupied=true;
        const auto longest=std::max(spawner->definition.minDelay,spawner->definition.maxDelay);
        if(!occupied&&longest<delay){old=i;delay=longest;}
    }
    bf::demand(old<first,"No unrelated respawning vehicle in validation round");
    const auto watermark=world.modelCount();auto* armor=world.dynamics(old).armorFor(0);
    bf::demand(armor->damage(armor->hitpoints+1),"Could not destroy the unrelated empty vehicle");
    std::optional<size_t> replacement;
    for(unsigned n=0;n<unsigned(std::ceil(delay*30))+180&&!replacement;++n){
        step();
        auto latest=world.latestVehicleForPlacement(old);
        if(latest&&*latest>=watermark)replacement=latest;
    }
    bf::demand(replacement&&roster.vehicle(*replacement)==&world.dynamics(*replacement)&&
        roster.vehicle(model)==original&&world.drivenModel()==model,"Unrelated spawner lost its new generation or replaced the mortar");
    for(unsigned i=0;i<120;++i)step();
    std::cout<<"COOP_OTHER_SPAWN "<<world.modelDefinition(old).name<<" slot="<<old<<" new="<<*replacement
        <<" retained_equipment="<<model<<std::endl;
    std::cout<<"PASS co-op equipment life cycle through "<<roster.ticks()-startTick<<" server updates"<<std::endl;
}
