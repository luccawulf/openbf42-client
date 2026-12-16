// SPDX-License-Identifier: GPL-3.0-or-later
if(const auto* requested=std::getenv("OPENBF42_AUDIT_CE_TRUCK202")){
    const std::string target=std::string(requested)=="1"?"cetruck":bf::canonical(requested);
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
#include "viewer_ce_vehicle_audio_check.inc"
    auto advance=[&](bf::JeepLiveInput in={}){
        world.step(soldier,in);
        if(world.driving())world.cameraWorld(1.f/30);
        world.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    size_t model=SIZE_MAX,entry=SIZE_MAX;float nearest=INFINITY;
    for(size_t i=0;i<world.modelCount();++i){
        auto& body=world.dynamics(i);
        if(world.modelDefinition(i).name!=target)continue;
        if(!body.handlesOwnTerrainContacts||body.removed()||body.destroyed(0))continue;
        const auto found=bf::vehicleEntryPoint(body.graph,0);
        if(!found)continue;
        const auto distance=simd_distance_squared(soldier.state().object.worldPosition(),world.modelWorld(i,*found).columns[3].xyz);
        if(distance<nearest){model=i;entry=*found;nearest=distance;}
    }
    bf::demand(model!=SIZE_MAX,"No live CE truck with an entry");
    const auto& wheels=active->vehicleModels.importedTruckWheels.at(world.modelDefinition(model).name);
    const float initialHullHealth=world.dynamics(model).armorFor(0)->hitpoints;
    soldier.relocateLiving(world.modelWorld(model,entry));
    bf::JeepLiveInput use;use.use=true;advance(use);
    bf::demand(world.drivenModel()==model&&soldier.seated(),"E failed to enter the CE truck driver position");
    const auto& controller=active->vehicleModels.importedWheelSettings.at(target);
    std::array<std::string,3> recordings={"vcastart.wav","vcareng.wav","vcaengof.wav"};
    if(controller.tracks)recordings=target=="ceflametank"?std::array<std::string,3>{"vtanstar.wav","vtafeng.wav","vtafstop.wav"}:
                                                        std::array<std::string,3>{"vtanstar.wav","vtaneng.wav","vtanstop.wav"};
    if(target=="cemotorcycle")recordings={"vmcstart.wav","vmceng.wav","vmcengof.wav"};
    if(target=="cewoodboat")recordings={"vsmstart.wav","vsmeng.wav","vsmstop.wav"};
    if(target=="cetorpedoboat")recordings={"vtorstar.wav","vtoreng.wav","vtorstop.wav"};
    if(target=="cebattleship")recordings={"","vcrueng.wav",""};
    if(!recordings[0].empty())bf::demand(ceRecordingPitch(model,recordings[0])>0,"Missing source starter recording");
    const auto start=world.modelWorld(model,0).columns[3].xyz;
    const auto inside=world.playerCamera(soldier);
    bf::demand(simd_distance(inside.columns[3].xyz,start)<(target=="cebattleship"?30:15),"Truck driver camera did not follow the cab");
    if(std::getenv("OPENBF42_AUDIT_CE_COCKPIT204"))
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-ce-driver-eye.png"] width:960 height:640];
    std::vector<bf::M4> wheelStart(wheels.size());
    for(size_t i=0;i<wheels.size();++i)wheelStart[i]=world.modelWorld(model,world.modelDefinition(model).find(wheels[i]));
    bf::JeepLiveInput drive;drive.soldier.forward=1;
    for(unsigned i=0;i<108;++i)advance(drive);
    const auto& engine=recordings[1];
    bf::demand(ceRecordingPitch(model,engine)>0,"Driven vehicle engine recording did not start");
    const auto end=world.modelWorld(model,0).columns[3].xyz;
    const auto distance=simd_distance(start.xz,end.xz);
    bf::demand(world.drivenModel()==model&&distance>.5f&&std::isfinite(simd_length(end)),"CE truck did not move under normal driver input");
    for(size_t i=0;i<wheels.size();++i){
        const auto pose=world.modelWorld(model,world.modelDefinition(model).find(wheels[i]));
        bf::demand(simd_distance(pose.columns[3].xyz,end)<(target=="cebattleship"?35:12)&&simd_distance(pose.columns[3].xyz,wheelStart[i].columns[3].xyz)>.25f,
                   "Truck wheel failed to follow its chassis");
    }
    world.selectCamera(bf::VehicleCameraCommand::Chase);
    for(unsigned i=0;i<60;++i)advance();
    const auto cab=world.modelWorld(model,0).columns[3].xyz;
    const auto outside=world.playerCamera(soldier);
    if(std::getenv("OPENBF42_AUDIT_CE_ROAD231")){
        const auto& graph=world.dynamics(model).graph;
        if(controller.tracks){
            const auto& left=*graph.nodes[graph.model.find(wheels[0])];
            const auto& right=*graph.nodes[graph.model.find(wheels[1])];
            bf::demand(controller.tracks->textureDirection!=0,"No authored track animation binding");
            const float from=left.trackTextureV;bool scrolled=false,differential=false,surface=false;
            for(const auto& batch:active->vehicleBatches.at(graph.model.nodes[graph.model.find(wheels[0])].mesh))
                surface|=batch.trackBelt&&batch.directionalLighting;
            for(unsigned t=0;t<24;++t){
                bf::JeepLiveInput turn;turn.soldier.strafe=1;advance(turn);
                scrolled|=left.trackTextureV!=from;
                differential|=std::abs(left.trackTextureV-right.trackTextureV)>.05f;
            }
            if(!(surface&&scrolled&&differential))throw std::runtime_error("CE belt material "+std::to_string(surface)+
                ", moved "+std::to_string(scrolled)+", differential "+std::to_string(differential)+", V="+
                std::to_string(left.trackTextureV)+"/"+std::to_string(right.trackTextureV));
            std::cout<<"PASS both rendered track belts scroll independently, V="<<left.trackTextureV<<"/"<<right.trackTextureV<<std::endl;
        }
        if(!controller.steeringNode.empty()){
            const auto& bars=graph.nodes[graph.model.find(controller.steeringNode)]->object;
            bf::JeepLiveInput turn;turn.soldier.strafe=1;
            for(unsigned t=0;t<60;++t)advance(turn);
            const auto right=bars.relative.columns[0];
            turn.soldier.strafe=-1;
            for(unsigned t=0;t<100;++t)advance(turn);
            bf::demand(std::abs(bars.relative.columns[0].z-right.z)>.6f,"Motorcycle handlebar did not reach both steering poses");
            std::cout<<"PASS motorcycle handlebar follows the installed MC.ANM"<<std::endl;
        }
    }
    float ground=active->terrain.facetedCollisionSurfaceAt(cab.x,cab.z).height;
    if(controller.boat&&active->terrain.finiteWater)
        ground=active->terrain.finiteWater->height(cab.x,cab.z).value_or(ground);
    if(controller.boat&&std::getenv("OPENBF42_AUDIT_CE_WATER_BOAT")){
        auto& mobile=dynamic_cast<bf::PassiveVehiclePhysics&>(world.dynamics(model));
        const auto surface=active->terrain.finiteWater->height(cab.x,cab.z);
        bf::demand(mobile.eagleWaterDamageDepth==0&&surface&&!mobile.sankInEagleWater()&&
                   mobile.armorFor(0)->hitpoints==initialHullHealth,"Driving a floating CE boat damaged its hull");
        std::cout<<"PASS powered boat retained "<<initialHullHealth<<" hull health at "<<cab.y-*surface
                 <<" m above local water after 168 updates"<<std::endl;
    }
    bf::demand(std::abs(cab.y-ground)<5,"Truck left the surface during the drive");
    bf::demand(simd_dot(outside.columns[2].xyz,simd_normalize(cab-outside.columns[3].xyz))>.7f,
               "Chase camera is looking away from the truck");
    if(target=="ceflametank"&&std::getenv("OPENBF42_AUDIT_CE_FLAME")){
        const auto* kit=world.soldierInventory();
        bf::demand(kit&&kit->shells()>0,"Flame tank test needs the driver's shared shell store");
        unsigned hitPoints=0;bf::M4 camera=world.modelWorld(model,0);
        auto& observer=world.weaponProjectiles().aiFired;
        auto previous=observer;
        struct RestoreObserver{decltype(observer)& slot;decltype(previous) callback;~RestoreObserver(){slot=callback;}} restore{observer,previous};
        observer=[&](const auto& shot){
            if(previous)previous(shot);
            if(!shot.definition->eagleWeapon||shot.definition->eagleWeapon->kind!=bf::EagleMountKind::Flame)return;
            bf::demand(shot.definition->invisible,"The invisible CE fire collision point acquired a visible model");
            ++hitPoints;camera=shot.object->worldTransform();camera.columns[3].xyz-=camera.columns[2].xyz*4;
        };
        bf::JeepLiveInput fire;fire.fire=true;
        const auto shells=kit->shells();
        for(unsigned i=0;i<10;++i)advance(fire);
        std::vector<bf::ParticleSprite> sprites;world.appendImportedBlastSprites(sprites,camera);
        bf::demand(hitPoints>0&&hitPoints<10&&shells==kit->shells()&&
            std::any_of(sprites.begin(),sprites.end(),[](const auto& p){return p.texture=="ceblast_smoke";}),
            "Flame tank failed to produce its independent fire points and visible particles");
        std::cout<<"PASS flame tank emitted "<<hitPoints<<" hidden hit points and "<<sprites.size()<<" sprites"<<std::endl;
    }
#include "viewer_ce_armament_check.inc"
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-ce-truck.png"] width:960 height:640];
    advance(use);
    bf::demand(!world.driving()&&!soldier.seated()&&!soldier.dead(),"E failed to exit the CE truck");
    bf::demand((recordings[2].empty()||ceRecordingPitch(model,recordings[2])>0)&&ceRecordingPitch(model,engine)==0,
               "Exiting did not stop the original engine and play shutdown");
    std::cout<<"PASS "<<map<<" "<<target<<" E enter, camera, "<<wheels.size()<<" source contacts, "
             <<distance<<" metres driven, chase view and E exit"<<std::endl;
    if(std::getenv("OPENBF42_AUDIT_CE_ROAD231")&&!controller.steeringNode.empty()){
        const auto& graph=world.dynamics(model).graph;
        const auto here=std::find_if(graph.model.nodes.begin(),graph.model.nodes.end(),[](const auto& n){return n.usesSoldierWeapons;});
        bf::demand(here!=graph.model.nodes.end(),"Missing motorcycle sidecar");
        const size_t passenger=size_t(here-graph.model.nodes.begin());
        for(unsigned t=0;t<40;++t)advance();
        const auto passengerEntry=bf::vehicleEntryPoint(world.dynamics(model).graph,passenger);
        bf::demand(passengerEntry.has_value(),"Missing sidecar boarding point");
        soldier.relocateLiving(world.modelWorld(model,*passengerEntry));
        advance(use);
        bf::demand(world.drivenModel()==model&&world.occupiedControlNode()==passenger&&world.personalWeaponSeat(),"E failed to enter the sidecar from outside");
        bf::JeepLiveInput pistol;pistol.seat=2;advance(pistol);
        bf::JeepLiveInput look;look.soldier.mouseX=.35f;
        const auto eye=world.cameraObjectWorld();
        auto sidecarTick=[&](bf::JeepLiveInput input){
            soldier.setFirstPersonAnimation(true);world.step(soldier,input);soldier.visualUpdate(1.f/30);
            [active updateSoldierModels];world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();
            [active finishSoldierModelFrame];world.finishSoldierWeaponFrame(1.f/30);
        };
        for(unsigned t=0;t<30;++t)sidecarTick(look);
        bf::demand(world.personalWeaponSeat()&&simd_distance(eye.columns[2].xyz,world.cameraObjectWorld().columns[2].xyz)>.02f,"Sidecar aim failed to rotate with the mouse");
        auto* hand=world.soldierInventory()->selectedItem();
        bf::demand(hand&&world.soldierInventory()->selectedIndex()==2,"Sidecar failed to equip the soldier's pistol");
        const auto serial=hand->firearms().fireSerial();
        const auto ammo=world.soldierInventory()->eagleReserve(1);
        bf::JeepLiveInput fire;fire.fire=true;
        for(unsigned t=0;t<32;++t)sidecarTick(fire);
        if(hand->firearms().fireSerial()==serial||world.soldierInventory()->eagleReserve(1)>=ammo)
            throw std::runtime_error("Sidecar pistol ammo "+std::to_string(ammo)+"->"+std::to_string(world.soldierInventory()->eagleReserve(1))+
                ", shots "+std::to_string(hand->firearms().fireSerial()-serial)+", lower flags "+std::to_string(soldier.lowerAnimation()->flags())+
                ", hand enabled "+std::to_string(hand->enabled()));
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-sidecar.png"] width:960 height:640];
        advance(use);bf::demand(!soldier.seated()&&!soldier.dead(),"Sidecar passenger failed to leave");
        std::cout<<"PASS sidecar direct entry, free aim, personal pistol fire and exit"<<std::endl;
    }
}

if(const auto* target=std::getenv("OPENBF42_AUDIT_CE_CAMPAIGN_BOAT")){
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
    const std::string name=target;
    const auto& bindings=active->vehicleModels.importedActorRoutes.at(name);
    size_t model=SIZE_MAX,station=SIZE_MAX;
    const bf::ce::CampaignRoute* route=nullptr;
    for(size_t i=0;i<world.modelCount()&&!route;++i){
        const auto& rig=world.modelDefinition(i);
        if(rig.name!=name)continue;
        auto* bound=bf::ce::campaignRouteAt(active->vehicleModels.importedActorRoutes,name,rig.world.columns[3].xyz);
        if(!bound)continue;
        model=i;route=bound;
        station=rig.find(name+"stern");
    }
    bf::demand(route&&station!=SIZE_MAX&&!bindings.empty(),"Missing authored campaign ship or its gun station");
    auto& graph=world.dynamics(model).graph;
    bf::demand(!bf::vehicleEntryPoint(graph,0)&&bf::vehicleEntryPoint(graph,station).has_value(),
               "A mission ship needs its proper gun entry and AI-controlled helm");
    const auto initial=world.modelWorld(model,0).columns[3].xyz;
    auto entry=*bf::vehicleEntryPoint(graph,station);
    soldier.relocateLiving(world.modelWorld(model,entry));
    bf::JeepLiveInput use;use.use=true;world.step(soldier,use);
    bf::demand(world.drivenModel()==model&&soldier.seated(),"Could not enter the original stern gun");
    unsigned count=0;
    auto& observer=world.weaponProjectiles().aiFired;auto previous=observer;
    struct RestoreObserver{decltype(observer)& slot;decltype(previous) callback;~RestoreObserver(){slot=callback;}} restore{observer,previous};
    observer=[&](const auto& shot){if(previous)previous(shot);if(shot.definition->eagleWeapon)++count;};
    bf::JeepLiveInput fire;fire.fire=true;
    for(unsigned i=0;i<26;++i)world.step(soldier,fire);
    bf::demand(count>0,"Original campaign stern gun failed to emit a projectile");
    for(unsigned i=0;i<450;++i)world.step(soldier,{});
    const auto end=world.modelWorld(model,0).columns[3].xyz;
    const float travel=simd_distance(initial.xz,end.xz);
    if(route->mode=='p')bf::demand(travel>.5f,"Campaign patrol ship never began following its source route");
    bf::demand(std::isfinite(simd_length(end)),"Invalid campaign vehicle pose");
    std::cout<<"PASS "<<name<<" mode "<<route->mode<<", "<<route->points.size()
             <<" waypoints, "<<travel<<" m hull travel, entered and fired "<<count<<" gun rounds"<<std::endl;
}

if(std::getenv("OPENBF42_AUDIT_CE_CAMPAIGN_GROUND")){
    auto& world=*active->jeepWorld;
    const auto& catalog=active->vehicleModels;
    struct StartingActor{size_t model;const bf::ce::CampaignRoute* route;bf::V3 start;};
    std::vector<StartingActor> starting;
    std::set<const bf::ce::CampaignRoute*> found;
    for(size_t i=0;i<world.modelCount();++i){
        const auto& rig=world.modelDefinition(i);
        auto wheels=catalog.importedWheelSettings.find(rig.name);
        if(wheels==catalog.importedWheelSettings.end()||wheels->second.boat)continue;
        auto route=bf::ce::campaignRouteAt(catalog.importedActorRoutes,rig.name,rig.world.columns[3].xyz);
        if(!route)continue;
        bf::demand(route->mode!='s'&&found.insert(route).second,"An untriggered or duplicate ground actor spawned");
        starting.push_back({i,route,world.modelWorld(i,0).columns[3].xyz});
    }
    unsigned deferred=0;
    for(const auto& [name,routes]:catalog.importedActorRoutes){
        auto wheels=catalog.importedWheelSettings.find(name);
        if(wheels==catalog.importedWheelSettings.end()||wheels->second.boat)continue;
        for(const auto& route:routes){
            if(route.mode=='s')++deferred;
            else bf::demand(found.count(&route),"Authored starting ground actor is missing");
        }
    }
    bf::demand(!starting.empty()||deferred,"No campaign ground actors on the test map");
    for(unsigned i=0;i<360;++i)world.step(*active->physicsPreview,{});
    for(const auto& actor:starting){
        const auto end=world.modelWorld(actor.model,0).columns[3].xyz;
        const float distance=simd_distance(end.xz,actor.start.xz);
        bf::demand(std::isfinite(simd_length(end)),"Invalid ground actor pose");
        if(actor.route->mode=='p')bf::demand(distance>.5f,"A ground patrol failed to move");
        std::cout<<"PASS campaign "<<world.modelDefinition(actor.model).name<<" mode "<<actor.route->mode
                 <<", "<<actor.route->points.size()<<" waypoints, horizontal travel "<<distance<<" m"<<std::endl;
    }
    std::cout<<"PASS "<<starting.size()<<" active, "<<deferred<<" deferred campaign ground actors"<<std::endl;
}
