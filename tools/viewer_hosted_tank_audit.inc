#include "vehicle_registered_weapons.hpp"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_bot_construction.hpp"
template<class Step> static void auditHostedTank(Renderer* r,const Step& step){
    auto& world=*r->jeepWorld;auto& roster=*r->wakeRoster;
    size_t slot=0;while(slot<roster.botCount()&&roster.bot(slot).player.team!=2)++slot;
    bf::demand(slot<roster.botCount(),"Tank audit requires an Allied bot");
    auto& player=roster.bot(slot);
    size_t id=0;while(id<world.modelCount()&&world.modelDefinition(id).name!="sherman")++id;
    bf::demand(id<world.modelCount(),"Wake has no Sherman");
    auto& body=world.dynamics(id);auto& graph=body.graph;auto& root=graph.nodes.front()->object;
    const auto position=bf::vehiclePositions(graph).front();
    bf::demand(position.owner==0&&position.seatless,"Sherman driver must have a protected attachment");
    auto* actor=player.soldier();bf::demand(actor&&player.player.alive,"Tank audit requires a deployed soldier");
    if(player.controlledObject()!=&root){
        bf::demand(!actor->seated(),"Allied bot is already controlling other hardware");
        const auto door=bf::vehicleEntryPoint(graph,0);bf::demand(bool(door),"Sherman has no driver door");
        actor->state().object.setPhysicsPosition(graph.nodes[*door]->object.worldPosition());
        for(unsigned n=0;n<90&&!actor->seated()&&player.player.alive;++n)step();
        if(player.controlledObject()!=&root){
            bf::demand(!actor->seated(),"Bot chose another vehicle in the tank fixture");
            actor->state().object.setPhysicsPosition(graph.nodes[*door]->object.worldPosition());
            bf::demand(roster.auditBotVehicleEntry(slot,id),"Sherman admission failed");
            std::cout<<"Tank audit staged entry through the normal server transfer"<<std::endl;
        }else std::cout<<"Tank audit observed a bot choosing and entering the Sherman"<<std::endl;
    }
    bf::demand(player.controlledObject()==&root&&actor->state().object.parent==&root&&(actor->state().object.flags&1u),
        "Protected soldier was not disabled under the actual driver PCO");
    if(std::getenv("OPENBF42_AUDIT_GROUND_COVER")){
        auto& brain=roster.auditBotController(slot);std::shared_ptr<bf::AiDecisionBehavior> row;
        for(const auto& entry:brain.decisions().behaviors())if(entry&&*entry&&(*entry)->definition.urgencyGenerator=="BBTakeCover")row=*entry;
        bf::demand(bool(row),"Wake driver lacks original TakeCover behavior");
        size_t tested=0,shortPlans=0;
        for(const auto& item:r->scene.objects){
            const auto decl=r->scene.aiHierarchy.find(item.name);
            if(item.parent>=0||decl==r->scene.aiHierarchy.end()||decl->second.aiTemplate.empty())continue;
            const auto center=item.world.columns[3].xyz;
            for(auto dir:{bf::V3{1,0,0},bf::V3{0,0,1},bf::V3{-1,0,0},bf::V3{0,0,-1}}){
                auto origin=center+dir*33.f;origin.y=r->terrain.facetedCollisionSurfaceAt(origin.x,origin.z).height+.75f;
                if(origin.y<r->terrain.waterLevel+1.5f)continue;
                auto pose=root.worldTransform();pose.columns[3].xyz=origin;root.setRootAbsoluteTransformation(pose);
                body.body.linear.position=origin;body.body.linear.velocity={};body.body.angular.velocity={};
                const auto attack=center-dir*45.f;
                // Supply the threat location and strength only. The driver's registered
                // cover search, geometry sampler, movement plan and controls all run.
                bf::AiFireObject threat;threat.amplified=true;threat.time=float(roster.ticks())/30.f;
                threat.decay=1.f;threat.strength.fill(1.f);threat.first={attack.x,attack.y,attack.z};
                brain.incomingFire.clearIncoming();brain.incomingFire.eventProjectile(threat,UINT32_MAX);
                ++tested;row->calculate(true,1);
                if(!(row->urgency>0)||row->missingUrgencyProvider()||row->missingPlanProvider())continue;
                bf::AiBotPlanState fresh;auto plan=row->generatePlan(fresh);
                if(!plan||plan->infoType()!=6)continue;
                auto observer=origin+bf::V3{6,0,6};
                observer.y=r->terrain.facetedCollisionSurfaceAt(observer.x,observer.z).height+1.f;
                r->physicsPreview->state().object.setPhysicsPosition(observer);
                bf::V3 measureFrom=origin;float travel=0;unsigned inputs=0,steps=0;
                brain.plan.plan=plan;brain.plan.invalid=false;brain.plan.locked=true;brain.lod=0;
                for(unsigned n=0;n<120&&player.controlledObject()==&root&&brain.plan.plan==plan;++n){
                    step();++steps;
                    const auto now=root.worldPosition();
                    if(n<15){measureFrom=now;continue;}
                    if(player.aiInput.get(0)!=0||player.aiInput.get(3)!=0)++inputs;
                    const auto delta=now-measureFrom;
                    travel=std::max(travel,std::hypot(float(delta.x),float(delta.z)));
                    if(inputs>=6&&travel>1.f)break;
                }
                std::cout<<"Wake Sherman shelter scenario "<<tested<<", input updates "<<inputs
                    <<", distance after settling "<<travel<<" m, "<<steps<<" steps, LOD "<<brain.lod
                    <<", plan retained "<<(brain.plan.plan==plan)<<std::endl;
                if(inputs<6||travel<=1.f){
                    brain.plan.locked=false;
                    bf::demand(++shortPlans<24&&player.controlledObject()==&root,"Cover scenario exhausted viable driver placements");
                    continue;
                }
                std::cout<<"PASS Sherman drove under its original ground-vehicle cover plan"<<std::endl;return;
            }
        }
        throw std::runtime_error("No Wake shoreline or village cover admitted the driver, checked "+std::to_string(tested)+" placements");
    }
    const auto from=root.worldPosition();float mediumTravel=0;bool throttle=false,moved=false;
    for(unsigned n=0;n<2400&&player.controlledObject()==&root&&player.player.alive;++n){
        const auto previous=root.worldPosition();const bool sleeping=body.body.sleeping();step();
        const auto diff=root.worldPosition()-previous;
        const auto observation=roster.botObservation(slot);
        if(observation.planBehavior==1||observation.changingEquipment){
            throttle|=std::fabs(player.aiInput.get(3))>.1f;
            if(sleeping&&body.body.sleeping())mediumTravel+=std::hypot(float(diff.x),float(diff.z));
        }
        auto distance=root.worldPosition()-from;
        const float travel=std::hypot(float(distance.x),float(distance.z));
        if(travel>3&&(throttle||mediumTravel>3)&&player.controlledObject()==&root){
            std::cout<<"Sherman drove "<<travel<<" m using "<<(throttle?"Full driver input":"Medium pose updates")<<" in "<<n+1<<" updates"<<std::endl;
            moved=true;break;
        }
    }
    bf::demand(moved,"Sherman did not drive under its own movement plan");
    // Drive one authored grenade through the hosted blast queue while the AI
    // owns the protected station. Controlled placement avoids a ray that
    // happens to hit the hull masking a missing disabled-occupant check.
    auto& local=world.localPlayerOwner();
    auto& grenades=local.hand.inventory->items().at(4)->firearms();
    const auto& grenadeGun=grenades.definition();
    const auto& projectile=r->weaponCatalog.projectiles.at(bf::canonical(grenadeGun.projectile));
    const auto weaponOwner=local.hand.weaponOwners.at(4);
    const auto soldierHp=actor->obstacleArmor()->hitpoints;
    const auto hullHp=body.armorFor(0)->hitpoints;
    bf::VehicleWeaponShot shot;shot.weapon=grenadeGun.name;shot.projectile=projectile.name;
    shot.world.columns[3].xyz=root.worldPosition()+bf::V3{0,.25f,0};
    const double now=double(world.frames())/30;
    world.weaponProjectiles().spawn(projectile,shot,&r->physicsPreview->state().object,now,now,weaponOwner,local.player.id);
    world.weaponProjectiles().detonateWeaponPool(weaponOwner);
    step();
    bf::demand(body.armorFor(0)->hitpoints<hullHp&&player.player.alive&&player.controlledObject()==&root&&
        actor->obstacleArmor()->hitpoints==soldierHp,"Grenade did not damage the tank independently of its protected bot driver");
    const auto originalGeneration=actor->worldGridObjectId();
    // Reproduce a protected driver's death inside a live hull contact. The
    // remaining phase must handle the removal of the seat's soldier.
    auto nearby=root.worldPosition()+bf::V3{12,0,0};
    nearby.y=r->terrain.facetedCollisionSurfaceAt(nearby.x,nearby.z).height+.1f;
    r->physicsPreview->state().object.setPhysicsPosition(nearby);
    bool hitDuringContact=false;
    const auto originalContacts=body.soldierContacts;
    body.soldierContacts=[&](size_t node,float dt){
        originalContacts(node,dt);
        if(graph.modelIndex.controlOwner(node)==0&&!hitDuringContact&&actor->seated()){
            hitDuringContact=true;
            actor->damageAt(actor->obstacleArmor()->hitpoints+100,actor->state().object.worldPosition());
        }
    };
    try{
        for(unsigned n=0;n<300&&!hitDuringContact&&actor->seated();++n)step();
    }catch(...){body.soldierContacts=originalContacts;throw;}
    body.soldierContacts=originalContacts;
    bf::demand(hitDuringContact,"Tank audit missed the controlled hull collision phase");
    bf::demand(!player.player.alive&&!actor->seated()&&actor->state().object.destroyed&&actor->removed()&&
        player.controlledObject()!=&root,"Protected death did not release control and queue the soldier");
    for(unsigned i=0;i<4&&!actor->objectDestructionComplete();++i)step();
    bf::demand(actor->objectDestructionComplete()&&!body.armorFor(0)->destroyed,"Soldier removal failed or killed the tank");
    for(unsigned i=0;i<900&&!player.player.alive&&world.conquestState()->playing();++i)step();
    bf::demand(player.player.alive&&player.soldier()&&player.soldier()->worldGridObjectId()!=originalGeneration,
        "Bot failed to respawn after protected station death");
    std::cout<<"PASS hosted Sherman driver, protected death, deferred retirement, surviving tank and bot respawn"<<std::endl;
}

template<class Step> static void auditHostedShipCrew(Renderer* r,size_t botIndex,const Step& step){
    auto& world=*r->jeepWorld;auto& roster=*r->wakeRoster;auto& gunner=roster.bot(botIndex);
    size_t model=0;while(model<world.modelCount()&&world.modelDefinition(model).name!="hatsuzuki")++model;
    bf::demand(model<world.modelCount(),"Wake has no Hatsuzuki");
    auto& graph=world.dynamics(model).graph;
    const auto positions=bf::vehiclePositions(graph);
    auto seat=std::find_if(positions.begin(),positions.end(),[&](const auto& p){
        return graph.model.nodes.at(p.owner).name=="hatsuzukirearpco";
    });
    bf::demand(seat!=positions.end(),"Hatsuzuki has no rear cannon station");
    const auto entry=bf::vehicleEntryPoint(graph,seat->owner);
    bf::demand(bool(entry),"Hatsuzuki rear cannon has no authored door");
    auto& pco=graph.nodes[seat->owner]->object;
    if(gunner.soldier()->seated()){
        for(size_t i=0;i<world.modelCount();++i){
            const auto& prior=world.dynamics(i).graph;
            if(&prior.nodes.front()->object==&gunner.controlledObject()->root()){
                std::cout<<"Ship crew starts in "<<prior.model.name<<" at tick "<<roster.ticks()<<std::endl;
                break;
            }
        }
    }
    for(unsigned i=0;i<1800&&gunner.player.alive&&gunner.soldier()->seated();++i){
        if(roster.auditBotVehicleExit(botIndex))break;
        step();
    }
    bf::demand(gunner.player.alive&&gunner.soldier()&&!gunner.soldier()->seated(),"Could not leave ship-launched craft");
    for(unsigned i=0;i<31;++i)step(); // Original toggle cooldown after this staging exit.
    // validateBFEntryPoint checks the requested AI object's origin. On this
    // destroyer the physical hatch is aft while the controlling PCO is at
    // the ship origin. The human's nearest-entry search follows the hatch.
    gunner.soldier()->state().object.setPhysicsPosition(pco.worldPosition());
    bf::demand(roster.auditBotVehicleEntry(botIndex,model,seat->owner),"Rear cannon seat was rejected");
    bf::demand(gunner.controlledObject()==&pco&&gunner.soldier()->seated(),"Rear cannon transfer failed");
    bool observing=false;
    bf::ObjectNode* defender=nullptr;
    if(std::getenv("OPENBF42_AUDIT_NAVAL_TARGET")){
        const auto pose=graph.nodes[seat->camera]->object.worldTransform();
        auto front=pose.columns[2].xyz;front.y=0;front=simd_normalize(front);
        for(size_t craft=0;craft<world.modelCount()&&!defender;++craft){
            const auto& name=world.modelDefinition(craft).name;
            if(name!="daihatsu"&&name!="lcvp")continue;
            auto& body=world.dynamics(craft);auto& target=body.graph;
            const auto door=bf::vehicleEntryPoint(target,0);if(!door)continue;
            r->physicsPreview->state().object.setPhysicsPosition(target.nodes[*door]->object.worldPosition());
            bf::JeepLiveInput enter;enter.use=true;step(enter);
            if(world.drivenModel()!=craft)continue;
            bf::JeepLiveInput forward;forward.landSea.throttle=1;forward.soldier.forward=1;
            for(unsigned n=0;n<35;++n)step(forward);
            auto location=pose.columns[3].xyz+front*115.f;
            location.y=r->terrain.waterLevel+.4f;
            defender=&target.nodes.front()->object;
            defender->setPhysicsPosition(location);body.body.linear.position=location;
        }
        bf::demand(defender,"Opposing human did not enter a landing craft");
    }
    bool ranked=false;
    std::set<std::string> cannons;
    std::set<uint64_t> shots;
    auto& projectiles=world.weaponProjectiles();
    const auto registeredFiring=projectiles.aiFired;
    if(defender){
        bf::forEachMountedWeapon(graph,seat->owner,[&](size_t node,const std::string&){
            if(auto* gun=world.mountedFirearm(graph,node))cannons.insert(bf::canonical(gun->definition().name));
        });
        bf::demand(!cannons.empty(),"The rear station has no mounted cannon to observe");
        projectiles.aiFired=[&](const auto& shot){
            if(registeredFiring)registeredFiring(shot);
            if(shot.firingPlayer==gunner.player.id&&shot.firingWeapon&&cannons.count(bf::canonical(shot.firingWeapon->name)))
                shots.insert(shot.identity);
        };
    }
    try{
        for(unsigned i=0;i<(defender?1200u:120u)&&gunner.controlledObject()==&pco;++i){
            step();
            observing|=roster.botObservation(botIndex).planBehavior>=0;
            const auto& controller=roster.auditBotController(botIndex);
            if(defender&&controller.fireCorrection.targetObject==defender)ranked=true;
            if(ranked&&!shots.empty())break;
        }
    }catch(...){if(defender)projectiles.aiFired=registeredFiring;throw;}
    if(defender){
        projectiles.aiFired=registeredFiring;
        bf::demand(ranked,"The fixed gun never selected the occupied opposing landing craft");
        bf::demand(!shots.empty(),"The mounted bot failed to launch a projectile from its own cannon");
        std::cout<<"PASS hosted Hatsuzuki rear gunner selected the occupied enemy craft and launched "
            <<shots.size()<<" attributed projectiles at tick "<<roster.ticks()<<std::endl;
    }
    bf::demand(observing&&gunner.player.alive,"Rear cannon had no active gunner plan");
    std::cout<<"PASS hosted Hatsuzuki rear cannon entry, registered view and nested gunner updates"<<std::endl;
}
