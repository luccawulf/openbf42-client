// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_SUPPLIES")){
    using Kind=bf::MapCollectibles::Resource;
    auto& items=*active->collectibles;
    auto& world=*active->jeepWorld;
    auto& soldier=*active->physicsPreview;
    const auto original=soldier.state().object.worldTransform();
    auto findPlacement=[&](Kind kind)->const bf::MapCollectibles::Placement&{
        for(const auto& p:items.placements)if(items.definitions[p.definition].resource==kind)return p;
        throw std::runtime_error("Supply fixture needs a placed fuel can and toolbox");
    };
    const auto& can=findPlacement(Kind::FuelCan);
    const auto& box=findPlacement(Kind::RepairKit);
    auto center=[](const auto& placement){return (placement.bounds.minimum+placement.bounds.maximum)*.5f;};
    auto collectOnFoot=[&](const auto& p,double time){
        soldier.relocateLiving(bf::placementTransform(center(p),{0,0,0}));
        world.updateMapCollectibles(soldier,time);
    };
    items.reset();
    collectOnFoot(can,1);
    bf::demand(items.selectedSupply()&&items.selectedSupply()->resource==Kind::FuelCan&&items.hidden(can.instance),"Walking over fuel did not collect it");
    collectOnFoot(can,47);
    bf::demand(!items.hidden(can.instance),"Duplicate carried fuel consumed its respawn");
    collectOnFoot(box,48);
    bf::demand(items.selectedSupply()&&items.selectedSupply()->resource==Kind::RepairKit&&items.hidden(box.instance),"Toolbox was not independently selectable");
    bf::demand([active useCarriedVehicleSupply:YES]&&items.selectedSupply()->resource==Kind::FuelCan,"Cannot cycle back to fuel");
    size_t model=SIZE_MAX,entry=SIZE_MAX;
    for(size_t m=0;m<world.modelCount();++m){
        if(!active->vehicleModels.importedTruckWheels.count(world.modelDefinition(m).name))continue;
        auto& vehicle=world.dynamics(m);
        const auto point=bf::vehicleEntryPoint(vehicle.graph,0);
        if(!world.modelRemoved(m)&&!vehicle.destroyed(0)&&point){model=m;entry=*point;break;}
    }
    bf::demand(model!=SIZE_MAX,"Supply fixture needs a driveable CE car");
    auto& mobile=dynamic_cast<bf::PassiveVehiclePhysics&>(world.dynamics(model));
    auto advance=[&](bf::JeepLiveInput input={}){
        world.step(soldier,input);world.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    soldier.relocateLiving(world.modelWorld(model,entry));
    bf::JeepLiveInput toggle;toggle.use=true;advance(toggle);
    bf::demand(world.drivenModel()==model&&mobile.importedFuel()==1.f,"Cannot enter a fully fuelled CE car");
    bf::JeepLiveInput forward;forward.soldier.forward=1;
    for(unsigned i=0;i<112;++i)advance(forward);
    bf::demand(mobile.importedFuel().value()<1.f,"Driver throttle did not debit the vehicle fuel store");
    auto& root=mobile.graph.nodes[0]->object;
    auto current=root.worldTransform();
    auto moveRoot=[&](bf::V3 position){
        auto pose=current;pose.columns[3].xyz=position;root.setRootAbsoluteTransformation(pose);
    };
    moveRoot(center(can));
    world.updateMapCollectibles(soldier,100);
    bf::demand(mobile.importedFuel()==1.f&&items.hidden(can.instance),"Driving through a fuel can failed to refill the actual reservoir");
    world.updateMapCollectibles(soldier,146);
    bf::demand(!items.hidden(can.instance),"A fully fuelled vehicle consumed a second can");
    auto* armor=mobile.armorFor(0);
    bf::demand(armor&&armor->maxHitpoints>0,"CE vehicle lacks its hull");
    const auto grant=float(items.definitions[box.definition].amount);
    armor->hitpoints=std::max(1.f,armor->maxHitpoints-grant*1.5f);
    const auto prior=armor->hitpoints;
    moveRoot(center(box));
    world.updateMapCollectibles(soldier,147);
    bf::demand(armor->hitpoints==std::min(armor->maxHitpoints,prior+grant)&&items.hidden(box.instance),"Drive-over repair lost the scripted point grant");
    root.setRootAbsoluteTransformation(current);
    for(unsigned i=0;i<50;++i)advance(forward);
    advance(toggle);
    bf::demand(!world.driving()&&mobile.importedFuel().value()<1.f,"Fuel after driving did not persist across dismount");
    // Isolate range and view direction around the real vehicle and its real contact mesh.
    current=root.worldTransform();
    auto actor=original;actor.columns[3].xyz=current.columns[3].xyz+bf::V3{0,0,9};
    soldier.relocateLiving(actor);
    const auto eye=soldier.state().object.worldPosition();
    const auto direction=soldier.cameraWorld().columns[2].xyz;
    moveRoot(eye-direction*1.2f);
    bf::demand(![active useCarriedVehicleSupply:NO]&&items.selectedSupply()->resource==Kind::FuelCan,"Using a can behind the player consumed it");
    moveRoot(eye+direction*1.2f);
    bf::demand([active useCarriedVehicleSupply:NO]&&mobile.importedFuel()==1.f&&items.selectedSupply()->resource==Kind::RepairKit,"Carried fuel failed to refill the faced vehicle");
    armor->heal(armor->maxHitpoints);
    bf::demand(![active useCarriedVehicleSupply:NO]&&items.selectedSupply(),"Full hull consumed a carried toolbox");
    armor->hitpoints=std::max(1.f,armor->maxHitpoints-5.f);
    bf::demand([active useCarriedVehicleSupply:NO]&&armor->hitpoints==armor->maxHitpoints&&!items.selectedSupply(),"Carried toolbox failed to repair and leave inventory");
    root.setRootAbsoluteTransformation(current);soldier.relocateLiving(original);
    std::cout<<"PASS "<<map<<" CE fuel debit, drive-over refill/repair, full/duplicate rejection, carried selection, aimed use and 45-second respawn"<<std::endl;
}
if(std::getenv("OPENBF42_AUDIT_CE_TRAIN")){
    auto& scene=active->scene;
    auto& animation=*active->sceneAnimation;
    const auto route=bf::EagleTrainRoute::read(active->modelAssets->read(active->terrain.prefix+"/openbf42/train.bin"),active->terrain.prefix);
    auto findInstance=[&](const std::string& name,std::optional<bf::V3> at){
        for(size_t i=0;i<scene.instances.size();++i){
            const auto& mesh=scene.instances[i];
            if(mesh.object==name&&(!at||simd_distance(mesh.matrix.columns[3].xyz,*at)<.001f))return i;
        }
        throw std::runtime_error("Missing CE train fixture mesh "+name);
    };
    const auto train=findInstance(route.train,{}),station=findInstance(route.platform,route.startPlatform);
    auto coll=[&](size_t instance)->const bf::Collider&{
        for(const auto& shape:scene.colliders)if(shape.sceneInstance==instance)return shape;
        throw std::runtime_error("Missing CE station or train collision");
    };
    const auto& locomotive=scene.instances[train];
    const auto origin=locomotive.matrix.columns[3].xyz;
    bf::demand(locomotive.moving&&animation.hasStationTrigger(),"Train not registered as moving scenery");
    auto& soldier=*active->physicsPreview;
    const auto saved=soldier.state().object.worldTransform();
    const auto initialLow=coll(train).low;
    auto pose=saved;
    // Drop the soldier onto a horizontal station triangle, so the actual
    // narrow-phase contact sends the mission's local-player Touched event.
    float top=-INFINITY;
    for(const auto& face:coll(station).triangles){
        const auto centroid=(face.a+face.b+face.c)/3.f;
        const auto normal=simd_cross(face.b-face.a,face.c-face.a);
        if(centroid.y>top&&std::abs(normal.y)>.9f*simd_length(normal)){
            top=centroid.y;pose.columns[3].xyz=centroid+bf::V3{0,1.08f,0};
        }
    }
    bf::demand(std::isfinite(top),"Station has no horizontal contact surface");
    soldier.relocateLiving(pose);
    for(unsigned i=0;i<90;++i)active->jeepWorld->step(soldier,{});
    auto moving=locomotive.matrix.columns[3].xyz;
    bf::demand(moving.x>origin.x+.2f&&moving.y==origin.y&&moving.z==origin.z,"Actual station contact did not start the train");
    bf::demand(std::abs((coll(train).low.x-initialLow.x)-(moving.x-origin.x))<.001f,"Train collision failed to follow its rendered mesh");
    animation.updateNormal(160);
    auto arrival=locomotive.matrix.columns[3].xyz;
    bf::demand(std::abs(arrival.x-route.destination.x)<route.brakingRange*route.scale,"Train did not reach the destination station");
    animation.playerTouched(scene.instances[station].objectId);animation.updateNormal(2);
    bf::demand(simd_all(locomotive.matrix.columns[3].xyz==arrival),"Train departed twice");
    animation.reset();soldier.relocateLiving(saved);
    bf::demand(simd_all(locomotive.matrix.columns[3].xyz==origin),"Train reset did not restore the consist");
    std::cout<<"PASS "<<map<<" train, station contact, moving collision, one-shot arrival and reset; distance "<<arrival.x-origin.x<<" m"<<std::endl;
}
if(std::getenv("OPENBF42_AUDIT_CE_SNIPER")){
    auto& world=*active->jeepWorld;
    auto& soldier=*active->physicsPreview;
    auto& inventory=*world.soldierInventory();
    int slot=0;
    for(const auto& [n,item]:inventory.items())if(item->definition().zoom.eagleSniper)slot=n;
    bf::demand(slot>0&&slot<10,"CE loadout has no imported scoped rifle");
    const int other=inventory.selectedIndex();
    inventory.collectEagleEquipment(16+slot,10,200);
    auto step=[&]{
        bf::JeepLiveInput input;input.seat=active->pendingSeat;active->pendingSeat=0;
        world.step(soldier,input);soldier.finishAnimationFrame();
    };
    const auto token="IDKey_"+std::to_string(slot);
    auto press=[&]{[self boundInput:token down:YES];step();};
    auto release=[&]{[self boundInput:token down:NO];step();};
    press();release();
    for(unsigned i=0;i<40;++i)step();
    bf::demand(inventory.selectedIndex()==slot,"Real numbered control did not equip the rifle");
    auto& optic=inventory.selectedItem()->zoom();
    auto* view=world.soldierZoomView();const float base=view->fieldOfView;
    bf::demand(!optic.zoomed()&&[active scopeHud].eagleSniper,"First selection unexpectedly enabled scope");
    bf::demand(!optic.alternate(0,0,0),"Alternate use incorrectly activated CE optics");
    press();world.finishSoldierWeaponFrame(1.f/30);
    bf::demand(!optic.zoomed()&&view->fieldOfView==base,"Scope changed before releasing number key");
    release();
    for(unsigned i=0;i<16;++i){
        world.finishSoldierWeaponFrame(1.f/60);
        const float p=(i+1)/16.f;
        bf::demand(std::abs(bf::originalRenderViewFovModifier(view->fieldOfView,base)-(1+15*p*p))<.0001f&&
            [active scopeHud].scopeIndex==(i==15),"CE frame projection or mask arrived at the wrong step");
    }
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-scope.png"] width:1280 height:720];
    press();release();world.finishSoldierWeaponFrame(1.f/10);
    bf::demand(![active scopeHud].scopeIndex&&view->fieldOfView<base,"Reticle persisted during zoom-out");
    press();release();world.finishSoldierWeaponFrame(1.f/20);
    bf::demand([active scopeHud].scopeIndex,"Reversing zoom did not preserve the previous step");
    active->pendingSeat=other;step();
    bf::demand(inventory.selectedIndex()==other&&view->fieldOfView==base&&!view->scopeVisible,"Changing items retained CE optics");
    std::cout<<"PASS "<<map<<" CE sniper number press/release, alternate-use isolation, 16-frame projection, scope mask and immediate deselection"<<std::endl;
}

#include "viewer_ce_campaign_train228.inc"
