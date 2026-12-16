// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_HELICOPTER204")){
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
#include "viewer_ce_vehicle_audio_check.inc"
    auto step=[&](const bf::JeepLiveInput& in){
        world.step(soldier,in);
        if(world.driving())world.cameraWorld(1.f/30);
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    size_t index=SIZE_MAX,entry=SIZE_MAX;float distance=INFINITY;
    for(size_t i=0;i<world.modelCount();++i){
        if(!active->vehicleModels.importedHelicopters.count(world.modelDefinition(i).name))continue;
        auto& dynamics=world.dynamics(i);
        const auto door=bf::vehicleEntryPoint(dynamics.graph,0);
        if(!door||dynamics.removed()||dynamics.destroyed(0))continue;
        const auto d=simd_distance_squared(soldier.state().object.worldPosition(),world.modelWorld(i,*door).columns[3].xyz);
        if(d<distance){index=i;entry=*door;distance=d;}
    }
    bf::demand(index!=SIZE_MAX,"Missing living map-placed helicopter");
    const auto& def=world.modelDefinition(index);
    const auto& rig=active->vehicleModels.importedHelicopters.at(def.name);
    const auto& body=dynamic_cast<const bf::PassiveVehiclePhysics&>(world.dynamics(index));
    auto parkedRotors=[&]{
        std::array<bf::M4,3> result;
        for(size_t part=0;part<result.size();++part)
            result[part]=body.graph.nodes[def.find(rig.parts[part])]->object.relativeTransform();
        return result;
    };
    const auto parked=parkedRotors();
    for(unsigned n=0;n<90;++n)step({});
    const auto idle=parkedRotors();
    for(size_t i=0;i<idle.size();++i){
        bf::demand(simd_equal(parked[i],idle[i]),"Unoccupied helicopter animated a rotor before first pilot entry");
    }
    std::cout<<"PASS all three helicopter rotors parked for 90 hosted updates"<<std::endl;
    soldier.relocateLiving(world.modelWorld(index,entry));
    bf::JeepLiveInput use;use.use=true;step(use);
    bf::demand(soldier.seated()&&world.drivenModel()==index,"E failed to enter the helicopter");
    bf::demand(ceRecordingPitch(index,"vhelstar.wav")>0,"Missing helicopter starter audio");
    const auto entered=world.modelWorld(index,0);
    const auto firstPerson=world.playerCamera(soldier);
    const auto expectedEye=simd_mul(entered,simd::float4{0,1.4f,3.2f,1.f});
    bf::demand(simd_distance(expectedEye.xyz,firstPerson.columns[3].xyz)<.2f,"Helicopter camera missed the pilot eye");
    if(std::getenv("OPENBF42_AUDIT_CE_COCKPIT204"))
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-ce-pilot-eye.png"] width:960 height:640];
    if(std::getenv("OPENBF42_AUDIT_CE_EXITS210")){
        for(unsigned i=0;i<35;++i)step({});
        const auto center=world.modelWorld(index,0).columns[3].xyz;
        const auto pilotPose=body.eagleExitPose(0).value();
        const auto velocity=body.body.linear.velocity;
        step(use);
        const auto delta=soldier.state().object.worldPosition()-center;
        bf::demand(!soldier.seated()&&pilotPose.columns[3].y>=center.y+3.99f&&delta.y-velocity.y/30>3.7f,
                   "Pilot exit failed to clear the fuselage");
        for(unsigned i=0;i<35;++i)step({});
        soldier.relocateLiving(world.modelWorld(index,entry));step(use);
        bf::demand(world.drivenModel()==index&&world.seatNumber()==1,"Could not re-enter helicopter as pilot");
    }
    bf::JeepLiveInput fly;fly.aircraft.throttle=1;
    for(unsigned i=0;i<230;++i)step(fly);
    const auto airborne=world.modelWorld(index,0).columns[3].xyz;
    const float climb=airborne.y-entered.columns[3].y;
    bf::demand(climb>3&&body.importedHelicopterSound()->drive>.4f&&ceRecordingPitch(index,"vheleng.wav")>1,
               "Helicopter did not take off with its running engine");
    if(std::getenv("OPENBF42_AUDIT_CE_COCKPIT204"))
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-ce-airborne-eye.png"] width:960 height:640];
    std::array<bf::M4,3> before;
    for(size_t i=0;i<before.size();++i)before[i]=body.graph.nodes[def.find(rig.parts[i])]->object.relative;
    step(fly);
    for(size_t i=0;i<before.size();++i){
        const auto& now=body.graph.nodes[def.find(rig.parts[i])]->object.relative;
        bf::demand(simd_distance(now.columns[2].xyz,before[i].columns[2].xyz)>.03f,"Stopped helicopter rotor");
    }
    fly.aircraft.throttle=0;fly.aircraft.pitch=.6f;fly.aircraft.yaw=.2f;
    for(unsigned i=0;i<90;++i)step(fly);
    const auto position=world.modelWorld(index,0).columns[3].xyz;
    bf::demand(simd_distance(airborne.xz,position.xz)>1&&soldier.seated()&&!soldier.dead(),
               "Helicopter pilot could not transition to forward flight");
    world.selectCamera(bf::VehicleCameraCommand::Chase);
    // External camera distance is filtered using 1-exp(-2*dt).
    for(unsigned i=0;i<20;++i)step({});
    bf::demand(!world.firstPersonVehicleCamera()&&
               simd_distance(world.playerCamera(soldier).columns[3].xyz,world.modelWorld(index,0).columns[3].xyz)>3,
               "Helicopter chase camera");
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-ce-helicopter.png"] width:960 height:640];
    const auto* kit=world.soldierInventory();
    bf::demand(kit&&kit->shells()>=2,"Missing map-authored shells for helicopter rockets");
    const unsigned shells=kit->shells();
    struct Launch {std::string name;bf::V3 offset;};
    std::vector<Launch> launches;
    auto& observed=world.weaponProjectiles().aiFired;
    auto old=observed;
    struct Restore {decltype(observed)& field;decltype(old) saved;~Restore(){field=saved;}} restore{observed,old};
    observed=[&](const auto& shot){
        if(old)old(shot);
        if(!shot.definition->eagleWeapon)return;
        launches.push_back({shot.definition->name,simd_mul(simd_inverse(world.modelWorld(index,0)),
                            shot.object->worldTransform().columns[3]).xyz});
    };
    bf::JeepLiveInput fire;fire.fire=true;step(fire);
    for(unsigned i=0;i<25;++i){
        step({});
        if(i==5&&std::getenv("OPENBF42_AUDIT_CE_EXITS210")){
            active->spawnMenu.close();[active updateSpawnMenu:0];
            [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-rocket-smoke.png"] width:960 height:640];
        }
    }
    step(fire);
    bf::demand(launches.size()==2&&launches[0].name==def.name+"rocket"&&kit->shells()==shells-2&&
               simd_distance(launches[0].offset,bf::V3{1,0,2})<.01f&&
               simd_distance(launches[1].offset,bf::V3{-1,0,2})<.01f,"Helicopter pilot rocket launch sequence");
    bf::JeepLiveInput rear;rear.seat=2;step(rear);
    if(world.drivenModel()!=index||world.seatNumber()!=2){
        const auto* health=body.armorFor(0);
        throw std::runtime_error("Helicopter gunner switch after pilot rockets: current seat="+
            std::to_string(world.seatNumber().value_or(0))+" pilot dead="+std::to_string(soldier.dead())+
            " fuselage hp="+std::to_string(health?health->hitpoints:-1));
    }
    world.selectCamera(bf::VehicleCameraCommand::Cockpit);
    const auto ring=def.find(def.name+"gunnerturret"),holder=def.find(def.name+"gunnerholder");
    const auto initialRing=body.graph.nodes[ring]->object.relative.columns[2].xyz;
    const auto initialHolder=body.graph.nodes[holder]->object.relative.columns[2].xyz;
#include "viewer_ce_gunner_mouse.inc"
    step(fire);
    bf::demand(simd_distance(body.graph.nodes[ring]->object.relative.columns[2].xyz,initialRing)>.04f&&
               simd_distance(body.graph.nodes[holder]->object.relative.columns[2].xyz,initialHolder)>.01f,
               "Helicopter rear gun failed to follow mounted mouse controls");
    bf::demand(launches.size()==3&&launches[2].name==def.name+"gunnerround"&&kit->shells()==shells-2,
               "Helicopter gunner failed to fire its independent weapon");
    if(std::getenv("OPENBF42_AUDIT_CE_EXITS210")){
        // Inspect still-live puffs from the previous two actual rocket launches.
        std::vector<bf::ParticleSprite> sprites;
        auto smokeCamera=world.modelWorld(index,0);
        smokeCamera.columns[3].xyz-=smokeCamera.columns[2].xyz*80;
        world.appendImportedBlastSprites(sprites,smokeCamera);
        const auto smoke=std::count_if(sprites.begin(),sprites.end(),[](const auto& s){return s.texture=="cetrail_smoke"&&!s.additive;});
        bf::demand(smoke>1,"Live rockets produced no alpha-blended CE smoke trail");
        for(unsigned i=0;i<35;++i)step({});
        const auto station=world.occupiedControlNode().value();
        auto gunner=world.modelWorld(index,station).columns[3].xyz;
        const auto exitPose=body.eagleExitPose(station).value();
        const auto inheritedY=body.body.linear.velocity.y;
        step(use);
        const auto dy=soldier.state().object.worldPosition().y-gunner.y;
        bf::demand(!soldier.seated()&&std::abs(exitPose.columns[3].y-gunner.y-4)<.001f&&
                   std::abs(dy-inheritedY/30-4)<.2f,"Gunner dismount missed its source height or inherited velocity");
        std::cout<<"PASS CE helicopter pilot and gunner exited 4 m above their respective stations; moving gunner inherited "
                 <<inheritedY<<" m/s vertically. Rocket smoke yielded "<<smoke<<" visible puffs"<<std::endl;
    }
    std::cout<<"PASS "<<map<<" helicopter entry, pilot eye, original starter and engine loop, "
             <<climb<<" m vertical takeoff, three animated rotors, forward flight, chase view, two pilot rockets and gunner fire"<<std::endl;
}
