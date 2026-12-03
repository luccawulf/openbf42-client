// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_AA210")){
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
    size_t count=0,index=0;
    float near=INFINITY;
    for(size_t i=0;i<world.modelCount();++i){
        if(world.modelDefinition(i).name!="ceantiaircraft")continue;
        ++count;
        const float d=simd_distance_squared(soldier.state().object.worldPosition(),world.modelWorld(i,0).columns[3].xyz);
        if(d<near){index=i;near=d;}
    }
    bf::demand(count>0,"Missing map-placed CE anti-aircraft guns");
    auto step=[&](bf::JeepLiveInput input){
        world.step(soldier,input);world.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    for(unsigned i=0;i<32;++i)step({});
    auto& body=world.dynamics(index);
    const auto entry=bf::vehicleEntryPoint(body.graph,0).value();
    soldier.relocateLiving(world.modelWorld(index,entry));
    bf::JeepLiveInput use;use.use=true;step(use);
    bf::demand(world.drivenModel()==index&&soldier.seated(),"E did not enter the mounted AA gun");
    const auto& model=world.modelDefinition(index);
    const auto holder=model.find(model.name+"holder"),left=model.find(model.name+"barrell"),right=model.find(model.name+"barrelr");
    const auto before=world.modelWorld(index,holder);
    bf::JeepLiveInput aim;aim.soldier.mouseY=-.12f;aim.soldier.mouseX=.15f;
    for(unsigned i=0;i<6;++i)step(aim);
    const auto after=world.modelWorld(index,holder);
    bf::demand(simd_distance(before.columns[2].xyz,after.columns[2].xyz)>.1f,"AA barrel did not track input");
    std::vector<bf::V3> origins;
    auto& observed=world.weaponProjectiles().aiFired;
    auto saved=observed;
    struct Restore {decltype(observed)& field;decltype(saved) old;~Restore(){field=old;}} restore{observed,saved};
    observed=[&](const auto& shot){
        if(saved)saved(shot);
        if(shot.definition->name==model.name+"round")
            origins.push_back(simd_mul(simd_inverse(world.modelWorld(index,holder)),shot.object->worldTransform().columns[3]).xyz);
    };
    bf::JeepLiveInput fire;fire.fire=true;step(fire);
    bf::demand(body.graph.nodes[left]->object.relative.columns[3].z<body.graph.nodes[right]->object.relative.columns[3].z,"AA left recoil missing");
    for(unsigned i=0;i<10;++i)step({});
    step(fire);
    bf::demand(origins.size()==2&&origins[0].x<0&&origins[1].x>0&&std::abs(origins[0].z-7.8f)<.01f,"AA alternating launch offsets");
    world.selectCamera(bf::VehicleCameraCommand::Chase);
    for(unsigned i=0;i<25;++i)step({});
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-ce-aa.png"] width:960 height:640];
    step(use);
    bf::demand(!soldier.seated()&&simd_distance(soldier.state().object.worldPosition(),world.modelWorld(index,0).columns[3].xyz)>1,"AA exit retained soldier inside the tripod");
    std::cout<<"PASS "<<map<<" has "<<count<<" AA guns. Entered, aimed, fired from alternate recoiling barrels and exited."<<std::endl;
}
if(std::getenv("OPENBF42_AUDIT_FRAME_MONITOR")){
    active->spawnMenu.close();[active updateSpawnMenu:0];
    // Metal only supplies presentation timestamps for visible drawables.
    [self.window orderFront:nil];
    auto event=[&](NSEventType type,BOOL repeat){
        return [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
            windowNumber:self.window.windowNumber context:nil characters:@"f" charactersIgnoringModifiers:@"f" isARepeat:repeat keyCode:3];
    };
    [self keyDown:event(NSEventTypeKeyDown,NO)];
    [self keyDown:event(NSEventTypeKeyDown,YES)];
    [self keyUp:event(NSEventTypeKeyUp,NO)];
    bf::demand(bool(active->frameMonitor),"F failed to open the gameplay frame monitor");
    const auto until=[NSDate dateWithTimeIntervalSinceNow:8];
    while(active->frameMonitor->sample().count<bf::FrameMonitor::capacity&&until.timeIntervalSinceNow>0){
        [self draw];
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.016]];
    }
    auto sample=active->frameMonitor->sample();
    if(sample.count<2||sample.gpu<=0||sample.fps<=0||sample.p95<=0)
        throw std::runtime_error("Frame monitor received "+std::to_string(sample.count)+" frame intervals and "+std::to_string(sample.gpu)+" ms GPU in visible audit");
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-performance.png"] width:1280 height:800];
    [self keyDown:event(NSEventTypeKeyDown,NO)];[self keyUp:event(NSEventTypeKeyUp,NO)];
    bf::demand(!active->frameMonitor,"F failed to close the performance graph");
    std::cout<<"PASS F toggled monitor, "<<sample.count<<(sample.displayed?" displayed":" submitted")<<" frames, "<<sample.fps<<" FPS, P95 "<<sample.p95<<" ms, GPU "<<sample.gpu<<" ms"<<std::endl;
}
