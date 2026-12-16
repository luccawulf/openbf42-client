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
    const bool airshipGun=profile.kind==EagleMountKind::AirshipGun;
    const bool aa=airshipGun||profile.kind==EagleMountKind::StationaryAA;
    const bool bunker=profile.kind==EagleMountKind::BunkerGun;
    const bool fieldGun=profile.kind==EagleMountKind::FieldGun;
    const bool flame=profile.kind==EagleMountKind::Flame;
    const bool tankGun=profile.kind==EagleMountKind::TankGun||flame;
    const bool shipGun=profile.kind==EagleMountKind::ShipGun;
    const bool cannon=fieldGun||tankGun||shipGun;
    const bool twin=car||aa;
    const bool scoutGun=profile.kind==EagleMountKind::ScoutGun;
    const bool bomberGun=profile.kind==EagleMountKind::BomberGun;
    const bool rearGun=profile.kind==EagleMountKind::RearGun;
    const bool rocket=profile.kind==EagleMountKind::HeliRocket;
    const bool scoutBomb=profile.kind==EagleMountKind::ScoutBomb;
    auto* pilot=occupied?&world.localPlayerOwner():nullptr;
    auto* kit=pilot?pilot->hand.inventory.get():nullptr;
    if(occupied&&!kit)return;
    if(!occupied&&!state.pending[0]&&!state.pending[1]&&!((twin||rearGun)&&state.rig&&(state.recoil[0]||state.recoil[1]))&&!((cannon||bunker)&&state.recoil[0]))return;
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
        if(aa||bunker)shot.world.columns[3]+=basis.columns[2]*3.f;
        // Both 435900 and 44ea20 test the 250 m observer range at the holder.
        auto* listener=world.localPlayerOwner().soldier();
        if(!definition.visibleDummyModel.nodes.empty()&&listener&&
           simd_distance_squared(basis.columns[3].xyz,world.playerCamera(*listener).columns[3].xyz)<=250.f*250.f){
            state.flashes.erase(std::remove_if(state.flashes.begin(),state.flashes.end(),[&](auto& f){return f.end<=activeTick;}),state.flashes.end());
            state.flashes.push_back({nodeIndex,offset,activeTick+(cannon?36:4),!cannon});
            // 435b0a also attaches a three-tick StFlar1 billboard to the firearm.
            if(!cannon)eagleMuzzleFlares.push_back({mount.model,nodeIndex,offset,activeTick+3});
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
        if(bunker){
            const auto turret=node("turret"),holder=node("holder"),barrel=node("barrel");
            if(occupied&&!in.freeLook){
                state.yaw=std::clamp(state.yaw+.6f*in.soldier.mouseX,-2.6f,2.6f);
                state.pitch=std::clamp(state.pitch-.2f*in.soldier.mouseY,-.2f,.1f);
                for(auto [index,angle,axis]:{std::tuple{turret,state.yaw,V3{0,1,0}},
                                            std::tuple{holder,-state.pitch,V3{1,0,0}}}){
                    auto& pivot=graph.nodes[index]->object;
                    pivot.relative=simd_mul(graph.model.nodes[index].relative,simd_matrix4x4(simd_quaternion(angle,axis)));
                    pivot.updatePoseFlags(0x00500020);
                }
            }
            auto& recoil=state.recoil[0];
            if(recoil&&++recoil>=unsigned(profile.interval))recoil=0;
            if(occupied&&in.fire&&tick>=state.nextGun){
                state.nextGun=tick+profile.interval;
                recoil=1;
                launch(barrel,V3{0,0,.55f},true,false);
            }
            const float phase=float(recoil)/profile.interval;
            const float retreat=phase<=.2f?phase*4.f:(1.f-phase)*1.25f;
            auto& tube=graph.nodes[barrel]->object;
            tube.relative.columns[3]=graph.model.nodes[barrel].relative.columns[3];
            tube.relative.columns[3].z-=.2f*retreat;
            tube.updatePoseFlags(0x00500020);
            continue;
        }
        if(cannon){
            const auto station=graph.modelIndex.controlOwner(mount.node).value();
            const auto& name=graph.model.nodes[station].name;
            const auto turret=graph.model.find(name+"turret"),holder=graph.model.find(name+"holder"),barrel=graph.model.find(name+"barrel");
            auto aim=[&]{
                for(auto [index,angle,axis]:{std::tuple{turret,state.yaw,V3{0,1,0}},
                                            std::tuple{holder,-state.pitch,V3{1,0,0}}}){
                    auto& part=graph.nodes[index]->object;
                    part.relative=simd_mul(graph.model.nodes[index].relative,simd_matrix4x4(simd_quaternion(angle,axis)));
                    part.updatePoseFlags(0x00500020);
                }
            };
            if(occupied&&!in.freeLook){
                const float horizontal=in.soldier.mouseX;
                const float azimuth=horizontal*(shipGun?.06868132f:tankGun?.3f:std::abs(horizontal));
                if(!shipGun||std::cos(state.yaw)*std::cos(state.pitch)>-.6f||azimuth*state.yaw<=0)
                    state.yaw=std::remainder(state.yaw+azimuth,2.f*float(M_PI));
                const float vertical=-in.soldier.mouseY;
                const float elevation=std::sin(state.pitch);
                if(tankGun)state.pitch+=std::clamp(elevation+vertical*.2f,-.1f,.8f)-elevation;
                else if(!((elevation>.6f&&vertical>0)||(elevation<-.2f&&vertical<0)))state.pitch+=vertical*.06868132f;
                aim();
            }
            if(flame){
                // 41bcf6 checks the shell store but 41bd27 debits gas. Keep
                // the initiating soldier's pools, including a dry shell gate.
                if(occupied&&in.fire&&kit&&kit->shells()>0){
                    (void)kit->consumeEagleGas(1);
                    const auto pose=graph.nodes[barrel]->object.worldTransform();
                    const V3 point=pose.columns[3].xyz+pose.columns[2].xyz*profile.muzzleOffset;
                    const V3 speed=(body.body.linear.velocity+pose.columns[2].xyz*profile.speed)/3.64f;
                    eagleSmoke.push_back({tick,tick,point,speed,ce::RocketSmoke::Kind::Flame});
                    if(tick&1)launch(barrel,V3{0,0,profile.muzzleOffset},false,false);
                }
                continue;
            }
            auto& counter=state.recoil[0];
            if(counter&&++counter>=unsigned(profile.interval))counter=0;
            if(occupied&&in.fire&&tick>=state.nextGun&&(!tankGun||spendShells(1))){
                state.nextGun=tick+profile.interval;
                counter=1;
                if(fieldGun)state.pending={tick+7,tick+18};
                launch(barrel,V3{0,0,fieldGun?2.f:profile.muzzleOffset},true,false);
                if(!fieldGun){
                    if(auto* vehicle=dynamic_cast<PassiveVehiclePhysics*>(&body))
                        vehicle->recoilImportedCannon(graph.nodes[barrel]->object.worldTransform().columns[2].xyz);
                }
            }
            for(size_t shot=0;shot<state.pending.size();++shot){
                if(state.pending[shot]&&tick>=state.pending[shot]){
                    state.pending[shot]=0;
                    state.yaw+=shot?-.02f:.01f;state.pitch-=.01f;
                    aim();
                    launch(barrel,V3{0,0,2},true,false);
                }
            }
            if(fieldGun||profile.barrelRecoil>0){
                const float phase=std::min(1.f,(fieldGun?3.f:1.f)*counter/profile.interval);
                const float retreat=phase<=.2f?phase*4.f:(1.f-phase)*1.25f;
                auto& tube=graph.nodes[barrel]->object;
                const auto acquired=graph.model.nodes[barrel].relative.columns[3];
                tube.relative.columns[3]={0,acquired.y,acquired.z-(fieldGun?1.5f:profile.barrelRecoil)*retreat,1};
                tube.updatePoseFlags(0x00500020);
            }
            continue;
        }
        if((twin||rearGun)&&occupied){
            if(!state.rig){
                const auto station=graph.modelIndex.controlOwner(mount.node).value();
                const auto& prefix=graph.model.nodes[station].name;
                auto part=[&](const char* suffix){return graph.model.find(prefix+suffix);};
                state.rig=std::array<size_t,4>{part("turret"),part("holder"),
                    part(twin?"barrell":"leftbarrel"),part(twin?"barrelr":"rightbarrel")};
            }
        }
        if((twin||rearGun)&&occupied&&!in.freeLook){
            const auto rig=*state.rig;
            state.yaw=std::remainder(state.yaw+in.soldier.mouseX*.6f,2.f*float(M_PI));
            const float current=std::sin(state.pitch);
            const float lower=airshipGun||rearGun?-.9f:-.2f;
            const float upper=airshipGun?.2f:rearGun?0.f:.8f;
            const float target=std::clamp(current-in.soldier.mouseY*.2f,lower,upper);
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
                simd::float4{side?.1f:-.1f,0,.5f-(rearGun?.25f:.5f)*retreat,1};
            barrel.updatePoseFlags(0x00500020);
        };
        if((twin||rearGun)&&state.rig){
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
                const auto barrel=(*state.rig)[2+state.otherBarrel];
                launch(barrel,V3{0,0,.9f},true,false);
                ++state.recoil[state.otherBarrel];positionBarrel(state.otherBarrel);
            }
            state.otherBarrel=!state.otherBarrel;
            continue;
        }
        if(twin||scoutGun||bomberGun){
            if(!occupied||!in.fire||tick<state.nextGun)continue;
            if(!aa&&!kit->spendEagleBullet())continue;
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
        }else if(profile.kind==EagleMountKind::AirshipBomb){
            if(tick-state.lastBomb<55||!spendShells(2))continue;
            state.lastBomb=tick;
            launch(0,V3{0,-6,-10},true,true);
            launch(0,V3{0,-6,10},true,true);
        }else{
            if(tick-state.lastBomb<37||!spendShells(2))continue;
            state.lastBomb=tick;launch(0,V3{4,-1,0},true,true);
            launch(0,V3{-4,-1,0},true,true);
        }
    }
}

void eagleImpact(const EagleWeaponMount& profile,ObjectNode& source,const PointProjectileHit& hit,
                 SoldierPreview* soldier,VehicleDynamics* target,const DamageAttribution& attribution,float blastRadius=12.f){
    const auto position=hit.point;
    if(profile.kind==EagleMountKind::Flame){
        if(!soldier&&target){
            // 4306b3 walks attached actors and chooses the first living
            // non-vehicle controller. An unoccupied hull cannot catch this fire.
            auto& root=target->graph.nodes.front()->object.root();
            for(const auto& holder:world.playerOwners_.records()){
                auto* candidate=holder->soldier();
                auto* control=holder->controlledObject();
                if(candidate&&candidate->seated()&&!candidate->dead()&&control&&&control->root()==&root){
                    soldier=candidate;break;
                }
            }
        }
        if(!soldier||soldier->removed()||soldier->dead())return;
        const auto* victim=world.damageVictim(*soldier);
        const auto* attacker=world.damagePlayer(attribution.player);
        // 442330 names the original team modes. Both 430640 and 430710
        // reject another member of the attacker's team in those modes.
        if(!victim||victim->player.id==attribution.player||
           (attacker&&attacker->player.team==victim->player.team))return;
        const uint64_t now=world.ticks*91ull/75;
        const auto life=soldier->worldGridObjectId();
        const auto existing=eagleBurns.find(victim->player.id);
        if(existing!=eagleBurns.end()&&existing->second.soldier==soldier&&existing->second.life==life)return;
        eagleBurns[victim->player.id]={soldier,life,now+436,now,attribution};
        return;
    }
    if(!profile.explosive()){
        if(soldier&&!soldier->removed())world.damageSoldier(*soldier,profile.damage,position,attribution);
        else if(target&&!target->removed()){
            float amount=profile.damage;
            auto it=world.vehicleCatalog.importedHulls.find(canonical(target->graph.model.name));
            if(it!=world.vehicleCatalog.importedHulls.end()&&target->armorFor(0))
                amount=it->second.hit(0,amount,target->armorFor(0)->hitpoints);
            if(amount>0)world.damageVehicle(*target,0,amount,position,attribution);
        }
        return;
    }
    ++world.explosions;
    CollisionTraversalContext context;
    auto power=[&](ObjectNode& object){
        // 4360..4368: sphere-corrected squared distance (including the
        // multiplayer radius cap), followed by a linear falloff.
        const float radius=std::min(15.f,object.boundingRadius(context));
        const float distance=std::sqrt(std::max(0.f,simd_distance_squared(object.worldPosition(),position)-radius*radius));
        return profile.damage*std::max(0.f,1.f-distance/blastRadius);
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
        float amount=power(body.graph.nodes.front()->object);
        if(auto it=world.vehicleCatalog.importedHulls.find(canonical(body.graph.model.name));it!=world.vehicleCatalog.importedHulls.end())
            amount=it->second.hit(1,amount,body.armorFor(0)->hitpoints);
        if(amount>0)world.damageVehicle(body,0,amount,position,attribution);
    }
    (void)source;
}
