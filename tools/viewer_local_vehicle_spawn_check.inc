// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise a vehicle pad through the hosted deployment and normal player inputs.
if(const auto* vehicle=std::getenv("OPENBF42_AUDIT_WALK_TO_VEHICLE")){
    auto& world=*active->jeepWorld;
    auto& soldier=*active->physicsPreview;
    auto step=[&](bf::JeepLiveInput input={}){
        world.step(soldier,input);[active updateSpawnMenu:1.f/30];[active finishMenuFrame];
        world.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        bf::demand(world.playerState().alive,"The player died on the way to the vehicle pad");
    };
    for(unsigned i=0;i<30;++i)step();
    const auto spawn=soldier.state().object.worldPosition();
    size_t vehicleIndex=world.modelCount(),entryNode=0;
    float nearest=INFINITY;
    for(size_t i=0;i<world.modelCount();++i){
        if(world.modelDefinition(i).name!=bf::canonical(vehicle))continue;
        auto& graph=world.dynamics(i).graph;
        const auto entry=bf::vehicleEntryPoint(graph,0);
        if(!entry)continue;
        const auto distance=simd_distance(spawn,graph.nodes[*entry]->object.worldPosition());
        if(distance<nearest){nearest=distance;vehicleIndex=i;entryNode=*entry;}
    }
    bf::demand(nearest<30.f,"Spawn is too far from the requested vehicle");
    auto& graph=world.dynamics(vehicleIndex).graph;
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-spawn.png"] width:960 height:640];
    for(int i=0;i<420&&!world.driving();++i){
        const auto& pose=soldier.state().object.worldTransform();
        auto target=graph.nodes[entryNode]->object.worldPosition();
        // If the body blocks a straight approach to the door, walk around
        // that side of the vehicle before approaching the entry point again.
        if(i>=120&&i%120<40){
            const float side=(i/120)%2?1.f:-1.f;
            target+=side*2.5f*world.modelWorld(vehicleIndex,0).columns[0].xyz;
        }
        auto direction=target-pose.columns[3].xyz;
        direction.y=0;
        if(simd_length(direction)>.01f)direction=simd_normalize(direction);
        bf::JeepLiveInput input;
        auto key=[](float value){return value>.25f?1.f:value<-.25f?-1.f:0.f;};
        input.soldier.forward=key(simd_dot(direction,pose.columns[2].xyz));
        input.soldier.strafe=key(simd_dot(direction,pose.columns[0].xyz));
        input.use=(i%4)==0;
        step(input);
    }
    std::cout<<"Spawn vehicle "<<vehicle<<" initial distance="<<nearest<<" final distance="
        <<simd_distance(soldier.state().object.worldPosition(),graph.nodes[entryNode]->object.worldPosition())<<std::endl;
    if(world.drivenModel()==vehicleIndex&&world.occupiedControlNode()!=0){
        bf::JeepLiveInput selectDriver;selectDriver.seat=1;step(selectDriver);
    }
    bf::demand(world.driving()&&world.drivenModel()==vehicleIndex&&world.occupiedControlNode()==0,
        "Could not walk to and enter the requested driver's seat");
    const auto start=world.modelWorld(vehicleIndex,0);
    const auto before=start.columns[3].xyz;
    bf::JeepLiveInput drive;drive.soldier.forward=1;drive.landSea.throttle=1;drive.aircraft.throttle=1;
    float travel=0;
    for(int i=0;i<240&&(i<90||travel<=.25f);++i){
        step(drive);
        travel=simd_distance(world.modelWorld(vehicleIndex,0).columns[3].xyz,before);
    }
    bf::demand(world.driving()&&travel>.25f,"Vehicle failed to move under driver control");
    if(std::getenv("OPENBF42_AUDIT_TAKEOFF")){
        bf::demand(world.piloting(),"Takeoff check requires the pilot's seat");
        bool airborne=false;
        for(unsigned i=0;i<600&&!airborne;++i){
            const auto current=world.modelWorld(vehicleIndex,0);
            const auto heading=start.columns[2].xyz,facing=current.columns[2].xyz;
            const auto& body=world.dynamics(vehicleIndex).body;
            drive.aircraft.yaw=std::clamp(2*std::atan2(heading.x*facing.z-heading.z*facing.x,
                heading.x*facing.x+heading.z*facing.z)-5*body.angular.velocity.y,-1.f,1.f);
            if(i%30==0&&std::getenv("OPENBF42_AUDIT_FLIGHT_TRACE")){
                const auto p=current.columns[3].xyz;
                std::cout<<"Takeoff tick "<<i<<" xyzh="<<p.x<<","<<p.y<<","<<p.z<<","
                    <<active->terrain.heightAt(p.x,p.z)<<" speed="<<simd_length(body.linear.velocity)
                    <<" heading="<<facing.x<<","<<facing.y<<","<<facing.z<<std::endl;
            }
            drive.aircraft.pitch=i>=35?-.8f:0;
            step(drive);
            const auto position=world.modelWorld(vehicleIndex,0).columns[3].xyz;
            airborne=position.y-before.y>8&&position.y-active->terrain.heightAt(position.x,position.z)>8;
        }
        bf::demand(airborne,"Spitfire did not leave the terrain from its authored test pad");
        std::cout<<"PASS Spitfire takeoff on "<<active->terrain.name<<std::endl;
    }
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-driving.png"] width:960 height:640];
    std::cout<<"PASS walked from spawn, entered "<<vehicle<<" and moved "<<travel<<" m on "<<active->terrain.name<<std::endl;
    return;
}
