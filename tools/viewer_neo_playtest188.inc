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
#include "viewer_bfv_winch_check.inc"
    if(const char* requested=std::getenv("OPENBF42_AUDIT_PILOT_SYSTEMS221")){
        const std::string mode=requested;
        auto& plane=dynamic_cast<bf::PassiveVehiclePhysics&>(flight);
        if(mode!="stock")bf::demand(plane.pilotSystems.ejectionSeat&&plane.pilotSystems.warningHeight==35,"Missing fixed-wing pilot equipment");
        for(int i=0;i<35;++i)step({});
        auto& root=flight.graph.nodes.front()->object;
        auto move=[&](float above){
            auto pos=root.worldPosition();
            pos.y=std::max(active->terrain.facetedCollisionSurfaceAt(pos.x,pos.z).height,active->terrain.waterLevelAt(pos))+above;
            flight.body.linear.position=pos;root.setPhysicsPosition(pos);
        };
        if(mode=="stock"){
            bf::demand(!scripted&&active->modVehiclePresentation.wreckEffect.empty()&&plane.pilotSystems.wreckTurnRate==0,"Non-Neo vehicle received a wreck profile");
            move(100);flight.body.linear.velocity={32,4,0};
            auto* hull=flight.armorFor(0);world.damageVehicle(flight,0,hull->hitpoints+1,root.worldPosition(),{});
            for(int n=0;n<35;++n)step({});
            bf::demand(hull->destroyed&&!plane.retainingAirborneWreck()&&!active->particleOwners.count((uint64_t(model+1)<<40)|(uint64_t(1)<<20)|0xfffffull),
                "Stock plane retained Neo wreck behavior");
            std::cout<<"PASS ordinary DC aircraft used its own wreck physics and effects"<<std::endl;return;
        }
        if(mode=="wounded"||mode=="threshold"){
            auto& health=*soldier.obstacleArmor();
            const float remaining=mode=="threshold"?health.maxHitpoints*(2.f/3.f):health.maxHitpoints*.8f;
            soldier.damage(health.hitpoints-remaining);
        }
        const auto hp=soldier.obstacleArmor()->hitpoints;
        bf::demand(!world.pilotLowAltitudeWarning(),"Parked aircraft sounded the warning");
        if(mode=="ground"){
            step(use);step({});
            bf::demand(!world.driving()&&!soldier.parachuteOpen()&&soldier.obstacleArmor()->hitpoints==hp,"Ground exit triggered the seat");
            std::cout<<"PASS parked pilot exited normally"<<std::endl;return;
        }
        move(22);bf::demand(world.pilotLowAltitudeWarning(),"Low airborne pilot did not get the warning");
        move(38);bf::demand(world.pilotLowAltitudeWarning(),"Height warning chattered near the threshold");
        move(100);bf::demand(!world.pilotLowAltitudeWarning(),"Climbing pilot retained the warning");
        if(mode=="hover"){
            auto pressX=[&]{
                for(bool down:{true,false}){
                    auto e=[NSEvent keyEventWithType:down?NSEventTypeKeyDown:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0
                        timestamp:0 windowNumber:self.window.windowNumber context:nil characters:@"x" charactersIgnoringModifiers:@"x"
                        isARepeat:NO keyCode:7];
                    if(down)[self keyDown:e];else [self keyUp:e];
                }
            };
            bf::demand(plane.pilotSystems.cruiseEngine&&!plane.hoverMode,"Missing Harrier cruise engine");
            pressX();bf::demand(plane.hoverMode,"X did not select hover mode");image(@"hover-lamp");
            bf::JeepLiveInput drive;drive.aircraft.throttle=1;
            for(int i=0;i<110;++i)step(drive);
            const auto rise=flight.body.linear.velocity.y;
            const float height=root.worldPosition().y;
            for(int i=0;i<15;++i)step(drive);
            bf::demand(rise>0&&root.worldPosition().y>height,"Helicopter collective did not lift the Harrier");
            drive.aircraft.throttle=-1;
            for(int i=0;i<60;++i)step(drive);
            for(int i=0;i<90&&flight.body.linear.velocity.y>=0;++i)step(drive);
            bf::demand(flight.body.linear.velocity.y<0,"Lower collective did not descend");
            std::cout<<"Harrier vertical speeds "<<rise<<" / "<<flight.body.linear.velocity.y<<std::endl;
            const auto velocity=flight.body.linear.velocity;
            pressX();bf::demand(!plane.hoverMode&&simd_length_squared(velocity-flight.body.linear.velocity)==0,"Returning to flight discarded aircraft velocity");
            std::cout<<"PASS Harrier W lifted and S reduced climb, X switched both ways"<<std::endl;
        }
        if(mode=="exhaust"){
            bf::demand(bool(active->night),"Night exhaust test requires a night map");
            bf::JeepLiveInput power;power.aircraft.throttle=1;
            for(int i=0;i<60;++i)step(power);
            bool activeOutlet=false;
            for(const auto& def:plane.graph.model.engineRender){
                const auto& state=plane.engineVisuals.engines.at(&def-plane.graph.model.engineRender.data());
                for(const auto& node:def.levels[state.selected])
                    activeOutlet|=node.name==plane.pilotSystems.exhaustEffect&&plane.engineState(state.engineNode).running;
            }
            bf::demand(activeOutlet,"Pilot power did not select the authored night afterburner");
            auto pos=root.worldPosition();
            active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(pos-24*root.worldTransform().columns[2].xyz+bf::V3{0,2,0},pos));
            world.selectCamera(bf::VehicleCameraCommand::Chase);image(@"exhaust-on");
            auto saved=plane.pilotSystems.exhaustEffect;plane.pilotSystems.exhaustEffect.clear();image(@"exhaust-off");
            plane.pilotSystems.exhaustEffect=saved;active->snapshotCamera.reset();
            std::cout<<"PASS night afterburner energized at authored outlets"<<std::endl;return;
        }
        if(mode=="wreck"){
            move(65);
            auto& a=*flight.armorFor(0);
            flight.body.linear.velocity={32,4,0};const float speed=simd_length(flight.body.linear.velocity);
            world.damageVehicle(flight,0,a.hitpoints-a.parameters.criticalDamage*.8f,root.worldPosition(),{});
            bf::demand(a.critical&&!a.destroyed,"Test plane did not enter its critical stage");
            for(int n=0;n<10;++n)step({});
            bf::demand(plane.retainingAirborneWreck()&&std::abs(simd_length(flight.body.linear.velocity)-speed)<.02f,"Flaming aircraft shed airspeed");
            for(int n=0;n<19;++n)step(use);
            bf::demand(!world.driving()&&!soldier.dead(),"Pilot failed to bail clear of the burning jet");
            world.damageVehicle(flight,0,a.hitpoints+1,root.worldPosition(),{});
            const auto clock=a.deathRemaining;
            auto key=(uint64_t(model+1)<<40)|(uint64_t(1)<<20)|0xfffffull;
            for(int n=0;n<90;++n)step({});
            bf::demand(a.destroyed&&!a.removed&&a.deathRemaining==clock&&active->particleOwners.count(key)&&active->particleProblem.empty(),
                "Destroyed plane lost its traveling flame or expired in the air");
            bf::demand(flight.body.linear.velocity.y<-2&&std::abs(simd_length(flight.body.linear.velocity)-speed)<.02f,
                "Wreck failed to turn down at its entry speed");
            const auto p=root.worldPosition();active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(p+bf::V3{11,6,16},p));
            image(@"burning-wreck");active->snapshotCamera.reset();
            for(int n=0;n<700&&plane.retainingAirborneWreck();++n)step({});
            bf::demand(!plane.retainingAirborneWreck(),"Ground or water contact did not end wreck travel");
            for(int n=0;n<4;++n)step({});
            bf::demand(a.removed||a.deathRemaining<clock,"Contact did not release the wreck lifetime");
            bool testedGround=false;
            for(size_t m=0;m<world.modelCount();++m){
                auto& vehicle=world.dynamics(m);
                if(m==model||vehicle.graph.model.nodes.front().type!="playercontrolobject"||vehicle.removed()||vehicle.destroyed()||world.isGuidedVehicle(m))continue;
                auto* passive=dynamic_cast<bf::PassiveVehiclePhysics*>(&vehicle);
                if(passive&&passive->aircraft())continue;
                auto* hull=vehicle.armorFor(0);if(!hull||!hull->parameters.enabled)continue;
                world.damageVehicle(vehicle,0,hull->hitpoints+1,vehicle.graph.nodes[0]->object.worldPosition(),{});
                step({});
                std::cout<<"Ground vehicle "<<vehicle.graph.model.name<<" destroyed="<<hull->destroyed<<" removed="<<hull->removed<<" ttl="<<hull->deathRemaining<<" effect issue="<<active->particleProblem<<std::endl;
                bf::demand(hull->destroyed&&active->particleOwners.count((uint64_t(m+1)<<40)|(uint64_t(1)<<20)|0xfffffull),
                    "Destroyed ground vehicle did not ignite");
                testedGround=true;std::cout<<"PASS ground wreck fire "<<vehicle.graph.model.name<<std::endl;break;
            }
            bf::demand(testedGround,"No ground vehicle exercised the wreck effect");
            std::cout<<"PASS burning, destroyed flight, retained speed "<<speed<<" and contact resumed expiry"<<std::endl;return;
        }
        move(160);
        if(mode=="hold"){
            for(int i=0;i<19;++i)step(use);
            bf::demand(!world.driving()&&!soldier.parachuteOpen()&&soldier.obstacleArmor()->hitpoints==hp,"Held E did not bail out normally");
        }else{
            step(use);bf::demand(world.driving(),"Short press left the pilot seat before release");step({});
            const auto* health=soldier.obstacleArmor();
            const float remaining=std::max(0.f,hp-health->maxHitpoints*(2.f/3.f));
            bf::demand(!world.driving()&&!soldier.parachuteOpen()&&std::abs(health->hitpoints-remaining)<.05f,"Ejection damage must use full pilot health");
            if(remaining==0){
                for(int i=0;i<50;++i)step({});
                bf::demand(soldier.dead()&&!soldier.parachuteOpen(),"Fatal ejection opened a parachute");
                std::cout<<"PASS fatal ejection at "<<hp<<" health"<<std::endl;return;
            }
            const float launchY=soldier.state().object.worldPosition().y,initialSpeed=soldier.state().physics.velocity.y;
            float peakY=launchY,peakSpeed=initialSpeed;
            for(int n=0;n<65&&!soldier.parachuteOpen();++n){
                step({});peakY=std::max(peakY,soldier.state().object.worldPosition().y);
                peakSpeed=std::max(peakSpeed,soldier.state().physics.velocity.y);
            }
            bf::demand(peakY-launchY>4&&peakSpeed-initialSpeed>7&&soldier.parachuteOpen(),"Seat did not accelerate upward and hand off to the canopy");
            bf::demand(active->particleProblem.empty()&&!active->effectSounds.effect("neoseatlaunch").empty(),"Ejection effect or sound missing");
            std::cout<<"PASS seat rose "<<peakY-launchY<<" m with peak upward speed "<<peakSpeed<<std::endl;
            for(int i=0;i<15;++i)step({});
            bf::demand(!soldier.dead()&&soldier.parachuteOpen(),"Ejected pilot immediately lost the canopy");
        }
        std::cout<<"PASS "<<mode<<" exit, health "<<hp<<" -> "<<soldier.obstacleArmor()->hitpoints<<", canopy "<<soldier.parachuteOpen()<<std::endl;return;
    }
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
