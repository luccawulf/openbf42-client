// SPDX-License-Identifier: GPL-3.0-or-later
if(const char* scenario=std::getenv("OPENBF42_AUDIT_CE_IMPACTS")){
    auto& world=*active->jeepWorld;
    auto& soldier=*active->physicsPreview;
    const bool naval=std::string(scenario)=="naval";
    size_t model=SIZE_MAX;
    for(size_t i=0;i<world.modelCount();++i){
        const auto key=bf::canonical(world.modelDefinition(i).name);
        const auto boat=active->vehicleModels.importedWheelSettings.find(key);
        const bool sourceBoat=boat!=active->vehicleModels.importedWheelSettings.end()&&boat->second.boat;
        if((naval?sourceBoat:active->vehicleModels.importedFighterParts.count(key)>0)&&
            !world.dynamics(i).destroyed(0)&&!world.dynamics(i).removed()){model=i;break;}
    }
    bf::demand(model!=SIZE_MAX,"No spawned CE hull for the requested crash check");
    auto& body=world.dynamics(model);
    auto* hull=body.armorFor(0);
    bf::demand(hull&&hull->hitpoints>20,"Missing live vehicle hull armor");
    const float start=hull->hitpoints;
    const auto originalVelocity=body.body.linear.velocity;
    bf::ObjectContact contact{};
    contact.normal={1,0,0};contact.worldPoint=world.modelWorld(model,0).columns[3].xyz;
    bf::CollisionDamageSource peer;
    body.body.linear.velocity={naval?200.f:13.f,0,0};
    peer.speed=body.body.linear.velocity;
    body.collision(0,contact,1,nullptr,peer);
    bf::demand(hull->hitpoints==start,"Co-moving CE hulls received crash damage");
    peer.speed=bf::V3{};
    body.collision(0,contact,2,nullptr,peer);
    const float afterFirst=hull->hitpoints;
    bf::demand(start-afterFirst==(naval?0.f:6.f),"CE hull impact had the wrong integer damage");
    body.collision(0,contact,2,nullptr,peer);
    bf::demand(hull->hitpoints==afterFirst,"Multiple vertices applied one impact more than once");
    body.body.linear.velocity=originalVelocity;
    if(!naval){
        bf::VehicleDynamics* second=nullptr;
        for(size_t i=0;i<world.modelCount();++i)
            if(i!=model&&active->vehicleModels.importedFighterParts.count(bf::canonical(world.modelDefinition(i).name))&&
               world.dynamics(i).parameters.mass==body.parameters.mass){second=&world.dynamics(i);break;}
        bf::demand(second&&second->parameters.mass==body.parameters.mass,"Need a second equal-mass scout");
        peer.vehicle=second;
        body.body.linear.velocity=second->body.linear.velocity+bf::V3{24,0,0};
        body.collision(0,contact,3,nullptr,peer,true);
        bf::demand(afterFirst-hull->hitpoints==5,"Solid pair lost its root-mass split");
        body.body.linear.velocity=originalVelocity;
        const float parkedHealth=hull->hitpoints;
        auto tick=[&](){
            world.step(soldier,{});
            world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        };
        for(int t=0;t<20;++t)tick();
        bf::demand(hull->hitpoints==parkedHealth,"Parked CE aircraft damaged itself on the runway");
        // Both aircraft must have had a pilot before moving them into the
        // collision course. Untouched placed aircraft remain at their marker.
        for(auto* plane:{second,&body}){
            auto door=bf::vehicleEntryPoint(plane->graph,0);
            bf::demand(door.has_value(),"Missing scout entry for flight impact");
            soldier.relocateLiving(plane->graph.nodes[*door]->object.worldTransform());
            bf::JeepLiveInput enter;enter.use=true;world.step(soldier,enter);
            bf::demand(world.driving()&& &world.dynamics(*world.drivenModel())==plane,"Failed to activate scout before flight impact");
            for(unsigned frame=0;frame<35;++frame)tick();
            if(plane==&body)break; // Keep the local pilot in control through both impacts.
            world.step(soldier,enter);
            for(unsigned frame=0;frame<35;++frame)tick();
            bf::demand(!world.driving(),"Scout pilot failed to leave");
        }
        auto pos=world.modelWorld(model,0).columns[3].xyz;
        const auto land=active->terrain.landscape->at(pos.x,pos.z);
        bf::demand(bool(land),"CE aircraft crash check needs the authored runway");
        const auto secondPosition=second->graph.nodes.front()->object.worldPosition();
        const auto secondVelocity=second->body.linear.velocity;
        auto place=[](bf::VehicleDynamics& vehicle,bf::V3 p,bf::V3 velocity){
            vehicle.graph.nodes.front()->object.setPhysicsPosition(p);
            vehicle.body.linear.position=p;vehicle.body.linear.velocity=velocity;
        };
        const auto contactsBefore=world.vehiclePairContacts();
        const auto theirBefore=second->armorFor(0)->hitpoints;
        const bf::V3 middle={pos.x,land->height+100,pos.z};
        place(body,middle-bf::V3{7,0,0},bf::V3{15,0,0});
        place(*second,middle+bf::V3{7,0,0},bf::V3{-15,0,0});
        float closest=100;
        for(int t=0;t<25;++t){
            tick();
            closest=std::min(closest,simd_distance(body.graph.nodes.front()->object.worldPosition(),second->graph.nodes.front()->object.worldPosition()));
            if(hull->hitpoints<parkedHealth||second->armorFor(0)->hitpoints<theirBefore)break;
        }
        std::cout<<"CE actual pair contacts "<<world.vehiclePairContacts()-contactsBefore<<" closest="<<closest
                 <<" hp deltas "<<parkedHealth-hull->hitpoints<<'/'<<theirBefore-second->armorFor(0)->hitpoints<<std::endl;
        bf::demand(hull->hitpoints<parkedHealth||second->armorFor(0)->hitpoints<theirBefore,"Actual colliding fuselages did not damage the hulls");
        bf::demand(world.driving()&&hull->hitpoints<parkedHealth&&hull->hitpoints>0,
                   "Occupied CE hull did not lose health during a moderate pair collision");
        place(*second,secondPosition,secondVelocity);
        pos.y=land->height+5;
        body.graph.nodes.front()->object.setPhysicsPosition(pos);
        body.body.linear.position=pos;
        body.body.linear.velocity={0,-32,0};
        for(int t=0;t<20&&!body.destroyed(0);++t)tick();
        bf::demand(body.destroyed(0),"The CE aircraft survived a high-speed runway impact");
    }
    std::cout<<"PASS "<<map<<" "<<world.modelDefinition(model).name<<": co-moving hulls, "
             <<(start-afterFirst)<<" points for solid contact, repeated faces, "
             <<(naval?"source boat immunity":"parked hull and fatal high-speed terrain contact")<<std::endl;
}
if(std::getenv("OPENBF42_AUDIT_CE_ROAD_PAIR")){
    auto& world=*active->jeepWorld;
    auto& soldier=*active->physicsPreview;
    std::vector<size_t> cars;
    for(size_t i=0;i<world.modelCount();++i)
        if(world.modelDefinition(i).name=="cearmouredcar"&&!world.dynamics(i).destroyed()&&!world.modelRemoved(i))cars.push_back(i);
    bf::demand(cars.size()>=2,"Need two road vehicles from the map");
    auto tick=[&](bf::JeepLiveInput input={}){
        world.step(soldier,input);world.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    auto& a=world.dynamics(cars[0]);auto& b=world.dynamics(cars[1]);
    const auto door=bf::vehicleEntryPoint(a.graph,0);
    bf::demand(door.has_value(),"Road car has no driver's door");
    soldier.relocateLiving(world.modelWorld(cars[0],*door));
    bf::JeepLiveInput enter;enter.use=true;tick(enter);
    bf::demand(world.drivenModel()==cars[0],"Road impact driver did not board");
    for(unsigned i=0;i<35;++i)tick();
    const auto pa=world.modelWorld(cars[0],0),pb=world.modelWorld(cars[1],0);
    bf::V3 forward=pa.columns[2].xyz;forward.y=0;forward=simd_normalize(forward);
    auto& terrain=active->terrain;
    auto origin=pa.columns[3].xyz;
    const auto clearance=pb.columns[3].y-terrain.heightAt(pb.columns[3].x,pb.columns[3].z);
    auto p=origin+forward*12;p.y=terrain.heightAt(p.x,p.z)+clearance;
    b.graph.nodes[0]->object.setPhysicsPosition(p);b.body.linear.position=p;
    a.body.linear.velocity=forward*17;b.body.linear.velocity=-forward*17;
    const auto left=a.armorFor(0)->hitpoints,right=b.armorFor(0)->hitpoints;
    const auto before=world.vehiclePairContacts();
    for(unsigned i=0;i<22&&world.driving();++i){
        tick();
        if(left>a.armorFor(0)->hitpoints&&right>b.armorFor(0)->hitpoints)break;
    }
    std::cout<<"CE road impact: "<<left<<" -> "<<a.armorFor(0)->hitpoints<<", "<<right<<" -> "<<b.armorFor(0)->hitpoints
             <<", "<<world.vehiclePairContacts()-before<<" pair contacts"<<std::endl;
    bf::demand(world.vehiclePairContacts()>before&&left>a.armorFor(0)->hitpoints&&right>b.armorFor(0)->hitpoints,
               "Colliding armoured cars did not both take damage");
}
