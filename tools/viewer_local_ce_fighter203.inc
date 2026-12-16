// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_ce_hull_impacts.inc"
#include "viewer_ce_damage_effects231.inc"
if(std::getenv("OPENBF42_AUDIT_CE_FIGHTER203")||std::getenv("OPENBF42_AUDIT_CE_BOMBER204")){
    const bool bomber=std::getenv("OPENBF42_AUDIT_CE_BOMBER204")!=nullptr;
    auto& world=*active->jeepWorld;
    auto& soldier=*active->physicsPreview;
#include "viewer_ce_vehicle_audio_check.inc"
    auto advance=[&](const bf::JeepLiveInput& input){
        world.step(soldier,input);
        if(world.driving())world.cameraWorld(1.f/30);
        world.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();
        world.finishSoldierWeaponFrame(1.f/30);
    };
    size_t model=SIZE_MAX,entry=SIZE_MAX;
    float nearest=INFINITY;
    for(size_t i=0;i<world.modelCount();++i){
        const auto& rigs=active->vehicleModels.importedFighterParts;
        const auto it=rigs.find(bf::canonical(world.modelDefinition(i).name));
        if(it==rigs.end()||bomber!=!it->second.secondPropeller.empty())continue;
        auto& body=world.dynamics(i);
        const auto door=bf::vehicleEntryPoint(body.graph,0);
        if(!door||body.removed()||body.destroyed(0))continue;
        const auto distance=simd_distance_squared(soldier.state().object.worldPosition(),world.modelWorld(i,*door).columns[3].xyz);
        if(distance<nearest){model=i;entry=*door;nearest=distance;}
    }
    bf::demand(model!=SIZE_MAX,"No live CE fighter at an authored map spawn");
    auto& body=dynamic_cast<bf::PassiveVehiclePhysics&>(world.dynamics(model));
    const auto& def=world.modelDefinition(model);
    const auto& rig=active->vehicleModels.importedFighterParts.at(bf::canonical(def.name));
    const auto& names=rig.parts;
    const auto prop=def.find(names[0]),rudder=def.find(names[1]),aileron=def.find(names[2]);
    auto relative=[&](size_t n){return body.graph.nodes[n]->object.relative;};
    if(std::getenv("OPENBF42_AUDIT_CE_CARRIER231")){
        std::vector<std::pair<size_t,bf::M4>> parked;
        for(size_t i=0;i<world.modelCount();++i)
            if(active->vehicleModels.importedFighterParts.count(bf::canonical(world.modelDefinition(i).name))&&!world.dynamics(i).removed())
                parked.emplace_back(i,world.modelWorld(i,0));
        bf::demand(parked.size()==8,"Carrier War did not place all eight aircraft");
        for(unsigned t=0;t<110;++t)advance({});
        for(const auto& [index,original]:parked){
            const auto current=world.modelWorld(index,0);
            bf::demand(original.columns[1].y>.9f&&simd_equal(current,original),
                       "Unentered carrier aircraft lost its authored deck placement");
        }
        std::cout<<"PASS all eight fighters stayed upright on both decks for 110 hosted updates"<<std::endl;
    }
    soldier.relocateLiving(world.modelWorld(model,entry));
    bf::JeepLiveInput use;use.use=true;advance(use);
    bf::demand(soldier.seated()&&world.drivenModel()==model,"E failed to enter the source fighter");
    bf::demand(ceRecordingPitch(model,"vairstar.wav")>0,"Missing aircraft starter recording on entry");
    const auto start=world.modelWorld(model,0).columns[3].xyz;
    bf::demand(simd_distance(world.playerCamera(soldier).columns[3].xyz,start)<8,"Fighter camera lost its cockpit");
    if(std::getenv("OPENBF42_AUDIT_CE_COCKPIT204"))
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-ce-pilot-eye.png"] width:960 height:640];
    const auto propRest=relative(prop),rudderRest=relative(rudder),aileronRest=relative(aileron);
    bf::JeepLiveInput engine;
    engine.aircraft.throttle=1;
    const auto entered=body.importedAircraftSound();
    bf::demand(entered&&rig.ignitionTicks>2,"Fighter has no starting delay");
    while(body.importedAircraftSound()->tick+2<entered->tick+rig.ignitionTicks){
        advance(engine);
        bf::demand(std::abs(body.importedAircraftSound()->drive-.25f)<.025f,"Fighter missed the original quarter-throttle starter hold");
    }
    for(unsigned i=0;i<(bomber?390U:260U);++i)advance(engine);
    bf::demand(ceRecordingPitch(model,bomber?"vaireng2.wav":"vaireng.wav")>1,"Aircraft engine recording did not gain pitch under throttle");
    const auto atSpeed=world.modelWorld(model,0);
    const float rollDistance=simd_distance(start.xz,atSpeed.columns[3].xz);
    if(std::getenv("OPENBF42_AUDIT_CE_CARRIER231"))
        bf::demand(atSpeed.columns[3].y>=start.y-2.f&&atSpeed.columns[1].y>.5f,
                   "Piloted fighter fell through the carrier during its ground run");
    const auto sound=body.importedAircraftSound();
    bf::demand(sound&&sound->occupied&&sound->drive>.8f&&sound->tick>=260&&sound->fuel<1,
               "Fighter pilot did not advance the original engine and audio state");
    bf::demand(rollDistance>5&&simd_length(body.body.linear.velocity)>5,"Fighter did not accelerate from its map placement");
    float propChange=0, twinChange=0;
    const auto twin=bomber?def.find(rig.secondPropeller):prop;
    const auto twinStart=relative(twin);
    for(unsigned i=0;i<4;++i){
        advance(engine);
        twinChange=std::max(twinChange,simd_distance(relative(twin).columns[0].xyz,twinStart.columns[0].xyz));
        propChange=std::max(propChange,simd_distance(relative(prop).columns[0].xyz,propRest.columns[0].xyz));
    }
    bf::demand(propChange>.3f&&twinChange>.3f,"Fighter propeller geometry did not rotate under power");
    engine.aircraft.pitch=-.45f;
    for(unsigned i=0;i<(bomber?105U:80U);++i)advance(engine);
    if(std::getenv("OPENBF42_AUDIT_CE_COCKPIT204"))
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-ce-airborne-eye.png"] width:960 height:640];
    world.selectCamera(bf::VehicleCameraCommand::Chase);
    engine.aircraft.pitch=0;
    engine.aircraft.roll=.55f;
    engine.aircraft.yaw=.3f;
    for(unsigned i=0;i<10;++i)advance(engine);
    const auto airborne=world.modelWorld(model,0);
    const auto pos=airborne.columns[3].xyz;
    const auto land=active->terrain.landscape->at(pos.x,pos.z);
    const float height=land?pos.y-land->height:pos.y-active->terrain.waterLevel;
    bf::demand(world.drivenModel()==model&&soldier.seated()&&!soldier.dead()&&height>2.5f,
               "Fighter failed to take off from the source landscape");
    bf::demand(simd_distance(relative(rudder).columns[2].xyz,rudderRest.columns[2].xyz)>.1f&&
               simd_distance(relative(aileron).columns[2].xyz,aileronRest.columns[2].xyz)>.2f,
               "Fighter rudder or aileron missed the pilot controls");
    const auto camera=world.playerCamera(soldier);
    bf::demand(simd_distance(camera.columns[3].xyz,pos)>3,"Fighter chase camera stayed inside the cockpit");
#include "viewer_ce_armament_check.inc"
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-ce-fighter.png"] width:960 height:640];
    std::cout<<"PASS "<<map<<(bomber?" CE twin-engine bomber":" CE scout")<<" E enter, original engine and rotating propeller, "
             <<rollDistance<<" m ground run, "<<height<<" m above terrain, animated rudder and aileron, external view"<<std::endl;
}
