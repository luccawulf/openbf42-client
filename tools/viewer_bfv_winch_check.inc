// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_BFV_WINCH")){
    const auto* w=world.controlledWinch();
    bf::demand(w&&w->maximum==5.f&&!w->cargo,"Expected a stowed five-metre BFV pilot winch");
    size_t target=SIZE_MAX,hook=0;
    for(size_t i=0;i<world.modelCount();++i){
        const auto& vehicle=world.modelDefinition(i);
        if(vehicle.name!="sheridan"||world.modelDestroyed(i)||world.modelRemoved(i))continue;
        for(size_t n=0;n<vehicle.nodes.size();++n)if(vehicle.nodes[n].properties.count("hookwidth")){target=i;hook=n;break;}
        if(target!=SIZE_MAX)break;
    }
    bf::demand(target!=SIZE_MAX,"Ia Drang cargo tank is missing");
    auto& rotorRoot=flight.graph.nodes.front()->object;
    bf::JeepLiveInput lift;lift.aircraft.throttle=1;
    // Establish the running rotor before moving the fixture over the real tank.
    for(unsigned i=0;i<120;++i)step(lift);
    bf::JeepLiveInput lower=lift;lower.altFire=true;
    auto hookPosition=[&]{return bf::V3(world.modelWorld(target,hook).columns[3].xyz);};
    auto hover=[&]{
        const auto anchor=world.modelWorld(model,w->node).columns[3].xyz;
        const bf::V3 p=rotorRoot.worldPosition()+hookPosition()+bf::V3{0,5,0}-anchor;
        rotorRoot.setPhysicsPosition(p);flight.body.linear.position=p;flight.body.linear.velocity={};
    };
    // Isolate acquisition from pilot drift while feeding each normal 30 Hz input.
    for(unsigned i=0;i<150&&!w->cargo;++i){hover();step(lower);w=world.controlledWinch();
        bf::demand(w,"Lost pilot control during acquisition");}
    bf::demand(w->cargo&&w->cargo->model==target&&w->linkPoses({1,0,0}).size()==10,"Winch failed to pick up the live Sheridan");
    const auto loadedHeight=hookPosition().y;
    world.selectCamera(bf::VehicleCameraCommand::Chase);image(@"winch-attached");
    for(unsigned i=0;i<240&&hookPosition().y<loadedHeight+.6f;++i)step(lift);
    bf::demand(w->cargo&&hookPosition().y>loadedHeight+.5f,"Pilot collective did not lift the attached tank");
    const auto dropped=hookPosition().y;image(@"winch-carrying");
    const auto previousCamera=active->snapshotCamera;
    const auto middle=(hookPosition()+world.modelWorld(model,w->node).columns[3].xyz)*.5f;
    const auto side=world.modelWorld(model,0).columns[0].xyz;
    active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(middle+side*16.f+bf::V3{0,.75f,0},middle));
    image(@"winch-cable");active->snapshotCamera=previousCamera;
    step(lower);bf::demand(!w->cargo&&w->rehook>0,"Second alternate-fire press failed to release cargo");
    for(unsigned i=0;i<105;++i)step(lift);
    bf::demand(w->length==0&&w->joints.empty()&&!w->cargo,"Released cable failed to retract");
    image(@"winch-released");
    std::cout<<"PASS BFV hosted pilot winch: ten authored links, Sheridan acquired, lifted "
             <<dropped-loadedHeight<<" m, released and retracted"<<std::endl;
    return;
}
