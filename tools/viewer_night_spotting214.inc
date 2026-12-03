// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_NIGHT_SPOTTING")){
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;auto& bots=*active->wakeRoster;
    auto step=[&](bf::JeepLiveInput in={}){
        world.step(soldier,in);bots.updateDisplayFrame(1.f/30);bots.finishDisplayFrame(1.f/30);
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    for(unsigned frame=0;frame<35;++frame)step();
    for(size_t i=0;i<world.modelCount()&&!world.driving();++i){
        auto& vehicle=world.dynamics(i);
        auto mount=active->night->mounts.find(bf::canonical(world.modelDefinition(i).name));
        if(mount==active->night->mounts.end()||mount->second.lenses.empty()||vehicle.removed()||vehicle.destroyed(0))continue;
        const auto entry=bf::vehicleEntryPoint(vehicle.graph,0);if(!entry)continue;
        soldier.state().object.setPhysicsPosition(vehicle.graph.nodes[*entry]->object.worldPosition());
        bf::JeepLiveInput use;use.use=true;step(use);step();
        if(!world.driving())for(unsigned frame=0;frame<35;++frame)step();
    }
    auto* lamp=[active nightLampVehicle];bf::demand(lamp,"Night sight test did not enter a vehicle");
    if(!lamp->vehicleLamps.value())[active toggleNightVehicleLights:YES];
    [active updateWakeRosterVisuals];[active updateSoldierModels];active->spawnMenu.visible=false;
    auto picture=[&](const char* label){
        auto file=[output.stringByDeletingPathExtension stringByAppendingFormat:@"-%s.png",label];
        active->nameTagElapsed=.15f;[active snapshot:file width:960 height:640 worldOnly:NO];return active->nameTagDrawCount;
    };
    std::array<bool,3> verified{};
    for(size_t i=0;i<bots.botCount();++i){
        auto& bot=bots.bot(i);const auto side=bot.player.team;
        if(verified.at(side)||!bot.player.alive||!bot.soldier()||bot.soldier()->seated()||!bot.controlledObject())continue;
        auto& target=*bot.controlledObject();const auto p=target.worldPosition();
        auto eye=p+bf::V3{3,1.5f,-5};
        auto aim=[&](bf::V3 delta){
            active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,p+delta));
            auto* hit=world.weaponProjectiles().nameTagTarget(*active->snapshotCamera,active->nameTagRanges.aim);
            return hit?&hit->root():nullptr;
        };
        bf::V3 center{},away{};bool found=false;
        for(int a=0;a<8&&!found;++a){
            float angle=a*3.14159265f/4;
            eye=p+bf::V3{4*std::cos(angle),1.9f,4*std::sin(angle)};
            away={-2*std::sin(angle),2.8f,2*std::cos(angle)};
            for(float h:{.4f,.8f,1.2f}){
                center={0,h,0};
                if(aim(center)==&target.root()&&aim(away)!=&target.root()){found=true;break;}
            }
        }
        if(!found)continue;
        [active toggleNightVehicleLights:YES];bf::demand(!lamp->vehicleLamps.value(),"Lights were left on");
        active->nameTags={};bf::demand(picture("tags-dark-offaxis")==0,"Off-axis name was visible with lights off");
        aim(center);bf::demand(picture("tags-dark-aimed")>0,"Aimed name was hidden with lights off");
        aim(away);bf::demand(picture("tags-dark-away")==0,"Name lingered after moving aim away");
        [active toggleNightVehicleLights:YES];active->nameTags={};
        if(side==world.playerState().team)bf::demand(picture("tags-lit-friendly")>0,"Lights did not restore nearby friendly names");
        verified.at(side)=true;if(verified[1]&&verified[2])break;
    }
    bf::demand(verified[1]&&verified[2],"Need an aimed soldier from each side");
    active->snapshotCamera.reset();
    // Stage the same opposing bots on flat open desert in both passes. Only the light switch
    // changes; acquisition is recorded from their normal server vision memory.
    const auto& terrain=active->terrain;const float center=terrain.worldSize*.5f;
    bf::V3 target{};float best=INFINITY;
    for(float x=center-300;x<=center+300;x+=40)for(float z=center-300;z<=center+300;z+=40){
        auto y=terrain.heightAt(x,z);float score=0;
        for(int n=0;n<12;++n){auto a=n*3.14159265f/6;for(float r:{45.f,90.f})
            score=std::max(score,std::abs(terrain.heightAt(x+r*std::cos(a),z+r*std::sin(a))-y));}
        for(const auto& obj:active->scene.objects)if(simd_distance(obj.world.columns[3].xz,bf::V2{x,z})<110){score+=30;break;}
        if(score<best){best=score;target={x,y+1.55f,z};}
    }
    [active toggleNightVehicleLights:YES];
    const bool infantry=std::getenv("OPENBF42_AUDIT_TORCH_SPOTTING")!=nullptr;
    auto* subject=lamp;
    if(infantry){
        for(unsigned n=0;n<32;++n)step();
        bf::JeepLiveInput leave;leave.use=true;step(leave);step();
        subject=[active nightSoldier];bf::demand(subject&&!subject->shoulderTorch,"Expected an unlit soldier on foot");
        subject->setPhysicsPosition(target);
    }else{
        auto& vehicle=world.dynamics(*world.drivenModel());
        lamp->setPhysicsPosition(target);vehicle.body.linear.position=target;
    }
    std::vector<size_t> observers;
    for(size_t i=0;i<bots.botCount();++i){
        auto& bot=bots.bot(i);
        if(bot.player.alive&&bot.player.team!=world.playerState().team&&bot.soldier()&&!bot.soldier()->seated()&&!bots.botObservation(i).seenLocalControlled)
            observers.push_back(i);
    }
    bf::demand(!observers.empty(),"No fresh opposing observer");
    auto spotted=[&](unsigned ticks){
        for(unsigned frame=0;frame<ticks;++frame){
            for(auto index:observers){
                auto& bot=bots.bot(index);
                if(!bot.player.alive||!bot.soldier()||bot.soldier()->seated())continue;
                auto& root=bot.soldier()->state().object;
                auto ahead=root.worldTransform().columns[2].xyz;ahead.y=0;
                auto p=subject->worldPosition()-simd_normalize(ahead)*90;
                p.y=terrain.facetedCollisionSurfaceAt(p.x,p.z).height+.12f;
                root.setPhysicsPosition(p);
            }
            step();
            for(auto index:observers)if(bots.botObservation(index).seenLocalControlled)return true;
        }
        return false;
    };
    bf::demand(!spotted(100),"Bot acquired the dark target from 90 m");
    if(infantry){
        [active nightTap:200];[active settleNightTap:201];bf::demand(subject->shoulderTorch,"Shoulder torch did not turn on");
    }else [active toggleNightVehicleLights:YES];
    bf::demand(spotted(400),"Bot did not acquire the illuminated target from 90 m");
    std::cout<<"PASS opposing server bot acquired the lit "<<(infantry?"soldier":"tank")<<" at 90 m after failing to see it in darkness"<<std::endl;
    std::cout<<"PASS co-op name tags with vehicle lights on/off, both teams and lost aim"<<std::endl;
}
