// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_CAMPAIGN_AIR")){
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
    struct Aircraft {size_t index;bf::V3 start,forward;char mode;};
    std::vector<Aircraft> aircraft;
    size_t initial=0,deferred=0;
    const auto& catalog=active->vehicleModels;
    for(const auto& [name,routes]:catalog.importedActorRoutes)if(catalog.importedFighterParts.count(name)){
        for(const auto& route:routes)route.mode=='s'?++deferred:++initial;
    }
    for(size_t m=0;m<world.modelCount();++m){
        const auto& model=world.modelDefinition(m);
        if(!catalog.importedFighterParts.count(model.name))continue;
        const auto* route=bf::ce::campaignRouteAt(catalog.importedActorRoutes,model.name,model.world.columns[3].xyz);
        if(!route)continue;
        const auto pose=world.modelWorld(m,0);
        bf::demand(route->mode!='s'&&!world.modelRemoved(m),"A deferred or missing campaign aircraft appeared at startup");
        bf::demand(simd_distance(model.world.columns[3].xyz,route->points.front())<.01f,"Campaign aircraft lost its starting altitude");
        aircraft.push_back({m,pose.columns[3].xyz,model.world.columns[2].xyz,route->mode});
    }
    bf::demand(initial&&aircraft.size()==initial,"Campaign aircraft count differs from its original map");
    for(int frame=0;frame<120;++frame){
        world.step(soldier,{});world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();
        world.finishSoldierWeaponFrame(1.f/30);
    }
    for(const auto& plane:aircraft)if(plane.mode=='p'){
        const auto delta=world.modelWorld(plane.index,0).columns[3].xyz-plane.start;
        const float along=simd_dot(delta,plane.forward);
        bf::demand(along>25&&simd_length(delta.xz)>25,"Campaign patrol did not advance on its initial course");
        std::cout<<"PASS CE aircraft patrol "<<world.modelDefinition(plane.index).name<<" advanced "<<along<<" m\n";
    }
    std::cout<<"PASS "<<map<<" has "<<initial<<" original campaign aircraft at startup and "<<deferred<<" deferred routes\n";
}
if(std::getenv("OPENBF42_AUDIT_CE_AIRSHIP")){
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
    size_t model=0;
    while(model<world.modelCount()&&!active->vehicleModels.importedAirships.count(world.modelDefinition(model).name))++model;
    bf::demand(model<world.modelCount(),"No live CE airship");
    auto& body=world.dynamics(model);
    auto step=[&](bf::JeepLiveInput input={}){
        world.step(soldier,input);if(world.driving())world.cameraWorld(1.f/30);
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    const auto initial=world.modelWorld(model,0);
    for(int i=0;i<60;++i)step();
    bf::demand(simd_distance(world.modelWorld(model,0).columns[3].xyz,initial.columns[3].xyz)<.25f,"Unoccupied airship lost buoyancy");
    auto entry=bf::vehicleEntryPoint(body.graph,0);bf::demand(bool(entry),"Airship missing pilot entry");
    soldier.relocateLiving(world.modelWorld(model,*entry));bf::JeepLiveInput use;use.use=true;step(use);
    bf::demand(world.drivenModel()==model&&world.occupiedControlNode()==0,"Cannot enter the Zeppelin gondola");
    bf::JeepLiveInput forward;forward.aircraft.throttle=1;
    for(int i=0;i<150;++i)step(forward);
    const auto traveled=simd_dot(world.modelWorld(model,0).columns[3].xyz-initial.columns[3].xyz,initial.columns[2].xyz);
    bf::demand(traveled>10,"Airship throttle did not propel its hull");
    const auto straight=world.modelWorld(model,0);
    forward.aircraft.yaw=.7f;forward.aircraft.pitch=-.45f;
    for(int i=0;i<60;++i)step(forward);
    const auto climb=world.modelWorld(model,0);
    bf::demand(climb.columns[3].y>straight.columns[3].y+1&&
        simd_distance(straight.columns[2].xyz,climb.columns[2].xyz)>.05f,"Airship steering or vertical input was lost");
    auto count=world.weaponShots();bf::JeepLiveInput release;release.altFire=true;step(release);
    bf::demand(world.weaponShots()==count+2,"Pilot's secondary trigger did not release two bombs");
    bf::JeepLiveInput seat;seat.seat=2;step(seat);step();
    bf::demand(world.drivenModel()==model&&world.occupiedControlNode()!=0,"Cannot select Zeppelin gunner");
    bf::JeepLiveInput fire;fire.fire=true;fire.soldier.mouseX=.1f;step(fire);
    bf::demand(world.weaponShots()>count+2,"Zeppelin gunner did not fire");
    capture(@"zeppelin-gunner");
    std::cout<<"PASS CE airship hover, pilot entry, "<<traveled<<" m flight, bomb release and gunner station\n";
}
