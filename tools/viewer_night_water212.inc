// SPDX-License-Identifier: GPL-3.0-or-later
if(const char* check=std::getenv("OPENBF42_AUDIT_NIGHT_WATER")){
    const std::string mode(check);
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
    const auto& terrain=active->terrain;
    auto picture=[&](NSString* suffix){
        auto file=[output.stringByDeletingPathExtension stringByAppendingString:suffix];
        [active snapshot:file width:960 height:640 worldOnly:YES];return file;
    };
    auto aim=[&](bf::V3 pos,bf::V3 target){active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(pos,target));};
    auto tick=[&](bf::JeepLiveInput input){
        active->surfaceState.x+=1.f/30;
        world.step(soldier,input);world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();
    };
    if(mode=="light-range"){
        active->spawnMenu.visible=false;
        bf::demand(bool(active->night),"Night lighting is missing");
        const float oldRange=active->fog.viewDistance;
        const float range=active->modSky.displayFog(active->fog).viewDistance;
        bf::demand(range>oldRange,"Expected an extended night view distance");
        auto& lamps=active->night->buildingLights;
        const auto bulb=std::find_if(lamps.begin(),lamps.end(),[](const auto& l){return l.colorCone.w==-3.f;});
        bf::demand(bulb!=lamps.end(),"Expected a runway edge light");
        const auto runwayLamp=*bulb;
        auto saved=std::move(lamps);
        const auto at=runwayLamp.positionRadius.xyz;
        const auto above=simd_normalize(bf::V3{0,4,-1});
        auto compare=[&](float distance,NSString* label){
            aim(at+above*distance,at);
            lamps={runwayLamp};
            auto lit=picture([label stringByAppendingString:@"-lit.png"]);
            lamps.clear();
            auto off=picture([label stringByAppendingString:@"-off.png"]);
            auto pixels=presentationPixelDifference(lit,off,2);
            std::cout<<"Runway light at "<<distance<<" m: "<<pixels<<" changed pixels"<<std::endl;
            return pixels;
        };
        const float extended=(oldRange+range)*.5f;
        bf::demand(compare(extended,@"-extended")>2,"Visible runway lost its lights outside the old fog distance");
        bf::demand(compare(range*1.05f,@"-beyond")==0,"Runway light visible past the scene distance");
        lamps=std::move(saved);
        size_t vehicle=0;
        while(vehicle<world.modelCount()&&bf::canonical(world.modelDefinition(vehicle).name)!="humvee")++vehicle;
        bf::demand(vehicle<world.modelCount(),"Expected a Humvee on the airfield");
        const auto pose=world.modelWorld(vehicle,0);
        const auto center=pose.columns[3].xyz;
        aim(center+simd_normalize(pose.columns[2].xyz+bf::V3{0,.2f,0})*extended,center);
        auto& state=world.dynamics(vehicle).graph.nodes.front()->object.vehicleLamps;
        auto previous=state;
        state=true;auto lit=picture(@"-vehicle-lit.png");
        state=false;auto off=picture(@"-vehicle-off.png");state=previous;
        const auto pixels=presentationPixelDifference(lit,off,2);
        std::cout<<"Vehicle lamps at "<<extended<<" m: "<<pixels<<" changed pixels"<<std::endl;
        bf::demand(pixels>1,"Vehicle lights disappeared before the extended view distance");
    }else if(mode=="rhib"){
        size_t index=0;
        while(index<world.modelCount()&&(world.modelRemoved(index)||world.modelDefinition(index).name!="lcvp"))++index;
        bf::demand(index<world.modelCount(),"Expected a placed RHIB");
        const auto& boat=world.modelDefinition(index);
        const bool airborne=std::getenv("OPENBF42_AUDIT_RHIB_AIR")!=nullptr;
        const bool stowed=std::getenv("OPENBF42_AUDIT_RHIB_STOWED")!=nullptr;
        if(!stowed)world.dropVehicleFromSpawner(index);
        auto& body=world.dynamics(index);
        auto pose=world.modelWorld(index,0);
        pose.columns[3].x-=145.f;pose.columns[3].z-=160.f;
        pose.columns[3].y=terrain.waterLevel+.55f;
        if(!stowed){
            body.graph.nodes.front()->object.setRootAbsoluteTransformation(pose);
            body.body.sleepiness=body.parameters.framesBeforeSleep;
        }
        for(int i=0;i<210;++i)tick({});

        auto center=world.modelWorld(index,0).columns[3].xyz;
        bf::AiTemplateRegistry ai;
        bf::loadAiObjectDeclarations(*active->modelAssets,ai);
        const auto* mobile=ai.plugin("RHIBMobile");
        bf::demand(mobile&&mobile->mobile&&(stowed||std::abs(center.y-terrain.waterLevel-mobile->mobile->lodHeight)<.05f),
            "Simplified RHIB waterline differs from the settled empty hull");
        const auto originalFog=active->fog,display=active->modSky.displayFog(originalFog);
        bf::demand(std::abs(display.viewDistance/originalFog.viewDistance-5.f/3)<.0001f &&
            std::abs(display.end/originalFog.end-5.f/3)<.0001f,"Neo draw distance or fog was not extended");
        std::cout<<"View distance "<<originalFog.viewDistance<<" -> "<<display.viewDistance<<"; RHIB AI waterline "<<mobile->mobile->lodHeight<<std::endl;
        std::cout<<"RHIB origin "<<center.x<<'/'<<center.y<<'/'<<center.z<<" sea "<<terrain.waterLevel<<std::endl;
        std::string hull;
        for(const auto& node:boat.nodes)if(node.mesh.find("rhib_hull")!=std::string::npos){hull=node.mesh;break;}
        bf::demand(!hull.empty(),"RHIB hull geometry unavailable");
        const auto side=world.modelWorld(index,0).columns[0].xyz;
        for(int metres:{15,65,115,200,340,525}){
            const auto eye=center+side*float(metres)+bf::V3{0,airborne?float(metres)*.4f:.9f,0};
            aim(eye,center);
            auto snap=[&](NSString* suffix){return picture([NSString stringWithFormat:@"-boat-%d%@",metres,suffix]);};
            auto normal=snap(@"-water.png");
            auto profile=active->underwater;active->underwater.reset();
            auto aboveOnly=snap(@"-above-only.png");active->underwater=profile;
            bf::demand(!presentationPixelDifference(normal,aboveOnly,0),"An above-water eye drew the underside of distant water");
            auto batches=std::move(active->vehicleBatches.at(hull));
            auto without=snap(@"-water-control.png");
            active->vehicleBatches.at(hull)=std::move(batches);
            std::vector<bool> saved;
            for(auto& cell:active->waterSurface.cells){saved.push_back(cell.visible);cell.visible=false;}
            auto dry=snap(@"-dry.png");
            batches=std::move(active->vehicleBatches.at(hull));
            auto noHull=snap(@"-dry-control.png");
            active->vehicleBatches.at(hull)=std::move(batches);
            for(size_t i=0;i<saved.size();++i)active->waterSurface.cells[i].visible=saved[i];
            const auto wetPixels=presentationPixelDifference(normal,without,2),dryPixels=presentationPixelDifference(dry,noHull,2);
            bf::demand(dryPixels>2&&wetPixels>dryPixels*.3,"Empty RHIB disappeared behind the water");
            std::cout<<"PASS RHIB "<<metres<<"m hull pixels wet="<<wetPixels<<" dry="<<dryPixels<<std::endl;
        }
    }else if(mode=="cockpits"){
        const auto* roster=std::getenv("OPENBF42_AUDIT_AIRFRAME_ROSTER");
        bf::demand(roster&&active->night,"Missing night aircraft test roster");
        std::ifstream input(roster);bf::demand(bool(input),"Cannot read aircraft roster");
        [active updateSpawnMenu:1.f/30];active->spawnMenu.visible=false;
        auto pressUse=[&]{for(unsigned n=0;n<32;++n)tick({});bf::JeepLiveInput in;in.use=true;tick(in);tick({});};
        unsigned checked=0,failures=0;
        for(std::string name;input>>name;){
            const bool outsideOnly=name.front()=='!';if(outsideOnly)name.erase(0,1);
            size_t difference=0;bool entered=false,found=false;
            for(size_t i=0;i<world.modelCount()&&!entered;++i){
                if(bf::canonical(world.modelDefinition(i).name)!=name||world.modelRemoved(i)||world.modelDestroyed(i))continue;
                found=true;
                auto& graph=world.dynamics(i).graph;
                auto seats=bf::vehiclePositions(graph);
                if(world.driving())pressUse();
                for(const auto& seat:seats){
                    auto entry=bf::vehicleEntryPoint(graph,seat.owner);if(!entry)continue;
                    if(world.drivenModel()!=i){
                        for(unsigned n=0;n<35;++n)tick({});
                        soldier.respawn(graph.nodes[*entry]->object.worldTransform(),{0,0,0});
                        bf::JeepLiveInput take;take.use=true;tick(take);tick({});
                    }
                    if(world.drivenModel()!=i){
                        std::cout<<"Entry "<<name<<": "<<world.status()<<std::endl;
                        if(world.driving())pressUse();continue;
                    }
                    entered=true;
                    bf::JeepLiveInput switchSeat;switchSeat.seat=seat.id+1;tick(switchSeat);tick({});
                    active->snapshotCamera.reset();
                    auto compare=[&](NSString* view){
                        NSString* tag=[NSString stringWithFormat:@"-%s-seat%d%@",name.c_str(),seat.id+1,view];
                        auto lit=picture([tag stringByAppendingString:@".png"]);
                        auto cabins=std::move(active->night->cockpits);active->night->cockpits.clear();
                        auto off=picture([tag stringByAppendingString:@"-control.png"]);
                        active->night->cockpits=std::move(cabins);
                        return presentationPixelDifference(lit,off,2);
                    };
                    difference=compare(@"");
                    if(difference<40&&!outsideOnly){
                        bf::JeepLiveInput look;look.freeLook=true;look.soldier.mouseY=.9f;
                        for(unsigned n=0;n<26;++n)tick(look);
                        difference=compare(@"-look");
                        if(difference<40){
                            look.soldier.mouseY=-.9f;
                            for(unsigned n=0;n<54;++n)tick(look);
                            difference=compare(@"-panel");
                        }
                    }
                    std::cout<<"AIRFRAME "<<name<<" seat "<<world.seatNumber().value_or(0)<<" changed "<<difference<<" pixels"<<std::endl;
                    if(difference>=40)break;
                }
                if(world.driving())pressUse();
            }
            if(!found||!entered||(outsideOnly?difference>=40:difference<40)){std::cerr<<"MISSED VIEW "<<name<<std::endl;++failures;}
            ++checked;
        }
        bf::demand(checked&&!failures,"Aircraft cockpit coverage incomplete");
    }else if(mode=="night"){
        bf::demand(bool(active->night),"Missing night profile");
        auto find=[&](const char* name){
            size_t i=0;while(i<world.modelCount()&&bf::canonical(world.modelDefinition(i).name)!=name)++i;
            bf::demand(i<world.modelCount(),"Missing test vehicle");return i;
        };
        auto view=[&](size_t i,bf::V3 from,bf::V3 toward){
            const auto pose=world.modelWorld(i,0);
            aim((pose*simd::float4{from.x,from.y,from.z,1}).xyz,(pose*simd::float4{toward.x,toward.y,toward.z,1}).xyz);
        };
        auto use=[&]{
            for(int frame=0;frame<32;++frame)tick({});
            bf::JeepLiveInput input;input.use=true;tick(input);tick({});
        };
        auto enter=[&](size_t i){
            auto entry=bf::vehicleEntryPoint(world.dynamics(i).graph,0);bf::demand(bool(entry),"No vehicle entrance");
            soldier.respawn(world.modelWorld(i,*entry),{0,0,0});use();
            bf::demand(world.drivenModel()==i,"Could not enter night test vehicle");
        };
        auto pressT=[&]{
            for(bool down:{true,false}){
                auto event=[NSEvent keyEventWithType:down?NSEventTypeKeyDown:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0
                    timestamp:0 windowNumber:self.window.windowNumber context:nil characters:@"t" charactersIgnoringModifiers:@"t" isARepeat:NO keyCode:17];
                if(down)[self keyDown:event];else [self keyUp:event];
            }
        };
        [active updateSpawnMenu:1.f/30];active->spawnMenu.visible=false;
        auto& profile=*active->night;
        for(const char* name:{"m1a1","humvee","ah64","f16"}){
            const auto i=find(name);auto& state=world.dynamics(i).graph.nodes.front()->object.vehicleLamps;
            bf::demand(!state.has_value(),"Unused vehicle already has lamps");
            enter(i);bf::demand(state.value_or(false),"First entry did not turn on lights");
            const bool aircraft=profile.mounts.at(name).navigation;
            if(aircraft){
                active->snapshotCamera.reset();
                auto lit=picture([NSString stringWithFormat:@"-%s-cockpit.png",name]);
                auto cabins=std::move(profile.cockpits);profile.cockpits.clear();
                auto off=picture([NSString stringWithFormat:@"-%s-cockpit-control.png",name]);profile.cockpits=std::move(cabins);
                auto pixels=presentationPixelDifference(lit,off,2);
                std::cout<<"Night cockpit "<<name<<" changed "<<pixels<<" pixels, batches "<<active->cockpitOpaqueBatches<<std::endl;
                bf::demand(pixels>80,"Interior night lighting missed the occupied aircraft");
            }
            if(aircraft)view(i,bf::V3{8,3,12},bf::V3{0,.5f,-1});
            else view(i,bf::V3{9,4.0f,14},bf::V3{0,0,4});
            active->surfaceState.x=1.37f+1.35f*std::ceil(float(i)*.37f/1.35f)-float(i)*.37f;
            auto lit=picture([NSString stringWithFormat:@"-%s.png",name]);
            if(std::string(name)=="m1a1"||std::string(name)=="f16"){
                auto& mount=profile.mounts.at(name);
                auto control=[&](NSString* suffix){
                    auto beams=std::move(mount.beams);mount.beams.clear();
                    auto result=picture(suffix);mount.beams=std::move(beams);return result;
                };
                auto noBeam=control([NSString stringWithFormat:@"-%s-beam-off.png",name]);
                bf::demand(presentationPixelDifference(lit,noBeam,2)>70,"Moving vehicle spotlight missed the ground");
                if(std::string(name)=="f16"){
                    auto* aircraft=dynamic_cast<bf::PassiveVehiclePhysics*>(&world.dynamics(i));
                    bf::demand(aircraft&&aircraft->toggleManualLandingGear()==true,"No retractable test gear");
                    tick({});view(i,bf::V3{8,3,12},bf::V3{0,.5f,-1});
                    auto gearUp=picture(@"-gear-up.png"),upControl=control(@"-gear-up-control.png");
                    bf::demand(presentationPixelDifference(gearUp,upControl,2)==0,"Raised gear still projected its taxi light");
                    aircraft->toggleManualLandingGear();tick({});
                    std::cout<<"PASS retractable gear lamp"<<std::endl;
                }
            }
            pressT();bf::demand(state==false ,"T did not turn off the occupied vehicle");
            auto off=picture([NSString stringWithFormat:@"-%s-off.png",name]);
            auto pixels=presentationPixelDifference(lit,off,3);
            bf::demand(pixels>220,"Vehicle lamps did not illuminate the visible scene");
            if(std::string(name)=="m1a1"){
                active->snapshotCamera=world.playerCamera(soldier);
                auto driverOff=picture(@"-driver-off.png");pressT();auto driverOn=picture(@"-driver-on.png");
                bf::demand(presentationPixelDifference(driverOff,driverOn,3)>500,"Headlights did not illuminate the driver's view");
                bf::demand(profile.vehicleVisible(name,state,{100,0,0})&&!profile.vehicleVisible(name,state,{301,0,0}),"Lit tank sight distance");
                auto& tank=world.dynamics(i);
                bf::JeepLiveInput drive;drive.soldier.forward=1;
                for(unsigned n=0;n<40;++n)tick(drive);
                view(i,bf::V3{0,2,-10},bf::V3{0,.9f,-3});
                auto dim=picture(@"-tank-running.png");
                drive.soldier.forward=-1;
                for(unsigned n=0;n<60&&!tank.braking();++n)tick(drive);
                bf::demand(tank.braking(),"The player's brake input did not reach the live tank motor");
                view(i,bf::V3{0,2,-10},bf::V3{0,.9f,-3});
                auto bright=picture(@"-tank-braking.png");

                const auto brakePixels=presentationPixelDifference(bright,dim,5);
                bf::demand(brakePixels>30,"Braking did not brighten the actual rear lights");
                pressT();
                bf::demand(!profile.vehicleVisible(name,state,{100,0,0})&&profile.vehicleVisible(name,state,{64,0,0}),"Dark tank sight distance");
                std::cout<<"PASS rear brake lamps "<<brakePixels<<" pixels, mid-range visibility follows T"<<std::endl;
            }
            use();bf::demand(!world.driving()&&state==false,"Leaving vehicle lost lamp state");
            enter(i);bf::demand(state==false,"Re-entry reset the light switch");
            pressT();bf::demand(state==true ,"T did not restore vehicle lamps");use();
            bf::demand(!world.driving()&&state==true,"Exiting turned off an illuminated vehicle");
            std::cout<<"PASS "<<name<<" first entry, T, re-entry, lit pixels "<<pixels<<std::endl;
        }
        for(const char* name:{"hangar1_m1","hangar2_m1","barack_m1","hospital_m1"}){
            const auto it=std::find_if(active->scene.objects.begin(),active->scene.objects.end(),[&](const auto& o){return bf::canonical(o.name)==name;});
            bf::demand(it!=active->scene.objects.end(),"Night interior absent from map");
            const bool hangar=std::string(name).find("hangar")==0;
            auto at=[&](float x,float y,float z){return (it->world*simd::float4{x,y,z,1}).xyz;};
            aim(hangar?at(-5,3,15):at(-2,2,5),hangar?at(4,4,-16):at(4,2,-5));
            auto lit=picture([NSString stringWithFormat:@"-%s.png",name]);
            auto fixtures=std::move(profile.buildingLights);profile.buildingLights.clear();
            auto off=picture([NSString stringWithFormat:@"-%s-off.png",name]);profile.buildingLights=std::move(fixtures);
            const auto pixels=presentationPixelDifference(lit,off,3);
            bf::demand(pixels>1200,"Interior lamps did not light the visible room");
            if(std::string(name)=="hangar1_m1"){
                aim(at(2,3,42),at(-1,4,0));picture(@"-hangar-doorway.png");
                aim(at(0,24,0),at(0,7,-.1f));
                auto roofOn=picture(@"-hangar-roof.png");
                fixtures=std::move(profile.buildingLights);profile.buildingLights.clear();
                auto roofOff=picture(@"-hangar-roof-off.png");profile.buildingLights=std::move(fixtures);
                auto read=[&](NSString* file){return [[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:file]];};
                auto a=read(roofOn),b=read(roofOff);
                for(int x=450;x<510;x+=10)for(int y=290;y<350;y+=10){
                    NSUInteger litPixel[4]{},offPixel[4]{};[a getPixel:litPixel atX:x y:y];[b getPixel:offPixel atX:x y:y];
                    for(int c=0;c<3;++c)bf::demand(std::abs(int(litPixel[c])-int(offPixel[c]))<3,"Hangar lights leaked through the roof");
                }
            }
            std::cout<<"PASS interior "<<name<<" lit pixels "<<pixels<<std::endl;
        }
        for(const char* name:{"bunker1_m1","afrhouse_m1","afr_house2_ste_m1"}){
            auto obj=std::find_if(active->scene.objects.begin(),active->scene.objects.end(),[&](const auto& o){return bf::canonical(o.name)==name;});
            if(obj==active->scene.objects.end())continue;
            auto at=[&](bf::V3 p){return (obj->world*simd::float4{p.x,p.y,p.z,1}).xyz;};
            for(const auto& room:profile.interiors.at(name)){
                auto p=room.position;
                aim(at(p+bf::V3{0,12,.01f}),at(p));
                auto on=picture(@"-concrete-roof.png");
                const auto saved=profile.buildingLights;
                auto& fixtures=profile.buildingLights;
                fixtures.erase(std::remove_if(fixtures.begin(),fixtures.end(),[](const auto& light){return simd_length_squared(light.roomAxes[0].xyz)>0;}),fixtures.end());
                auto off=picture(@"-concrete-roof-control.png");profile.buildingLights=saved;
                auto image=[&](NSString* path){return [[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:path]];};
                auto a=image(on),b=image(off);
                for(int x=467;x<493;x+=3)for(int y=307;y<333;y+=3){
                    NSUInteger aRGB[4]{},bRGB[4]{};[a getPixel:aRGB atX:x y:y];[b getPixel:bRGB atX:x y:y];
                    for(int c=0;c<3;++c)bf::demand(std::abs(int(aRGB[c])-int(bRGB[c]))<3,"Interior light visible above concrete roof");
                }
            }
            std::cout<<"PASS concrete roof "<<name<<std::endl;
        }
        const auto i=find("m1a1");enter(i);
        bf::JeepLiveInput input;
        view(i,bf::V3{10,3,12},bf::V3{0,1,4});
        const auto before=world.weaponShots();input={};input.fire=true;tick(input);
        bf::demand(world.weaponShots()>before,"Tank did not fire");
        auto lit=picture(@"-firing.png");auto saved=active->night->flashes;
        bf::demand(!saved.empty(),"Shot did not produce a light event");
        active->night->flashes.clear();auto off=picture(@"-firing-control.png");
        bf::demand(presentationPixelDifference(lit,off,3)>300,"Muzzle flash did not light surroundings");
        active->night->flashes=std::move(saved);
        auto flight=[&](const char* name){
            const auto shots=world.projectileVisuals(true);
            const auto shot=std::find_if(shots.begin(),shots.end(),[&](const auto& s){return bf::canonical(s.projectile)==name;});
            bf::demand(shot!=shots.end(),("No live "+std::string(name)+" in flight").c_str());
            return *shot;
        };
        std::set<uint64_t> fired;
        auto verifyFlight=[&](const char* name){
            auto previous=flight(name);
            for(int n=0;n<2;++n)tick({});
            auto moving=flight(name);
            bf::demand(previous.owner==moving.owner&&simd_distance(previous.world.columns[3].xyz,moving.world.columns[3].xyz)>.4f,"Traveling light did not move with shot");
            fired.insert(moving.owner);
            auto p=moving.world.columns[3].xyz;
            const auto ground=terrain.facetedCollisionSurfaceAt(p.x,p.z).height;
            aim(bf::V3{p.x+12,ground+9,p.z+10},bf::V3{p.x,ground,p.z});
            auto lit=picture([NSString stringWithFormat:@"-%s-flight.png",name]);
            auto light=profile.flightProfiles.extract(name);
            auto off=picture([NSString stringWithFormat:@"-%s-flight-off.png",name]);profile.flightProfiles.insert(std::move(light));
            auto pixels=presentationPixelDifference(lit,off,3);
            bf::demand(pixels>300,"In-flight round did not light the visible terrain");
            std::cout<<"PASS traveling "<<name<<" lit pixels "<<pixels<<std::endl;
        };
        verifyFlight("sabot_projectile");
        use();const auto apache=find("ah64");enter(apache);
        auto& aircraft=world.dynamics(apache);
        auto airborne=aircraft.body.linear.position+bf::V3{0,7,0};
        aircraft.body.linear.position=airborne;aircraft.graph.nodes.front()->object.setPhysicsPosition(airborne);
        input={};input.altFire=true;input.aircraft.throttle=1;
        for(int frame=0;frame<45;++frame){
            tick(input);
            const auto shots=world.projectileVisuals(true);
            if(std::any_of(shots.begin(),shots.end(),[](const auto& shot){return bf::canonical(shot.projectile)=="hellfirerocket";}))break;
        }
        verifyFlight("hellfirerocket");use();
        // Exercise the normal armor/wreck blast of a different, unoccupied vehicle.
        const auto target=find("humvee");
        view(target,bf::V3{12,3,12},bf::V3{0,0,0});
        auto* armor=world.dynamics(target).armorFor(0);
        bf::demand(armor&&armor->parameters.criticalDamage>0,"Fire test needs a critical damage threshold");
        auto healthy=picture(@"-healthy-vehicle.png");
        const auto hp=armor->hitpoints;armor->setHitpoints(armor->parameters.criticalDamage*.8f);
        bf::demand(armor->critical,"Damaged vehicle did not start burning");
        auto burning=picture(@"-burning-vehicle.png");armor->setHitpoints(hp);
        bf::demand(presentationPixelDifference(healthy,burning,2)>600,"Burning vehicle did not light its surroundings");
        bf::demand(armor&&armor->damage(armor->hitpoints+1),"Expected damageable vehicle");
        bool exploded=false;
        for(unsigned t=0;t<600&&!exploded;++t){
            tick({});
            for(auto& flash:active->night->flashes)if(flash.blast&&simd_distance(flash.position,world.modelWorld(target,0).columns[3].xyz)<12)exploded=true;
        }
        bf::demand(exploded,"Vehicle destruction did not reach night lighting");
        lit=picture(@"-explosion.png");active->night->flashes.clear();off=picture(@"-explosion-control.png");
        bf::demand(presentationPixelDifference(lit,off,3)>500,"Blast did not light the desert");
        // A Hellfire that misses remains in flight for its authored 50 seconds.
        float longest=0;
        for(const char* name:{"sabot_projectile","hellfirerocket"}){
            const auto& ttl=active->weaponCatalog.projectiles.at(name).lifetime;
            bf::demand(ttl.kind==bf::ParticleDistribution::None,"Expected a fixed projectile lifetime");
            longest=std::max(longest,ttl.first);
        }
        for(unsigned t=0;t<unsigned(std::ceil(longest*30))+30&&!fired.empty();++t){
            tick({});std::set<uint64_t> stillFlying;
            for(const auto& shot:world.projectileVisuals(true))if(fired.count(shot.owner))stillFlying.insert(shot.owner);
            fired=std::move(stillFlying);
        }
        bf::demand(fired.empty(),"Expired projectiles kept their flight lights");
        std::cout<<"PASS night deployment, gunfire and vehicle explosion"<<std::endl;
    }else if(mode=="equipment"){
        active->spawnMenu.visible=false;
        auto& profile=*active->night;auto* body=[active nightSoldier];bf::demand(body&&!body->shoulderTorch,"No dismounted soldier");
        auto& obj=*std::find_if(active->scene.objects.begin(),active->scene.objects.end(),[](const auto& o){return bf::canonical(o.name)=="guardtow_m1";});
        auto at=[&](bf::V3 p){return (obj.world*simd::float4{p.x,p.y,p.z,1}).xyz;};
        aim(at(bf::V3{19,15,28}),at(bf::V3{0,4,0}));auto tower=picture(@"-guard-tower.png");
        auto lights=profile.buildingLights;
        profile.buildingLights.erase(std::remove_if(profile.buildingLights.begin(),profile.buildingLights.end(),[&](const auto& l){
            return l.colorCone.w==-2&&simd_distance(l.positionRadius.xyz,at(bf::V3{0,10.9f,0}))<6;
        }),profile.buildingLights.end());
        auto dim=picture(@"-tower-control.png");profile.buildingLights=lights;
        bf::demand(presentationPixelDifference(tower,dim,3)>3000,"Guard tower did not illuminate its perimeter");
        const auto& strip=profile.runways.at(0);
        auto ground=[&](bf::V2 xz,float h){return bf::V3{xz.x,terrain.heightAt(xz.x,xz.y)+h,xz.y};};
        auto axis=simd_normalize(strip.end-strip.start);
        aim(ground(strip.start-axis*33,6),ground(strip.end,0));picture(@"-runway.png");
        world.chooseSoldierKit(world.playerState().team==1?"Iraq_SpecOps":"US_SpecOps");
        bf::demand([active canUseNightGoggles:body],"Actual Spec Ops kit has no goggles");
        body->setPhysicsPosition(ground(strip.start-axis*10,1));
        active->snapshotCamera=world.playerCamera(soldier);auto unlit=picture(@"-torch-off.png");
        auto tap=[&]{for(bool down:{true,false}){auto e=[NSEvent keyEventWithType:down?NSEventTypeKeyDown:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:self.window.windowNumber context:nil characters:@"t" charactersIgnoringModifiers:@"t" isARepeat:NO keyCode:17];if(down)[self keyDown:e];else[self keyUp:e];}};
        tap();[active settleNightTap:CACurrentMediaTime()+.31];bf::demand(body->shoulderTorch,"Single T did not switch on shoulder torch");
        auto beam=picture(@"-torch-on.png");bf::demand(presentationPixelDifference(beam,unlit,2)>250,"Shoulder light did not light the world");
        tap();[active settleNightTap:CACurrentMediaTime()+.31];
        tap();tap();bf::demand(!body->shoulderTorch&&[active gogglesActive],"Double T briefly exposed the torch or failed to activate goggles");
        auto eye=ground(strip.start-axis*12,1.75f);
        aim(eye,eye+bf::V3{0,20,2});picture(@"-goggles-dark.png");auto dark=picture(@"-goggles-sky.png");
        aim(eye,ground(strip.end,.3f));picture(@"-goggles-adjust.png");auto runway=picture(@"-goggles-runway.png");
        auto centerBrightness=[](NSString* path){
            auto img=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:path]];
            double value=0;for(int x=380;x<580;x+=4)for(int y=240;y<400;y+=4){
                NSUInteger rgba[4]{};[img getPixel:rgba atX:x y:y];value+=rgba[0]+rgba[1]+rgba[2];
            }return value/(50*40*3);
        };
        // Render the installed turret lamp at the same position, changing only
        // its aim. Keep the actual runway lights on in all three frames.
        bf::NightLighting::Mount mount;mount.beams=profile.mounts.at("m1a1").beams;
        std::vector<bf::NightLight> beams;
        profile.lamps(mount,matrix_identity_float4x4,0,beams,[](const auto&){return std::optional<bf::M4>{matrix_identity_float4x4};});
        bf::demand(beams.size()==1&&std::abs(mount.beams.front().position.z)<.1f,"Turret spotlight is forward of the gun hinge");
        const bf::V3 forward={axis.x,0,axis.y};
        const auto source=eye+forward*9;auto lamp=beams.front();lamp.positionRadius.xyz=source;
        aim(eye,source);
        auto sample=[&](NSString* file){picture(@"-goggles-adapting.png");return centerBrightness(picture(file));};
        lamp.directionGlow.xyz=simd_normalize(-forward+bf::V3{0,.45f,0});
        profile.buildingLights.push_back(lamp);
        const auto oblique=sample(@"-goggles-oblique.png");
        profile.buildingLights.back().directionGlow.xyz=-forward;
        const auto direct=sample(@"-goggles-head-on.png");
        // The ground occludes the same head-on beam. Aim so that dim runway
        // bulbs remain in the field of view beside the hidden strong light.
        const auto below=ground(strip.start+axis*15,-2.f);
        profile.buildingLights.back().positionRadius.xyz=below;
        profile.buildingLights.back().directionGlow.xyz=simd_normalize(eye-below);aim(eye,below);
        const auto occluded=sample(@"-goggles-occluded.png");
        profile.buildingLights.pop_back();
        const auto open=centerBrightness(runway),sky=centerBrightness(dark);
        std::cout<<"NVG mean levels: dark "<<sky<<", runway "<<open<<", oblique "<<oblique<<", head-on "<<direct<<", blocked "<<occluded<<std::endl;
        bf::demand(sky<105&&open>sky+8&&open<180&&oblique>sky+12&&oblique<190&&direct>235&&occluded<180,
            "Night vision did not distinguish background, off-axis, direct and hidden lights");
        tap();tap();bf::demand(![active gogglesActive],"Double T did not remove goggles");
        world.chooseSoldierKit(world.playerState().team==1?"Iraq_Assault":"US_Assault");
        tap();tap();bf::demand(![active gogglesActive]&&!body->shoulderTorch,"Ordinary rifleman acquired goggles");
        std::cout<<"PASS tower pool, runway edge lights, shoulder torch, equipment eligibility and visible-light whiteout"<<std::endl;
    }else if(mode=="jungleNight"){
        bf::demand(active->night&&active->vehicleAudio&&active->scene.bfvForest&&active->undergrowth&&!active->forestDraw.patches.empty(),"Night jungle features missing");
        const auto camera=world.playerCamera(soldier);
        bf::demand(world.environmentSoundEnabled()==true,"Infantry camera has no outdoor sound");
        bf::GameplaySoundBank bank;
        auto catalog=bf::AmbientSoundCatalog::load(*active->modelAssets,active->scene,bank);
        bf::AmbientSoundState ambient(std::move(catalog),active->scene);
        bf::GameplaySoundScene mixer(std::move(bank),[]{return 32767u;});
        std::array<float,2048> samples{};
        for(int i=0;i<30;++i){
            ambient.frame(camera.columns[3].xyz,mixer);ambient.audio(1.f/15,world.environmentSoundEnabled(),mixer);
            mixer.update(1.f/15,camera);samples.fill(0);mixer.mix(samples.data(),1024,44100);
        }
        bf::demand(std::any_of(samples.begin(),samples.end(),[](float value){return std::abs(value)>.001f;}),"Silent jungle night mix");
        std::set<std::string> insects;
        for(const auto& voice:mixer.audibleSources())if(voice.loop&&std::max(voice.left,voice.right)>0)
            for(const char* name:{"crickets.wav","env_nightinsects.wav"})if(voice.recording.substr(voice.recording.find_last_of('/')+1)==name)insects.insert(name);
        bf::demand(insects.size()==2,"Both jungle night loops must reach the gameplay sound mixer");
        bf::V3 eye={2213,0,1628},target={2230,0,1639};
        eye.y=terrain.heightAt(eye.x,eye.z)+1.7f;target.y=terrain.heightAt(target.x,target.z)+3;
        aim(eye,target);picture(@"-canopy.png");
        auto& lights=active->night->buildingLights;
        bf::demand(!lights.empty(),"Night jungle has no lit buildings");
        auto building=std::find_if(active->scene.objects.begin(),active->scene.objects.end(),[](const auto& o){return bf::canonical(o.name)=="hangar1_m1";});
        bf::demand(building!=active->scene.objects.end(),"Jungle base has no hangar");
        auto at=[&](bf::V3 p){return (building->world*simd::float4{p.x,p.y,p.z,1}).xyz;};
        aim(at(bf::V3{-22,14,62}),at(bf::V3{0,2,12}));
        auto base=picture(@"-airfield.png");const auto all=lights;
        lights.erase(std::remove_if(lights.begin(),lights.end(),[](const auto& light){return light.colorCone.w==-2;}),lights.end());
        auto off=picture(@"-airfield-control.png");lights=all;
        auto pixels=presentationPixelDifference(base,off,3);
        bf::demand(pixels>2200,"Hangar apron did not show a broad pool of light");
        std::cout<<"PASS Guadalcanal Jungle Night, two audible insect loops and "<<pixels<<" exterior-lit pixels"<<std::endl;
    }else if(mode=="surf"){
        bf::V3 shore={1464,0,576};shore.y=terrain.facetedCollisionSurfaceAt(shore.x,shore.z).height+1;
        soldier.respawn(bf::placementTransform(shore,{-90,0,0}),{0,0,0});
        for(int n=0;n<120;++n)tick({});
        bool covered=false;float highest=-1,eyeAbove=0;
        for(int n=0;n<720&&!covered;++n){
            bf::JeepLiveInput input;input.soldier.forward=1;tick(input);
            auto camera=world.playerCamera(soldier);auto eye=camera.columns[3].xyz;
            if(eye.y<=terrain.waterLevel||eye.y>terrain.waterLevel+.65f)continue;
            float crest=0,trough=-1,crestTime=0;
            for(int p=0;p<180;++p){
                auto sea=active->surfaceState;sea.x=p/24.f;
                float depth=bf::cameraWaterDepth(terrain,active->waterSurface,sea,eye);
                if(depth>crest){crest=depth;crestTime=sea.x;}
                if(depth==0)trough=sea.x;
            }
            highest=std::max(crest,highest);eyeAbove=eye.y-terrain.waterLevel;
            if(crest<.022f||trough<0)continue;
            active->snapshotCamera=camera;
            active->surfaceState.x=trough;picture(@"-surf-air.png");
            active->surfaceState.x=crestTime;auto wet=picture(@"-surf-wet.png");
            auto profile=active->underwater;active->underwater.reset();auto off=picture(@"-surf-off.png");active->underwater=profile;
            bf::demand(presentationPixelDifference(wet,off,5)>80000,"Shore crest stayed transparent at the soldier's camera");
            std::cout<<"PASS moving soldier, eye above mean sea "<<eyeAbove<<", crest depth "<<crest<<std::endl;covered=true;
        }
        if(!covered)std::clog<<"Wake shore maximum "<<highest<<", eye above sea "<<eyeAbove<<std::endl;
        bf::demand(covered,"No breaking wave covered the soldier on this route");
    }else if(mode=="deep"){
        float maxDepth=0;bf::V3 water{};
        for(float x=16;x<terrain.worldSize;x+=16)for(float z=16;z<terrain.worldSize;z+=16){
            const float d=terrain.waterLevel-terrain.facetedCollisionSurfaceAt(x,z).height;
            if(d>maxDepth){maxDepth=d;water={x,terrain.waterLevel,z};}
        }
        bf::demand(maxDepth>9,"Midway fixture needs deep water");
        double last=255;
        for(float depth:{1.f,.45f*maxDepth,.92f*maxDepth}){
            const auto eye=water-bf::V3{0,depth,0};aim(eye,eye+bf::V3{.25f,.65f,1});
            auto file=picture([NSString stringWithFormat:@"-depth-%.0f.png",depth]);
            auto image=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:file]];
            double sum=0;
            for(NSInteger y=0;y<image.pixelsHigh;++y)for(NSInteger x=0;x<image.pixelsWide;++x){
                auto p=image.bitmapData+y*image.bytesPerRow+x*4;sum+=(p[0]+2*p[1]+p[2])*.25;
            }
            sum/=image.pixelsWide*image.pixelsHigh;
            bf::demand(sum<last*.85,"Underwater light did not fall with depth");last=sum;
            std::cout<<"PASS Midway depth "<<depth<<" mean brightness "<<sum<<std::endl;
        }
    }
    active->snapshotCamera.reset();return;
}
