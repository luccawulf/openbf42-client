// SPDX-License-Identifier: GPL-3.0-or-later
// Included by the hosted weapon owner. Both vehicle input and projectile
// contacts go through the same client world as ordinary mounted firearms.
void eagleWeaponInput(Mount& mount,const JeepLiveInput& in,bool occupied) {
    auto& state=mount.eagle;
    const auto& definition=mount.state.definition();
    const auto profile=*definition.eagleMount;
    auto& body=*world.bodies[mount.model];
    auto& graph=body.graph;
    if(body.removed()||body.destroyed(0)){state.pending={};return;}
    const bool car=profile.kind==EagleMountKind::CarGun;
    const bool aa=profile.kind==EagleMountKind::StationaryAA;
    const bool twin=car||aa;
    const bool scoutGun=profile.kind==EagleMountKind::ScoutGun;
    const bool bomberGun=profile.kind==EagleMountKind::BomberGun;
    const bool rearGun=profile.kind==EagleMountKind::RearGun;
    const bool rocket=profile.kind==EagleMountKind::HeliRocket;
    const bool scoutBomb=profile.kind==EagleMountKind::ScoutBomb;
    auto* pilot=occupied?&world.localPlayerOwner():nullptr;
    auto* kit=pilot?pilot->hand.inventory.get():nullptr;
    if(occupied&&!kit)return;
    if(!occupied&&!state.pending[0]&&!state.pending[1]&&!(twin&&state.rig&&(state.recoil[0]||state.recoil[1])))return;
    const uint64_t previous=world.ticks*91ull/75ull;
    const uint64_t end=(world.ticks+1ull)*91ull/75ull;
    auto node=[&](const char* suffix){return graph.model.find(graph.model.name+suffix);};
    uint64_t activeTick=0;
    auto launch=[&](size_t nodeIndex,V3 offset,bool audible,bool bomb){
        const auto basis=graph.nodes[nodeIndex]->object.worldTransform();
        VehicleWeaponShot shot;
        shot.weapon=definition.name;shot.projectile=definition.projectile;shot.damageTemplate=graph.model.name;
        shot.world=basis;shot.world.columns[3]=simd_mul(basis,simd::float4{offset.x,offset.y,offset.z,1});
        shot.barrelWorld=shot.world;
        if(aa)shot.world.columns[3]+=basis.columns[2]*3.f;
        if(!definition.visibleDummyModel.nodes.empty()&&shot.world.columns[3].y>=world.terrain.waterLevelAt(shot.world.columns[3].x,shot.world.columns[3].z)){
            state.flashes.erase(std::remove_if(state.flashes.begin(),state.flashes.end(),[&](auto& f){return f.end<=activeTick;}),state.flashes.end());
            state.flashes.push_back({nodeIndex,offset,activeTick+4});
        }
        shot.velocity=body.body.linear.velocity+(bomb?V3{0,0,0}:basis.columns[2].xyz*profile.speed);
        projectiles.spawn(catalog.projectiles.at(shot.projectile),shot,nullptr,timer(),simulationTime(),mount.owner,state.player);
        if(pilot)pilot->recordWeaponShot(definition);
        ++shots;
        if(audible&&world.weaponSound&&!definition.soundScripts.empty()){
            GameplaySoundEvent e;e.owner=mount.owner;e.performance=definition.soundScripts.front();e.patches={0};
            e.pose=shot.world;e.position=shot.world.columns[3].xyz;world.weaponSound(e);
        }
    };
    // 474cc9..474cec and 474dc1..474de6 transfer the occupant's stores.
    // Retain the mount's last value for a scheduled callback after dismount.
    if(kit){state.shells=kit->shells();state.player=pilot->player.id;}
    auto spendShells=[&](unsigned count){
        if(count>state.shells||(kit&&!kit->spendShells(count)))return false;
        state.shells-=count;return true;
    };
    for(uint64_t tick=previous+1;tick<=end;++tick){
        activeTick=tick;
        if((twin||rearGun)&&occupied&&!in.freeLook){
            if(!state.rig){
                const auto station=graph.modelIndex.controlOwner(mount.node).value();
                const auto& prefix=graph.model.nodes[station].name;
                auto part=[&](const char* suffix){return graph.model.find(prefix+suffix);};
                state.rig=std::array<size_t,4>{part("turret"),part("holder"),
                    part(twin?"barrell":"leftbarrel"),part(twin?"barrelr":"rightbarrel")};
            }
            const auto rig=*state.rig;
            state.yaw=std::remainder(state.yaw+in.soldier.mouseX*.6f,2.f*float(M_PI));
            const float current=std::sin(state.pitch);
            const float target=std::clamp(current-in.soldier.mouseY*.2f,twin?-.2f:-.9f,twin?.8f:0.f);
            state.pitch+=target-current;
            auto set=[&](size_t i,float radians,V3 axis){
                auto& part=graph.nodes[i]->object;
                part.relative=simd_mul(graph.model.nodes[i].relative,simd_matrix4x4(simd_quaternion(radians,axis)));
                part.updatePoseFlags(0x00500020);
            };
            set(rig[0],state.yaw,V3{0,1,0});set(rig[1],-state.pitch,V3{1,0,0});
        }
        auto positionBarrel=[&](size_t side){
            const float phase=float(state.recoil[side])/float(profile.interval*2);
            const float retreat=phase<=.2f?phase*4.f:(1.f-phase)*1.25f;
            auto& barrel=graph.nodes[(*state.rig)[2+side]]->object;
            barrel.relative.columns[3]=aa?simd::float4{side?.2f:-.2f,.6f,.3f-1.5f*retreat,1}:
                simd::float4{side?.1f:-.1f,0,.5f*(1.f-retreat),1};
            barrel.updatePoseFlags(0x00500020);
        };
        if(twin&&state.rig){
            for(size_t side=0;side<state.recoil.size();++side){
                auto& count=state.recoil[side];
                if(count&&++count>=unsigned(profile.interval*2))count=0;
                positionBarrel(side);
            }
        }
        if(rearGun||rocket){
            if(!occupied||!in.fire||tick<state.nextGun)continue;
            if(rocket&&!spendShells(1))continue;
            state.nextGun=tick+profile.interval;
            if(rocket){
                launch(0,V3{state.otherBarrel?-1.f:1.f,0,2},true,false);
            }else{
                const auto station=graph.modelIndex.controlOwner(mount.node).value();
                const auto barrel=graph.model.find(graph.model.nodes[station].name+(state.otherBarrel?"rightbarrel":"leftbarrel"));
                launch(barrel,V3{0,0,.9f},true,false);
            }
            state.otherBarrel=!state.otherBarrel;
            continue;
        }
        if(twin||scoutGun||bomberGun){
            if(!occupied||!in.fire||tick<state.nextGun)continue;
            const auto& items=kit->items();
            const auto bullets=std::find_if(items.begin(),items.end(),[](const auto& pair){
                return pair.second->definition().startingLooseRounds.has_value();
            });
            if(!aa&&(bullets==items.end()||!bullets->second->firearms().spendLooseRound()))continue;
            state.nextGun=tick+profile.interval;
            if(twin){
                if(!state.rig)state.rig=std::array<size_t,4>{node("turret"),node("holder"),node("barrell"),node("barrelr")};
                const auto barrel=(*state.rig)[state.otherBarrel?3:2];
                launch(barrel,V3{0,0,aa?4.5f:.6f},true,false);
                ++state.recoil[state.otherBarrel];positionBarrel(state.otherBarrel);
                state.otherBarrel=!state.otherBarrel;
            }else if(scoutGun){
                launch(0,V3{0,1.425f,1.2f},true,false);
                launch(0,V3{0,.5f,2.2f},false,false);
            }else launch(0,V3{0,.9f,3.8f},true,false);
            continue;
        }
        for(auto& due:state.pending){
            if(due&&tick>=due){
                due=0;
                if(spendShells(1)){
                    launch(0,V3{0,-1,0},true,true);
                    state.lastBomb=tick;
                }
            }
        }
        const auto* armor=body.armorFor(0);
        if(!occupied||!in.altFire||!armor||armor->hitpoints<armor->maxHitpoints*.2f)continue;
        if(scoutBomb){
            if(tick-state.lastBomb<110||!spendShells(1))continue;
            state.lastBomb=tick;launch(0,V3{0,-1,0},true,true);
            state.pending={tick+6,tick+14};
        }else{
            if(tick-state.lastBomb<37||!spendShells(2))continue;
            state.lastBomb=tick;launch(0,V3{4,-1,0},true,true);
            launch(0,V3{-4,-1,0},true,true);
        }
    }
}

void eagleImpact(const EagleWeaponMount& profile,ObjectNode& source,const PointProjectileHit& hit,
                 SoldierPreview* soldier,VehicleDynamics* target,const DamageAttribution& attribution){
    const auto position=hit.point;
    const bool bomb=profile.kind==EagleMountKind::ScoutBomb||profile.kind==EagleMountKind::BomberBomb||profile.kind==EagleMountKind::HeliRocket;
    if(!bomb){
        if(soldier&&!soldier->removed())world.damageSoldier(*soldier,profile.damage,position,attribution);
        else if(target&&!target->removed())world.damageVehicle(*target,0,profile.damage,position,attribution);
        return;
    }
    ++world.explosions;
    CollisionTraversalContext context;
    auto power=[&](ObjectNode& object){
        // 4360..4368: sphere-corrected squared distance (including the
        // multiplayer radius cap), followed by a linear falloff.
        const float radius=std::min(15.f,object.boundingRadius(context));
        const float distance=std::sqrt(std::max(0.f,simd_distance_squared(object.worldPosition(),position)-radius*radius));
        return profile.damage*std::max(0.f,1.f-distance/12.f);
    };
    for(const auto& owner:world.playerOwners_.records()){
        auto* person=owner->soldier();
        if(!person||person->seated()||person->removed()||person->dead())continue;
        const float amount=power(person->state().object);
        if(amount>0)world.damageSoldier(*person,amount,position,attribution);
    }
    // Applying damage can enqueue a wreck/spawner. Only visit the roots
    // present at detonation, keeping the owning objects alive in the world.
    const auto roots=world.bodies.size();
    for(size_t i=0;i<roots;++i){
        auto& body=*world.bodies[i];
        if(body.removed()||body.destroyed(0)||!body.armorFor(0))continue;
        const float amount=power(body.graph.nodes.front()->object);
        if(amount>0)world.damageVehicle(body,0,amount,position,attribution);
    }
    (void)source;
}
