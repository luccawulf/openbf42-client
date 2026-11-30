// SPDX-License-Identifier: GPL-3.0-or-later
// Inside the normal Custom Game / Create / Conquest path, after menu deployment.
if(const char* requestedAircraft=std::getenv("OPENBF42_AUDIT_FLIGHT_HUD188")){
    auto& world=*active->jeepWorld;
    auto& soldier=*active->physicsPreview;
    const auto name=bf::canonical(requestedAircraft);
    size_t model=0;
    while(model<world.modelCount()&&bf::canonical(world.modelDefinition(model).name)!=name)++model;
    bf::demand(model<world.modelCount(),"Requested aircraft was not spawned by the hosted map");
    auto& flight=world.dynamics(model);
    auto entry=bf::vehicleEntryPoint(flight.graph,0);
    bf::demand(bool(entry),"Aircraft lacks its pilot entry point");
    const auto step=[&](const bf::JeepLiveInput& input){
        world.step(soldier,input);[active updateSpawnMenu:1.f/30];[active finishMenuFrame];
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    auto image=[&](NSString* prefix){
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingFormat:@"-%@.png",prefix] width:1280 height:960];
    };
    const bool scripted=active->modExtensions&&active->modExtensions->handles("aircraftHud");
    const auto compare=[&](NSString* pose){
        image(pose);
        if(scripted){
            // Hold pose, camera, light and HUD state constant for a Metal image difference.
            auto runtime=std::move(active->modExtensions);
            image([pose stringByAppendingString:@"-no-extension"]);
            active->modExtensions=std::move(runtime);
        }
    };
    for(unsigned tick=0;tick<45;++tick)step({});
    bf::demand(!active->spawnMenu.visible&&!active->spawnMap.panelReady(),"Deployment overlay remained in the cockpit");
    compare(@"infantry");
    // Shorten the walk across the map while keeping the normal use/seat dispatch.
    soldier.state().object.setPhysicsPosition(flight.graph.nodes[*entry]->object.worldPosition());
    bf::JeepLiveInput use;use.use=true;step(use);
    bf::demand(world.drivenModel()==model&&world.piloting()&&world.occupiedControlNode()==0&&soldier.seated(),
        "Hosted player did not enter the aircraft pilot seat");
    const auto start=flight.graph.nodes.front()->object.worldTransform();
    compare(@"pilot-level");
#include "viewer_vehicle_radio_check.inc"
    if(const char* expected=std::getenv("OPENBF42_AUDIT_PILOT_GEAR190")){
        const bool fixed=std::string(expected)=="fixed";
        auto sendG=[&](NSEventType type,BOOL repeat=NO){
            NSEvent* e=[NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0 timestamp:0
                windowNumber:self.window.windowNumber context:nil characters:@"g" charactersIgnoringModifiers:@"g"
                isARepeat:repeat keyCode:5];
            if(type==NSEventTypeKeyDown)[self keyDown:e];else [self keyUp:e];
        };
        std::vector<size_t> parts;
        for(size_t i=0;i<flight.graph.model.nodes.size();++i)if(flight.graph.model.nodes[i].type=="landinggear")parts.push_back(i);
        const auto joints=[&]{
            std::vector<bf::M4> result;
            for(auto i:parts)result.push_back(flight.graph.nodes[i]->object.relativeTransform());
            return result;
        };
        const auto distance=[&](const auto& a,const auto& b){
            float d=0;for(size_t i=0;i<a.size();++i)for(unsigned col=0;col<3;++col)
                d=std::max(d,simd_length(a[i].columns[col].xyz-b[i].columns[col].xyz));
            return d;
        };
        const auto before=joints();
        auto raised=flight.body.linear.position+bf::V3{0,280,0};
        flight.body.linear.position=raised;flight.graph.nodes.front()->object.setPhysicsPosition(raised);
        sendG(NSEventTypeKeyDown);sendG(NSEventTypeKeyDown,YES);sendG(NSEventTypeKeyUp);
        bf::demand(world.pilotGearNotice()&&std::string(world.pilotGearNotice())==(fixed?"fixed":"up"),
            "First G press or OS repeat produced the wrong landing gear notice");
        compare(fixed?@"gear-fixed":@"gear-up");
        for(unsigned i=0;i<60;++i)step({});
        bf::demand(!world.pilotGearNotice(),"Landing gear message remained after two seconds");
        if(!fixed){
            const auto stowed=joints();
            sendG(NSEventTypeKeyDown);sendG(NSEventTypeKeyUp);
            bf::demand(world.pilotGearNotice()&&std::string(world.pilotGearNotice())=="down","Second G did not lower the gear");
            compare(@"gear-down");
            for(unsigned i=0;i<60;++i)step({});
            const auto extended=joints();
            std::cout<<"GEAR_CONTROL "<<name<<" parts="<<parts.size()<<" up_delta="<<distance(before,stowed)
                <<" down_delta="<<distance(stowed,extended)<<std::endl;
            bf::demand(distance(before,stowed)>.05f&&distance(stowed,extended)>.05f&&
                distance(before,extended)<distance(before,stowed),"Authored landing gear did not retract and extend");
        }
        bf::demand(world.playerState().alive&&world.piloting(),"Pilot lost control during the gear check");
        std::cout<<"PASS G key, repeat suppression, transient HUD and "<<(fixed?"fixed":"articulated")<<" gear"<<std::endl;
        return;
    }
    if(std::getenv("OPENBF42_AUDIT_ON_FOOT_HUD188")){
        std::cout<<"PASS hosted on-foot and occupied HUD frames captured"<<std::endl;
        return;
    }
    bf::JeepLiveInput flightInput;flightInput.aircraft.throttle=1;
#include "viewer_huey_rotor_speed_check.inc"
    const bool fixedWing=std::getenv("OPENBF42_AUDIT_FIXED_WING188")!=nullptr;
    for(unsigned tick=0;tick<600&&world.piloting()&&world.playerState().alive;++tick){
        const auto pose=world.modelWorld(model,0);
        const float gainedHeight=flight.body.linear.position.y-start.columns[3].y;
        if(fixedWing){
            const auto direction=start.columns[2].xyz,current=pose.columns[2].xyz;
            const float heading=std::atan2(direction.x*current.z-direction.z*current.x,direction.x*current.x+direction.z*current.z);
            flightInput.aircraft.yaw=std::clamp(heading*2.f-flight.body.angular.velocity.y*5.f,-1.f,1.f);
            flightInput.aircraft.pitch=tick>=110&&gainedHeight<18?-.8f:0;
        }
        if(gainedHeight>8)flightInput.aircraft.roll=.65f;
        step(flightInput);
        if(std::getenv("OPENBF42_AUDIT_AIRWASH193")){
            const auto pos=world.modelWorld(model,0).columns[3].xyz;
            const auto eye=pos+bf::V3{14,7,-18};
            const auto observer=bf::originalRigidInverse(bf::viewMatrix(eye,pos));
            active->objectManagerCameraPosition=eye;
            std::vector<bf::ParticleSprite> visible;
            active->aircraftWash.appendSprites(visible,observer);
            if(visible.size()>=15){
                active->snapshotCamera=observer;image(@"aircraft-wash");
                const bool enabled=active->hasAircraftWash;active->hasAircraftWash=false;image(@"aircraft-no-wash");active->hasAircraftWash=enabled;
                std::cout<<"PASS "<<name<<" emitted "<<visible.size()<<" wash particles under pilot power"<<std::endl;return;
            }
        }

        if(std::abs(world.modelWorld(model,0).columns[0].y-start.columns[0].y)>.28f)break;
    }
    auto end=world.modelWorld(model,0);
    std::cout<<"Hosted flight mod="<<active->gameMod->mod().id<<" archive="<<active->levelArchive
        <<" team="<<world.playerState().team<<" aircraft="<<world.modelDefinition(model).name<<" scripted="<<scripted
        <<" altitude change="<<end.columns[3].y-start.columns[3].y
        <<" right.y="<<start.columns[0].y<<" to "<<end.columns[0].y<<std::endl;
    bf::demand(world.piloting()&&world.playerState().alive&&std::abs(end.columns[0].y-start.columns[0].y)>.28f,
        "Hosted flight did not reach a measurable bank under pilot input");
    bf::demand(!std::getenv("OPENBF42_AUDIT_AIRWASH193"),"Low powered aircraft produced too few visible wash particles");
    compare(@"pilot-bank");
    auto checkPilotRound=[&](const char* requested,bool alternate){
        if(!requested)return;
        const auto before=world.weaponShots();
        auto& projectiles=world.weaponProjectiles();
        const auto expected=bf::canonical(requested);
        uint64_t identity=0;bf::V3 muzzle{};
        const auto notify=projectiles.aiFired;
        projectiles.aiFired=[&](const auto& shot){
            if(notify)notify(shot);
            if(!identity&&shot.firingPlayer==world.playerState().id&&bf::canonical(shot.definition->name)==expected){
                identity=shot.identity;muzzle=shot.object->worldPosition();
            }
        };
        bf::JeepLiveInput trigger;trigger.aircraft.throttle=1;
        trigger.fire=!alternate;trigger.altFire=alternate;
        try{
            for(int tick=0;tick<45&&!identity;++tick)step(trigger);
        }catch(...){projectiles.aiFired=notify;throw;}
        projectiles.aiFired=notify;
        const auto rule=projectiles.modWeaponLockRules?projectiles.modWeaponLockRules(expected,bf::ModWeaponStation::Aircraft):std::nullopt;
        if(rule&&rule->requireLockToFire){
            bf::demand(!world.modWeaponLock().acquired&&!identity&&world.weaponShots()==before,
                "Unopposed aircraft launched a missile that requires a lock");
            std::cout<<"PASS pilot held fire without a lock and kept "<<expected<<" on its rack"<<std::endl;
            return;
        }
        bf::demand(identity&&world.weaponShots()>before,("Pilot did not launch "+expected).c_str());
        bf::JeepLiveInput coast;coast.aircraft.throttle=1;
        float distance=0;
        for(int tick=0;tick<15&&distance<1;++tick){
            step(coast);
            for(const auto& visual:world.projectileVisuals())if(visual.owner==identity)
                distance=simd_length(visual.world.columns[3].xyz-muzzle);
        }
        bf::demand(distance>=1,("No moving visible projectile for "+expected).c_str());
        std::cout<<"PASS pilot "<<(alternate?"alternate":"primary")<<" launched "<<expected
            <<" and its rendered projectile moved "<<distance<<" world units"<<std::endl;
    };
    checkPilotRound(std::getenv("OPENBF42_AUDIT_PILOT_PRIMARY_ROUND"),false);
    checkPilotRound(std::getenv("OPENBF42_AUDIT_PILOT_ALTERNATE_ROUND"),true);
    if(std::getenv("OPENBF42_AUDIT_PILOT_PRIMARY_ROUND")){
        world.selectCamera(bf::VehicleCameraCommand::Chase);
        step({});
        const auto hull=world.modelWorld(model,0);
        const auto eye=bf::originalTransformPoint(hull,{14,6,17});
        const auto target=bf::originalTransformPoint(hull,{0,1,0});
        active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,target));
        image(@"external-flight");
        active->snapshotCamera.reset();
        world.selectCamera(bf::VehicleCameraCommand::Cockpit);
    }
    if(std::getenv("OPENBF42_AUDIT_AIRCRAFT_CREW188")){
        bf::JeepLiveInput number;number.seat=2;step(number);
        bf::demand(world.drivenModel()==model&&world.occupiedControlNode()&&*world.occupiedControlNode()!=0,
            "Aircraft seat key did not reach a crew position");
        compare(@"crew");
        std::cout<<"Hosted crew station "<<flight.graph.model.nodes.at(*world.occupiedControlNode()).name<<std::endl;
    }
    return;
}
