// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_EQUIPMENT228")){
    auto& world=*active->jeepWorld;
    auto& soldier=*active->physicsPreview;
    const auto spawn=soldier.state().object.worldTransform();
    auto* inv=world.soldierInventory();
    bf::demand(inv&&inv->usesEagleEquipment()&&inv->items().size()==10,"Missing CE soldier equipment");
    auto& placements=*active->collectibles;
    // Fortress has all five projects missing from PlayerCreated. Walk the
    // contact dispatcher across their actual placed bounds, just as the
    // active soldier would, then use only normal selection and fire input.
    for(int slot:{1,4,5,6,8}){
        bool acquired=false;
        for(const auto& p:placements.placements){
            if(unsigned(placements.definitions[p.definition].resource)!=unsigned(16+slot))continue;
            const auto center=(p.bounds.minimum+p.bounds.maximum)*.5f;
            soldier.relocateLiving(bf::placementTransform({center.x,p.bounds.minimum.y+.9f,center.z},{0,0,0}));
            world.updateMapCollectibles(soldier,1.);
            acquired=placements.hidden(p.instance);
            if(acquired)break;
        }
        if(!acquired)throw std::runtime_error("CE Fortress pickup did not grant slot "+std::to_string(slot));
    }
    soldier.relocateLiving(spawn);
    auto tick=[&](bf::JeepLiveInput input={}){
        soldier.setFirstPersonAnimation(!active->snapshotCamera&&!soldier.dead());
        world.step(soldier,input);soldier.visualUpdate(1.f/30);[active updateSoldierModels];
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();
        [active finishSoldierModelFrame];world.finishSoldierWeaponFrame(1.f/30);
        bf::demand(soldier.stoppedReason().empty(),soldier.stoppedReason().c_str());
    };
    auto capture=[&](int slot,BOOL external){
        if(external){
            const auto center=soldier.state().object.worldPosition()+bf::V3{0,1,0};
            active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(center+bf::V3{1.3f,.4f,1.4f},center));
        }else active->snapshotCamera.reset();
        tick();
        const auto* held=world.soldierInventory()->selectedItem();
        const auto& model=*active->handheldModels.at(bf::canonical(held->definition().name));
        bf::demand(model.definition.unresolved.empty()&&model.geometry.size()==2,"Missing CE handheld draw geometry");
        for(const auto& [n,mesh]:model.geometry){
            (void)mesh;
            bf::demand(model.definition.nodes[n].mesh.find("ce/")!=std::string::npos,"Selected item resolved an unrelated weapon mesh");
        }
        NSString* name=[output.stringByDeletingPathExtension stringByAppendingFormat:@"-slot%02d-%@.png",slot,external?@"body":@"hands"];
        [active snapshot:name width:768 height:512];
        active->snapshotCamera.reset();
    };
    // The grenade fires last so the lifecycle check occurs before its fuse.
    for(int slot:{10,2,3,4,5,8,7,6,9,1}){
        bf::JeepLiveInput choose;choose.seat=slot;
        for(unsigned i=0;i<180&&inv->selectedIndex()!=slot;++i){
            tick(choose);
            if(inv->selectedIndex()!=slot)tick();
        }
        for(unsigned i=0;i<32;++i)tick();
        auto* item=inv->selectedItem();
        if(!item||inv->selectedIndex()!=slot)throw std::runtime_error("CE numbered input failed for slot "+std::to_string(slot)+
            ", selected "+std::to_string(inv->selectedIndex())+", soldier health "+std::to_string(soldier.obstacleArmor()->hitpoints));
        capture(slot,NO);capture(slot,YES);tick();
        const int before=item->firearms().ammo();
        const auto previous=world.weaponShots();
        bf::JeepLiveInput fire;fire.fire=true;tick(fire);
        const int cost=slot==10?0:(slot==3||slot==9)?2:slot==8?4:1;
        if(world.weaponShots()!=previous+1||item->firearms().ammo()!=before-cost)
            throw std::runtime_error("CE shot or resource debit failed for "+item->definition().name);
        if(slot==3||slot==4||slot==5)bf::demand(item->firearms().ammo()==inv->items().at(2)->firearms().ammo(),"Infantry bullet counts diverged");
        if(slot==1||slot==6||slot==9)bf::demand(unsigned(item->firearms().ammo())==inv->shells(),"Infantry shell counts diverged");
        if(slot==8){
            for(const auto& p:placements.placements){
                const auto center=(p.bounds.minimum+p.bounds.maximum)*.5f;
                if(simd_distance(center.xz,spawn.columns[3].xz)<60.f)continue;
                soldier.relocateLiving(bf::placementTransform({center.x,p.bounds.minimum.y+.9f,center.z},{}));
                break;
            }
        }
    }
    const auto lives=world.respawns();
    soldier.damage(soldier.obstacleArmor()->hitpoints+1);
    for(unsigned i=0;i<1800&&world.respawns()==lives;++i)tick();
    inv=world.soldierInventory();
    bf::demand(world.respawns()==lives+1&&inv&&inv->items().at(2)->firearms().ammo()==60&&
        inv->items().at(7)->firearms().ammo()==200&&inv->shells()==10,"Death retained the previous soldier's resources");
    bf::JeepLiveInput unowned;unowned.seat=6;tick(unowned);
    bf::demand(inv->selectedIndex()!=6,"Unacquired launcher carried across respawn");
    bool transferred=false;
    for(size_t m=0;m<world.modelCount();++m){
        if(world.modelDefinition(m).name!="cearmouredcar"&&world.modelDefinition(m).name!="cearmouredcar2")continue;
        auto& vehicle=world.dynamics(m);
        const auto entry=bf::vehicleEntryPoint(vehicle.graph,0);
        if(!entry||vehicle.removed()||vehicle.destroyed(0))continue;
        const int onFoot=inv->items().at(3)->firearms().ammo();
        soldier.relocateLiving(world.modelWorld(m,*entry));
        bf::JeepLiveInput use;use.use=true;tick(use);
        bf::demand(world.driving()&&world.drivenModel()==m,"Could not enter the original armoured car");
        const auto before=world.weaponShots();
        bf::JeepLiveInput fire;fire.fire=true;tick(fire);tick();
        bf::demand(world.weaponShots()==before+1&&inv->items().at(2)->firearms().ammo()==onFoot-1,
            "Armoured car gun did not debit its driver's bullet pool");
        for(unsigned i=0;i<90&&world.driving();++i)tick(use);
        if(world.driving())throw std::runtime_error("Could not exit armoured car: "+world.status());
        const int after=world.soldierInventory()->items().at(3)->firearms().ammo();
        if(after!=onFoot-1)throw std::runtime_error("Dismount changed the armoured-car ammunition balance from "+
            std::to_string(onFoot-1)+" to "+std::to_string(after));
        transferred=true;break;
    }
    bf::demand(transferred,"No usable CE armoured car for ammunition transfer");
    if(std::getenv("OPENBF42_AUDIT_CE_SPECIAL228")){
        auto acquire=[&](int slot){
            for(const auto& p:placements.placements){
                if(unsigned(placements.definitions[p.definition].resource)!=unsigned(16+slot))continue;
                const auto center=(p.bounds.minimum+p.bounds.maximum)*.5f;
                soldier.relocateLiving(bf::placementTransform({center.x,p.bounds.minimum.y+.9f,center.z},{}));
                world.updateMapCollectibles(soldier,1000.);
                if(placements.hidden(p.instance))return;
            }
        };
        // Team respawns can be on an elevated platform. Use the first authored
        // team point for this range so preceding scenarios cannot change it.
        const auto rangePoint=active->spawnCatalog.groups.at(world.playerState().team).points.front();
        const auto range=world.spawnWorld(active->spawnCatalog.points.at(rangePoint));
        placements.reset();acquire(8);soldier.relocateLiving(range);
        auto select=[&](int slot){
            bf::JeepLiveInput key;key.seat=slot;
            for(unsigned i=0;i<180&&inv->selectedIndex()!=slot;++i){tick(key);tick();}
            for(unsigned i=0;i<40;++i)tick();
            if(inv->selectedIndex()!=slot)throw std::runtime_error("Could not select CE special slot "+std::to_string(slot)+", selected "+std::to_string(inv->selectedIndex())+", health "+std::to_string(soldier.obstacleArmor()->hitpoints));
        };
        auto& projectiles=world.weaponProjectiles();
        const auto prior=projectiles.aiFired;
        struct Restore {decltype(projectiles.aiFired)& slot;decltype(prior) saved;~Restore(){slot=saved;}} restore{projectiles.aiFired,prior};
        uint64_t id=0;
        projectiles.aiFired=[&](const auto& shot){if(prior)prior(shot);id=shot.identity;};
        select(8);
        auto* armor=soldier.obstacleArmor();armor->heal(armor->maxHitpoints);
        const auto initial=armor->hitpoints;
        bf::demand(initial==100.f&&armor->maxHitpoints==100.f,"CE soldier must use the original 100-point health scale");
        bf::JeepLiveInput fire;fire.fire=true;tick(fire);
        bf::demand(id&&projectiles.objectPosition(id),"Gas canister did not enter the game world");
        auto follow=[&](float distance){
            const auto at=projectiles.objectPosition(id);
            bf::demand(bool(at),"Gas canister expired early");
            // Move the target along the terrain. Following the canister in Y
            // makes a real soldier accumulate falling velocity between shots.
            auto target=*at;
            target.x+=distance;
            target.y=active->terrain.heightAt(target.x,target.z)+.9f;
            bf::demand((simd_distance(target,*at)<10.f)==(distance<10.f),"Gas sample lies outside its intended test range");
            soldier.relocateLiving(bf::placementTransform(target,{}));tick();
        };
        for(unsigned i=0;i<26;++i)follow(2);
        bf::demand(armor->hitpoints==initial,"Gas hurt a soldier during its initial 36 ticks");
        // Gas pulses every eight source ticks. Their phase in the world clock
        // depends on earlier play. Check two independent pulses.
        unsigned pulses=0;
        for(unsigned i=0;i<25&&pulses<2;++i){
            const float before=armor->hitpoints;
            follow(2);
            if(armor->hitpoints==before)continue;
            bf::demand(before-armor->hitpoints==8.f,"Gas sample received damage other than its source pulse");
            ++pulses;
        }
        bf::demand(pulses==2,"Gas did not repeatedly damage the soldier in range");
        const auto injured=armor->hitpoints;
        std::vector<bf::ParticleSprite> sprites;
        auto camera=bf::originalRigidInverse(bf::viewMatrix(*projectiles.objectPosition(id)+bf::V3{0,2,-6},*projectiles.objectPosition(id)));
        world.appendImportedBlastSprites(sprites,camera);
        bf::demand(std::any_of(sprites.begin(),sprites.end(),[](const auto& s){
            return s.texture=="ceblast_smoke"&&s.additive&&s.uv[0].y==.625f&&s.color.x==0&&s.color.y==1&&s.color.z==0;
        }),"Gas released no green source-atlas particles");
        for(unsigned i=0;i<20;++i)follow(13);
        bf::demand(armor->hitpoints==injured,"Gas reached outside its ten-metre radius");
        for(const auto& p:placements.placements){
            const auto center=(p.bounds.minimum+p.bounds.maximum)*.5f;
            if(simd_distance(center.xz,projectiles.objectPosition(id)->xz)>60.f){
                soldier.relocateLiving(bf::placementTransform({center.x,p.bounds.minimum.y+.9f,center.z},{}));break;
            }
        }
        for(unsigned i=0;i<80;++i)tick();
        bf::demand(!projectiles.objectPosition(id),"Gas canister persisted past its original lifetime");
        std::cout<<"PASS CE gas canister delayed, emitted green particles, repeatedly caused "<<initial-injured
                 <<" damage in range, stopped outside ten metres and expired"<<std::endl;
        auto retreat=[&](bf::V3 away){
            for(const auto& p:placements.placements){
                const auto center=(p.bounds.minimum+p.bounds.maximum)*.5f;
                if(simd_distance_squared(center.xz,away.xz)>3600.f){
                    soldier.relocateLiving(bf::placementTransform({center.x,p.bounds.minimum.y+.9f,center.z},{}));return;
                }
            }
            throw std::runtime_error("No distant Fortress placement for thrown-item test");
        };
        const auto previousTimeout=projectiles.aiTimeout;
        Restore restoreTimeout{projectiles.aiTimeout,previousTimeout};
        uint64_t ended=0;
        projectiles.aiTimeout=[&](const auto& shot){if(previousTimeout)previousTimeout(shot);if(shot.identity==id)ended=id;};
        auto release=[&](int slot,unsigned minFrames,unsigned maxFrames){
            if(slot==1)acquire(1);
            soldier.relocateLiving(range);
            select(slot);
            id=ended=0;
            const auto quantity=inv->shells();
            tick(fire);
            bf::demand(!id&&inv->shells()==quantity-(slot==1?1:2),"Throw did not reserve ammunition before release");
            for(unsigned frame=1;!id&&frame<maxFrames;++frame){
                tick();
                if(frame<minFrames)bf::demand(!id,"Thrown body left the hand early");
            }
            bf::demand(id&&projectiles.objectPosition(id),"Thrown CE object was never released");
            retreat(*projectiles.objectPosition(id));
        };
        release(1,25,30);
        const auto priorBlast=world.vehicleExplosions();
        for(unsigned i=0;i<70;++i)tick();
        bf::demand(!ended&&projectiles.objectPosition(id),"Grenade detonated ahead of its fuse");
        for(unsigned i=0;i<10&&!ended;++i)tick();
        bf::demand(ended==id&&world.vehicleExplosions()>priorBlast,"Grenade reached its fuse without a blast");
        release(9,10,15);
        for(unsigned i=0;i<120;++i)tick();
        bf::demand(!ended&&projectiles.objectPosition(id),"Remote charge exploded before the plunger");
        const auto chargeBlast=world.vehicleExplosions();
        if(!inv->eaglePlunger()){
            bf::JeepLiveInput toggle;toggle.seat=9;tick(toggle);
            bf::demand(inv->eaglePlunger(),"Reselecting dynamite did not raise its plunger");
        }
        for(unsigned i=0;i<32;++i)tick();
        tick(fire);
        for(unsigned i=0;i<11;++i)tick();
        bf::demand(!ended,"Remote charge did not wait for the plunger animation");
        for(unsigned i=0;i<8&&!ended;++i)tick();
        bf::demand(ended==id&&world.vehicleExplosions()>chargeBlast,"Plunger failed to detonate the placed charge");
        std::cout<<"PASS CE grenade and live charge left the hand on schedule, waited for fuse/plunger, and exploded"<<std::endl;
        soldier.relocateLiving(range);
        select(7);
        for(unsigned i=0;i<7;++i)tick(fire);
        sprites.clear();world.appendImportedBlastSprites(sprites,soldier.cameraWorld());
        bf::demand(std::any_of(sprites.begin(),sprites.end(),[](const auto& s){
            return s.texture=="ceblast_smoke"&&s.color.x>0&&s.color.w>0;
        }),"Held flamethrower produced no advancing flame sprites");
        std::cout<<"PASS CE handheld flamethrower emitted its animated source atlas"<<std::endl;
        bf::RespawnPlayer opponent;opponent.id=127;opponent.team=3-world.playerState().team;
        world.registerUnspawnedPlayer(opponent);
        const auto& gun=inv->selectedItem()->firearms().definition();
        const auto& round=active->weaponCatalog.projectiles.at(bf::canonical(gun.projectile));
        armor=soldier.obstacleArmor();armor->heal(armor->maxHitpoints);
        const float unburned=armor->hitpoints;
        for(unsigned i=0;i<12;++i){
            const auto at=soldier.state().object.worldPosition();
            bf::VehicleWeaponShot incoming;incoming.weapon=gun.name;incoming.projectile=gun.projectile;
            incoming.world=bf::placementTransform(at+bf::V3{0,.6f,-2.3f},{});
            incoming.velocity=bf::V3{0,0,gun.velocity};
            const double now=double(world.frames())/30.;
            projectiles.spawn(round,incoming,nullptr,now,now,{},opponent.id);
            tick();
        }
        const float afterBurst=armor->hitpoints;
        for(unsigned i=0;i<35;++i){
            const auto before=armor->hitpoints;tick();
            bf::demand(before==armor->hitpoints||before-armor->hitpoints==1.f,"Incorrect CE flame damage per tick");
        }
        bf::demand(armor->lastHitPlayer==opponent.id&&armor->hitpoints<afterBurst&&
            afterBurst<=unburned&&afterBurst-armor->hitpoints<=6,"Incoming CE flame projectile failed to ignite an opposing soldier");
        std::cout<<"PASS CE opposing flame projectile ignited the soldier and continued dealing "
                 <<afterBurst-armor->hitpoints<<" damage after firing stopped"<<std::endl;
    }
    std::cout<<"PASS CE Fortress collected five weapons, selected/fired all ten, rendered both views, and reset equipment at respawn"<<std::endl;
    std::cout<<"PASS CE armoured-car driver spent one rifle/pistol bullet and retained the balance on dismount"<<std::endl;
}
