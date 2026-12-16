// SPDX-License-Identifier: GPL-3.0-or-later
if(const char* check=std::getenv("OPENBF42_AUDIT_BERLIN_VISUALS")){
    auto& world=*active->jeepWorld;
    auto& human=*active->physicsPreview;
    auto* bots=active->wakeRoster.get();
    auto step=[&](bf::JeepLiveInput input={}){
        [active updateSoldierModels];
        world.step(human,input);
        if(bots){bots->updateDisplayFrame(1.f/30);[active updateWakeRosterVisuals];}
        world.finishCameraFrame(1.f/30);
        human.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        if(bots)bots->finishDisplayFrame(1.f/30);
    };
    size_t tank=0;
    while(tank<world.modelCount()&&bf::canonical(world.modelDefinition(tank).name)!="t34")++tank;
    bf::demand(tank<world.modelCount(),"Berlin T-34 placement missing");
    const auto target=world.modelWorld(tank,0).columns[3].xyz;
    const auto& terrain=active->terrain;
    auto capture=[&](NSString* suffix){
        auto file=[output.stringByDeletingPathExtension stringByAppendingString:suffix];
        [active snapshot:file width:960 height:640 worldOnly:YES];return file;
    };
    if(std::string(check)=="water"){
        auto compareWater=[&](NSString* scene){
            auto shown=capture([scene stringByAppendingString:@".png"]);
            std::vector<bool> enabled;
            for(auto& cell:active->waterSurface.cells){enabled.push_back(cell.visible);cell.visible=false;}
            auto hidden=capture([scene stringByAppendingString:@"-without-water.png"]);
            for(size_t n=0;n<enabled.size();++n)active->waterSurface.cells[n].visible=enabled[n];
            return presentationPixelDifference(shown,hidden,2);
        };
        auto pose=human.state().object.worldTransform();
        auto& p=pose.columns[3];p.xyz=target+bf::V3{6,0,2};
        p.y=terrain.facetedCollisionSurfaceAt(p.x,p.z).height+.2f;
        human.relocateLiving(pose);bf::demand(world.suicide(human),"Could not start the death camera");
        for(int n=0;n<85&&world.deathCameraActive();++n)step();
        bf::demand(world.deathCameraActive(),"Berlin camera must be observing the corpse");
        const auto dry=compareWater(@"-death");
        std::cout<<"Berlin dry street changed "<<dry<<" pixels (elevation "<<p.y<<", water "<<terrain.waterLevel<<")"<<std::endl;
        bf::demand(dry<20,"Water drew over the dry street in the death camera");
        bool found=false;unsigned attempts=0;
        for(float x=32;!found&&attempts<8&&x<terrain.worldSize;x+=16)for(float z=32;!found&&attempts<8&&z<terrain.worldSize;z+=16){
            const auto sea=terrain.waterLevel;
            if(terrain.facetedCollisionSurfaceAt(x,z).height>sea-3)continue;
            active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix({x,sea+5,z-3},{x,sea,z}));
            ++attempts;const auto wet=compareWater(@"-open-water");
            if(wet>1000){found=true;std::cout<<"Berlin open water changed "<<wet<<" pixels"<<std::endl;}
        }
        active->snapshotCamera.reset();bf::demand(found,"Natural water was missing in Berlin");
    }else{
        bf::demand(std::string(check)=="rocket","Unknown Berlin visual check");
        std::string kitName,weaponName;int slot=0;
        for(const auto& [id,row]:active->kitProfile.teams.at(world.playerState().team)){
            const auto& kit=active->soldierInventoryCatalog.kits.at(bf::canonical(row.objectTemplate));
            for(const auto& [index,name]:kit.items){
                const auto key=bf::canonical(name);
                if(key=="bazooka"||key=="panzershreck"){kitName=kit.name;weaponName=key;slot=index;break;}
            }
            if(slot)break;
        }
        bf::demand(slot,"Could not find team's launcher");world.chooseSoldierKit(kitName);
        bf::JeepLiveInput equip;equip.seat=slot;step(equip);for(int n=0;n<70;++n)step();
        auto* item=world.soldierInventory()->selectedItem();
        bf::demand(item&&bf::canonical(item->definition().name)==weaponName,"Could not equip launcher");
        const auto type=bf::canonical(item->firearms().definition().projectile);
        auto ahead=human.cameraObjectWorld().columns[2].xyz;ahead.y=0;ahead=simd_normalize(ahead);
        const auto aim=ahead*20.f-bf::V3{0,14,0};
        for(int n=0;n<45;++n){
            const auto camera=human.cameraObjectWorld();
            bf::JeepLiveInput input;
            const float error=std::atan2(simd_dot(camera.columns[1].xyz,aim),simd_dot(camera.columns[2].xyz,aim));
            input.soldier.mouseY=std::clamp(-error*15.f,-1.f,1.f);step(input);
        }
        auto pose=human.state().object.worldTransform();pose.columns[3].xyz=target-aim;
        human.relocateLiving(pose);human.inheritVehicleExitVelocity({0,0,0});[active updateSoldierModels];
        const auto camera=human.cameraObjectWorld();const auto origin=camera.columns[3].xyz;
        const auto mid=(origin+target)*.5f;
        const auto hp=world.dynamics(tank).armorFor(0)->hitpoints;
        const auto shots=world.weaponShots();
        bf::JeepLiveInput fire;fire.fire=fire.soldier.fire=true;
        float drop=0;size_t matches=0,smokePixels=0;uint64_t rocket=0;
        for(int n=0;n<25;++n){
            step(n==0?fire:bf::JeepLiveInput{});
            for(const auto& projectile:world.projectileVisuals(true)){
                if(bf::canonical(projectile.projectile)!=type)continue;
                const auto p=projectile.world.columns[3].xyz;
                if(!rocket&&simd_distance(p,origin)<3)rocket=projectile.owner;
                if(projectile.owner!=rocket)continue;
                const auto child=bf::projectileChildEffectOwner(rocket,0);
                auto found=active->projectileEffects.find(child);
                bf::demand(found!=active->projectileEffects.end()&&found->second.name=="e_rocketfume","Missing live launcher exhaust");
                const auto v=active->weaponParticleVelocities.at(found->second.particle);
                bf::demand(v.y<-20&&projectile.world.columns[2].y<-.5f,"Rocket model or smoke source went level");
                ++matches;drop=std::max(drop,origin.y-p.y);
            }
            if(n==8){
                capture(@"-first-person.png");
                // A short series of viewpoints keeps the shot visible between
                // the buildings. Each pair draws exactly the same game state.
                for(float offset:{-7.f,4.f,-3.f,2.f}){
                    active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(mid+camera.columns[0].xyz*offset,mid));
                    auto visible=capture(@"-shot.png");
                    auto particles=std::move(active->particles);
                    auto hidden=capture(@"-without-smoke.png");active->particles=std::move(particles);
                    smokePixels=presentationPixelDifference(visible,hidden,2);
                    if(smokePixels>50){
                        float leastDrop=1000,mostDrop=0;
                        for(const auto& sprite:active->particles->sprites(*active->snapshotCamera)){
                            if(sprite.texture!="texture/e_muzs1_i"||simd_distance(sprite.center,mid)>13.f)continue;
                            const auto d=origin-sprite.center;
                            if(simd_length(simd_cross(d,simd_normalize(aim)))>1.f)continue;
                            leastDrop=std::min(leastDrop,d.y);mostDrop=std::max(mostDrop,d.y);
                        }
                        bf::demand(mostDrop-leastDrop>5.f,"Visible exhaust did not descend along the shot");
                        break;
                    }
                }
                active->snapshotCamera.reset();
            }
        }
        const auto damage=hp-world.dynamics(tank).armorFor(0)->hitpoints;
        std::cout<<"Berlin downhill shot: "<<matches<<" frames, model drop "<<drop<<" m, smoke pixels "<<smokePixels<<", T-34 damage "<<damage<<std::endl;
        bf::demand(world.weaponShots()>shots&&matches>8&&drop>10&&smokePixels>50&&damage>0,"Downhill visual or impact mismatch");
    }
}
