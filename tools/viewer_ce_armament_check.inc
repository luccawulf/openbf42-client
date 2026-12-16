// SPDX-License-Identifier: GPL-3.0-or-later
// Included while the car or aircraft is occupied in the ordinary menu check.
if(std::getenv("OPENBF42_AUDIT_CE_ARMAMENT")){
    const auto& rig=world.modelDefinition(model);
    const auto* kit=world.soldierInventory();
    bf::demand(kit,"CE driver has no kit");
    auto gun=std::find_if(kit->items().begin(),kit->items().end(),[](const auto& item){
        return item.second->definition().startingLooseRounds.has_value();
    });
    bf::demand(gun!=kit->items().end()&&gun->second->firearms().ammo()>=2,"CE driver has no bullet store");
    const bool car=active->vehicleModels.importedTruckWheels.count(rig.name);
    const bool twin=!car&&!active->vehicleModels.importedFighterParts.at(rig.name).secondPropeller.empty();
    const int initial=gun->second->firearms().ammo();const unsigned shells=kit->shells();
    auto fly=[&](bf::JeepLiveInput input={}){
        if(!car){input.aircraft.throttle=1;input.aircraft.pitch=-.22f;}
        advance(input);
    };
    bf::VehicleDynamics* targetHull=nullptr;
    if(!twin)for(size_t i=0;i<world.modelCount();++i){
        auto& candidate=world.dynamics(i);
        if(candidate.graph.model.name=="willy"&&!candidate.removed()&&!candidate.destroyed(0)&&candidate.armorFor(0)){
            targetHull=&candidate;break;
        }
    }
    if(!twin)bf::demand(targetHull,"CE range test needs a live test jeep");
    const float targetHealth=targetHull?targetHull->armorFor(0)->hitpoints:0;
    struct Launch {std::string name;bf::V3 relative;uint64_t id;};std::vector<Launch> launches;
    auto& observed=world.weaponProjectiles().aiFired;
    auto old=observed;
    struct Restore {decltype(observed)& field;decltype(old) saved;~Restore(){field=saved;}} restore{observed,old};
    observed=[&](const auto& shot){
        if(old)old(shot);
        if(!shot.definition->eagleWeapon)return;
        if(!car&&!shot.definition->eagleWeapon->explosive()){
            const auto activeShots=world.projectileVisuals(true);
            const auto rendered=world.projectileVisuals();
            const auto isShot=[&](const auto& visual){return visual.owner==shot.identity;};
            bf::demand(std::any_of(activeShots.begin(),activeShots.end(),isShot)&&
                       std::none_of(rendered.begin(),rendered.end(),isShot),
                       "Aircraft tracer must be active and hidden on its birth tick");
        }
        const auto inverse=simd_inverse(world.modelWorld(model,0));
        auto muzzle=shot.object->worldTransform();
        if(car&&targetHull&&launches.empty()){
            // Place a separate intact target in the first barrel's path. The
            // game still discovers its triangles, resolves the hit and applies damage.
            auto pose=targetHull->graph.nodes.front()->object.worldTransform();
            const auto* mesh=targetHull->graph.geometryMesh(0);
            bf::demand(mesh&&!mesh->collision.empty(),"CE range target needs a root collision mesh");
            const auto& face=mesh->collision.front();
            const auto local=(face.a+face.b+face.c)/3.f;
            const auto direction=simd_normalize(muzzle.columns[2].xyz*shot.definition->eagleWeapon->speed+
                                                 world.dynamics(model).body.linear.velocity);
            pose.columns[3].xyz=muzzle.columns[3].xyz+direction*33.f-simd_mul(pose,simd::float4{local.x,local.y,local.z,0}).xyz;
            targetHull->graph.nodes.front()->object.setRootAbsoluteTransformation(pose);
            targetHull->body.linear.position=pose.columns[3].xyz;targetHull->body.linear.velocity={0,0,0};
            targetHull->body.angular.velocity={0,0,0};
        }
        launches.push_back({shot.definition->name,simd_mul(inverse,muzzle.columns[3]).xyz,shot.identity});
    };
    std::optional<bf::V3> blastPosition;
    auto normalSound=world.weaponSound;
    struct RestoreSound {decltype(normalSound)& slot;decltype(normalSound) original;~RestoreSound(){slot=original;}} restoreSound{world.weaponSound,normalSound};
    world.weaponSound=[&](const bf::GameplaySoundEvent& sound){
        if(normalSound)normalSound(sound);
        if(sound.performance.find("bombmount.ssc")!=std::string::npos&&sound.patches==std::vector<unsigned>{1})blastPosition=sound.position;
    };
    bf::JeepLiveInput fire;fire.fire=true;
    if(car){fire.soldier.mouseX=.12f;fire.soldier.mouseY=-.12f;}
    fly(fire);
    bf::demand(launches.size()==(car||twin?1:2)&&gun->second->firearms().ammo()==initial-1,
               "CE primary trigger failed to launch the authored number of bullets for one round");
    auto visibleMuzzleFlares=[&]{
        auto eye=world.modelWorld(model,0);
        eye.columns[3].xyz-=eye.columns[2].xyz*10;
        std::vector<bf::ParticleSprite> effects;world.appendImportedBlastSprites(effects,eye);
        std::vector<bf::V3> positions;
        for(const auto& sprite:effects)if(sprite.texture=="ceblast_flash"&&sprite.additive&&
            std::abs(sprite.color.w-127.f/255)<1e-6f&&std::abs(sprite.offsets[1].x-.225f)<1e-6f)
            positions.push_back(sprite.center);
        return positions;
    };
    if(!car){
        auto flares=visibleMuzzleFlares();const auto flashes=world.weaponDummyVisuals();
        bf::demand(flares.size()==(twin?1:2),"Aircraft muzzle flare count differs from active barrels");
        for(auto p:flares)bf::demand(std::any_of(flashes.begin(),flashes.end(),[&](const auto& f){
            return f.additive&&simd_distance(p,f.world.columns[3].xyz)<.001f;
        }),"Muzzle sprite and additive flame mesh should follow the same moving aircraft hardpoint");
    }
    bool sawTracer=false;
    for(unsigned i=0;i<5;++i){
        fly();
        if(!car){
            const auto drawn=world.projectileVisuals();
            sawTracer|=std::any_of(drawn.begin(),drawn.end(),[&](const auto& p){
                return std::any_of(launches.begin(),launches.end(),[&](const auto& shot){return shot.id==p.owner;});
            });
        }
    }
    if(!car)bf::demand(sawTracer&&visibleMuzzleFlares().empty(),
                       "Aircraft tracer did not appear or a muzzle flare outlived its shot");
    fire.soldier.mouseX=fire.soldier.mouseY=0;fly(fire);
    bf::demand(launches.size()==(car||twin?2:4)&&gun->second->firearms().ammo()==initial-2,
               "Second CE primary cycle failed");
    if(car){
        bf::demand(targetHull->armorFor(0)->hitpoints<targetHealth,"Armored car shots missed the independently placed vehicle");
        std::cout<<"PASS live vehicle hit, armor "<<targetHealth<<" to "<<targetHull->armorFor(0)->hitpoints<<std::endl;
        bf::demand(simd_distance(launches[0].relative,launches[1].relative)>.15f,
                   "Armored car fired twice from the same barrel");
    }else{
        const auto before=launches.size();
        bf::demand(shells>=3,"CE aircrew test requires at least three level-authored shells");
        bf::JeepLiveInput drop;drop.altFire=true;fly(drop);
        if(launches.size()!=before+(twin?2:1)){
            const auto* armor=world.dynamics(model).armorFor(0);
            throw std::runtime_error("CE first bomb release: actual="+std::to_string(launches.size()-before)+
                " shells="+std::to_string(kit->shells())+" hitpoints="+std::to_string(armor?armor->hitpoints:-1)+
                " occupied="+std::to_string(world.drivenModel()==model));
        }
        for(unsigned i=0;i<12;++i)fly();
        bf::demand(launches.size()==before+(twin?2:3)&&kit->shells()==shells-(twin?2:3),
                   "CE pair or timed bomb callbacks failed to debit the crew's actual shells");
        if(!twin){
            // Keep a ground target four metres to the side of a real falling
            // bomb. This exercises terrain contact and area damage independently
            // of a direct projectile/vehicle hit.
            const auto bomb=launches[before].id;
            for(unsigned frame=0;frame<250&&!blastPosition;++frame){
                auto position=world.weaponProjectiles().objectPosition(bomb);
                if(position){
                    auto ground=*position+bf::V3{4,0,0};
                    ground.y=active->terrain.facetedCollisionSurfaceAt(ground.x,ground.z).height+.5f;
                    auto pose=matrix_identity_float4x4;pose.columns[3].xyz=ground;
                    targetHull->graph.nodes.front()->object.setRootAbsoluteTransformation(pose);
                    targetHull->body.linear.position=ground;targetHull->body.linear.velocity={0,0,0};
                }
                fly();
            }
            bf::demand(blastPosition.has_value(),"Scout bomb did not play an impact recording");
            auto eye=matrix_identity_float4x4;eye.columns[3].xyz=*blastPosition-bf::V3{0,0,10};
            std::vector<bf::ParticleSprite> cloud;world.appendImportedBlastSprites(cloud,eye);
            bf::demand(!cloud.empty()&&targetHull->armorFor(0)->hitpoints<targetHealth,
                       "Scout bomb impact missed its local dust, flash or area damage");
            std::cout<<"PASS live dropped bomb, jeep armor "<<targetHealth<<" to "<<targetHull->armorFor(0)->hitpoints
                     <<", impact sound and "<<cloud.size()<<" visible sprites"<<std::endl;
        }
    }
    if(twin){
        bf::JeepLiveInput switchSeat;switchSeat.seat=2;advance(switchSeat);
        bf::demand(world.seatNumber()==2&&world.drivenModel()==model,"Could not take the bomber gunner station");
        world.selectCamera(bf::VehicleCameraCommand::Cockpit);
        auto& gunnerGraph=world.dynamics(model).graph;
        const auto holder=rig.find(rig.name+"gunnerholder"),ring=rig.find(rig.name+"gunnerturret");
        const auto initialRing=gunnerGraph.nodes[ring]->object.relative.columns[2].xyz;
        const auto initialHolder=gunnerGraph.nodes[holder]->object.relative.columns[2].xyz;
        const auto before=launches.size();
#include "viewer_ce_gunner_mouse.inc"
        bf::JeepLiveInput gunner;gunner.fire=true;
        advance(gunner);
        bf::demand(launches.size()==before+1&&launches.back().name==rig.name+"gunnerround",
                   "Gunner trigger failed to launch from the rear station");
        for(int i=0;i<20;++i)fly();
        advance(gunner);
        bf::demand(launches.size()==before+2&&gun->second->firearms().ammo()==initial-2,
                   "Rear station shared the pilot's ammunition or missed its second shot");
        bf::demand(simd_distance(gunnerGraph.nodes[ring]->object.relative.columns[2].xyz,initialRing)>.04f&&
                   simd_distance(gunnerGraph.nodes[holder]->object.relative.columns[2].xyz,initialHolder)>.01f,
                   "Gunner ring and holder did not follow mouse aim");
        std::cout<<"PASS "<<rig.name<<" rear seat, alternating fire and mounted camera"<<std::endl;
    }
    std::cout<<"PASS "<<rig.name<<" primary muzzles="<<(car||twin?1:2)<<" bullets spent=2, bombs spent="<<shells-kit->shells()<<std::endl;
}
