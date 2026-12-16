// SPDX-License-Identifier: GPL-3.0-or-later
// Actual Kit, numbered selection, alternate-fire and delayed primary input.
static size_t presentationPixelDifference(NSString*,NSString*,unsigned);
#include "viewer_equipment_deck189.inc"
static void auditHandheld121(Renderer* r,NSString* prefix){
    bf::demand(r->jeepWorld&&r->physicsPreview,"Handheld audit requires joined Conquest");
    auto& world=*r->jeepWorld;auto& human=*r->physicsPreview;
    auto tick=[&](bf::JeepLiveInput input={}){
        human.setFirstPersonAnimation(!human.dead()&&(!world.driving()||world.firstPersonVehicleCamera()));
        world.step(human,input);human.visualUpdate(1.f/30);[r updateSoldierModels];[r updateRetainedSoldiers:1.f/30];[r updateConquestFlags:1.f/30];
        if(r->wakeRoster){r->wakeRoster->updateDisplayFrame(1.f/30);[r updateWakeRosterVisuals];}
        [r updateSpawnMenu:1.f/30];world.finishCameraFrame(1.f/30);human.finishAnimationFrame();[r finishSoldierModelFrame];
        for(auto& draw:r->retainedSoldierDraws)draw->soldier->finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        if(r->wakeRoster)r->wakeRoster->finishDisplayFrame(1.f/30);
        if(r->particles)r->particles->sprites(world.playerCamera(human));
        bf::demand(human.stoppedReason().empty(),human.stoppedReason().c_str());
    };
    const char* requested=std::getenv("OPENBF42_AUDIT_HANDHELD121");bf::demand(requested,"Missing audit handheld selector");const auto wanted=bf::canonical(requested);
    std::string kitName;int itemSlot=-1,team=0,kitNumber=-1;
    for(const auto& [side,slots]:r->kitProfile.teams)for(const auto& [number,slotKit]:slots){
        (void)number;const auto& kit=r->soldierInventoryCatalog.kits.at(bf::canonical(slotKit.objectTemplate));
        for(const auto& [slot,name]:kit.items)if(bf::canonical(name)==wanted&&(team==0||int(side)==world.playerState().team)){kitName=kit.name;itemSlot=slot;team=int(side);kitNumber=number;}
    }
    bf::demand(itemSlot>0,"No authored faction kit contains requested audit item");
    r->kitInteraction.selectedKit=kitNumber;
    if(team!=world.playerState().team)bf::demand(world.changeTeam(human,team),"Actual faction change failed");
    for(const auto& group:world.spawnMenuGroups())if(group.active&&group.team==team&&world.chooseSpawnGroup(group.id))break;
    for(unsigned n=0;n<900&&!world.playerState().alive;++n)tick();
    bf::demand(world.playerState().alive&&!world.driving(),"Handheld audit could not deploy");
    // A team-change respawn constructs its selected menu Kit in soldierSpawned.
    // Same-team audits replace the current living player's Kit explicitly.
    if(!world.soldierInventory()||!world.soldierInventory()->kit()||bf::canonical(world.soldierInventory()->kit()->name)!=bf::canonical(kitName))world.chooseSoldierKit(kitName);
    r->gameplayMap.fullscreen=false;r->spawnMenu.activate(false);r->spawnMenu.visible=false;
    for(unsigned n=0;n<90;++n)tick();bf::JeepLiveInput input;input.seat=itemSlot;tick(input);for(unsigned n=0;n<90;++n)tick();
    auto* item=world.soldierInventory()->selectedItem();
    std::cout<<"HANDHELD_EQUIP wanted="<<wanted<<" team="<<world.playerState().team<<" kit="<<world.soldierInventory()->kit()->name<<" slot="<<world.soldierInventory()->selectedIndex()<<" actual="<<(item?item->definition().name:"<none>")<<'\n';
    bf::demand(item&&bf::canonical(item->definition().name)==wanted&&item->enabled(),"Actual numbered equip failed");
    [r updateSpawnMenu:0];r->spawnMenu.activate(false);
    auto capture=[&](const char* suffix){if(prefix){r->gameplayMap.fullscreen=false;r->spawnMenu.activate(false);r->spawnMenu.visible=false;
        [r updateSpawnMenu:0];(void)world.playerCamera(human);const auto frame=world.frames();[r snapshot:[prefix stringByAppendingFormat:@"-%s.png",suffix] width:1920 height:1080];bf::demand(frame==world.frames()&&r->previewProblem.empty(),"Handheld capture advanced or stopped simulation");}};
    if(const char* carrier=std::getenv("OPENBF42_AUDIT_EQUIPMENT_DECK")){
        auditEquipmentDeck(world,human,wanted,*item,carrier,tick);return;
    }
    if(std::getenv("OPENBF42_AUDIT_ITEM_PICKUP")){
        // Equipping the audit Kit at spawn leaves a genuine dropped Kit there.
        // BFV prioritizes that Kit over placed ammunition on the pickup button.
        const auto atSpawn=human.state().object.worldPosition();
        input={};input.soldier.forward=1;
        for(unsigned n=0;n<150&&simd_distance(atSpawn,human.state().object.worldPosition())<8.f;++n)tick(input);
        bf::demand(simd_distance(atSpawn,human.state().object.worldPosition())>4.f,"Equipment audit could not walk clear of the dropped kit");
        tick();
    }
    capture("held");
    const bool mortarArt=std::getenv("OPENBF42_AUDIT_MORTAR_ART")!=nullptr;
    bf::HandheldModel* mortarHeld=nullptr;size_t mortarRig=0;
    std::vector<bf::SkeletonBone> beforePlace;float legChange=0;
    bool fireMotion=false;
    if(mortarArt){
        auto found=r->handheldModels.find(wanted);
        bf::demand(found!=r->handheldModels.end(),"Private mortar hand model did not construct");
        auto& model=*found->second;size_t rig=0;unsigned bound=0;
        for(size_t n=0;n<model.definition.nodes.size();++n){
            const auto& part=model.definition.nodes[n];
            if(part.type=="animatedbundle"&&model.skeleton(n))rig=n;
            if(!part.boundBone.empty()&&!part.mesh.empty())++bound;
        }
        bf::demand(rig&&bound==5,"Expected the complete private articulated hand model");
        mortarHeld=&model;mortarRig=rig;beforePlace=model.skeleton(rig)->bones;
    }
    if(item->definition().zoom.useScope){input={};input.altFire=true;tick(input);for(unsigned n=0;n<45;++n)tick();
        bf::demand([r scopeHud].scopeIndex==1,"Authored scoped alternate fire did not activate");capture("scope");
        input={};input.altFire=true;tick(input);for(unsigned n=0;n<45;++n)tick();}
    const auto projectile=r->weaponCatalog.projectiles.find(item->firearms().definition().projectile);
    const bool pooledTrail=projectile!=r->weaponCatalog.projectiles.end()&&projectile->second.poolSpriteChildren;
    const auto before=world.weaponShots(),models=world.modelCount();input={};input.fire=true;tick(input);
    // Throwing FireArms keeps the input, delay and release clocks; a one-frame
    // immediate-shot assertion incorrectly rejects its authored fireDelay.
    for(unsigned n=0;n<(pooledTrail?220u:90u);++n){
        tick();
        if(mortarHeld){
            const auto* animation=mortarHeld->animation();
            const auto* clip=animation?animation->activeClip():nullptr;
            if(clip&&bf::canonical(clip->path).find("fire")!=std::string::npos){
                fireMotion=true;
                const auto& posed=mortarHeld->skeleton(mortarRig)->bones;
                for(size_t i=0;i<posed.size();++i)if(posed[i].parent>=0)for(unsigned col=0;col<4;++col)
                    legChange=std::max(legChange,simd_distance(beforePlace[i].local.columns[col],posed[i].local.columns[col]));
                if(n==5)capture("mortar-unfolding");
            }
        }
        if(pooledTrail&&prefix&&(n==2||n==12||n==75||n==155||n==219)) {
            if(n==219){
                const auto shots=world.projectileVisuals();
                auto live=std::find_if(shots.begin(),shots.end(),[&](const auto& shot){return bf::canonical(shot.projectile)==projectile->first;});
                bf::demand(live!=shots.end(),"Pooled smoke projectile disappeared before plume inspection");
                auto p=live->world.columns[3].xyz;
                r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(p+bf::V3{10,5,-14},p+bf::V3{0,2,0}));
                capture("smoke");
                auto particles=std::move(r->particles);capture("smoke-without-particles");r->particles=std::move(particles);
                const auto pixels=presentationPixelDifference([prefix stringByAppendingString:@"-smoke.png"],
                    [prefix stringByAppendingString:@"-smoke-without-particles.png"],1);
                std::cout<<"HANDHELD_POOLED_SMOKE particles="<<r->particles->activeParticles()<<" pixels="<<pixels<<'\n';
                bf::demand(pixels>30,"No visible Metal plume at the live smoke projectile");
                r->snapshotCamera.reset();
            }else capture(n==2?"smoke-early":n==12?"smoke-flight":n==75?"smoke-impact":"smoke-delayed");
        }
    }
    if(mortarHeld){
        std::cout<<"CARRIED_MORTAR bindings=5 placement_clip="<<fireMotion<<" local_bone_delta="<<legChange<<std::endl;
        bf::demand(fireMotion&&legChange>0.00001f,"Original BFV hand rig did not unfold on normal primary input");
    }
    bf::demand(world.weaponShots()>before,"Authored delayed primary input produced no shot");capture("after-fire");
    const auto& firearm=item->firearms();
    if(firearm.definition().singleBulletReloadTime>0){
        const auto& gun=firearm.definition();
        const int spent=gun.magazineSize-firearm.ammo(),total=firearm.totalAmmo();
        bf::demand(spent==1,"A single shot used the wrong number of rounds");
        input={};input.reload=true;tick(input);
        const float duration=gun.reloadTime+gun.singleBulletReloadTime*spent;
        bf::demand(std::abs(firearm.reloadRemaining()-duration)<.04f,"Reload input lost its authored per-round timer");
        for(unsigned n=0;n<unsigned(std::ceil(duration*30))+2&&firearm.reloadRemaining()>0;++n)tick();
        bf::demand(firearm.ammo()==gun.magazineSize&&firearm.totalAmmo()==total,
            "Reload lost rounds while topping up the current magazine");
        std::cout<<"HANDHELD_RELOAD rounds="<<spent<<" seconds="<<duration<<" total_ammo="<<total<<'\n';
    }
    const auto* direct=world.itemPlacement(wanted,item->firearms().definition().projectile);
    const auto* placement=projectile!=r->weaponCatalog.projectiles.end()&&!projectile->second.model.spawnChildren.empty()?
        projectile->second.model.spawnChildren.front().get():nullptr;
    if(direct||placement){
        bf::demand(world.modelCount()>models,"Carried equipment produced no live vehicle");
        if(placement)for(const auto& visual:world.weaponProjectiles().visuals())
            bf::demand(visual.projectile!=projectile->first,"Expired carrier Projectile remains active");
        const auto target=direct?bf::canonical(direct->vehicleTemplate):placement->definition.templates.at(placement->definition.team);
        size_t deployed=models;while(deployed<world.modelCount()&&world.modelDefinition(deployed).name!=target)++deployed;
        bf::demand(deployed<world.modelCount()&&!world.modelRemoved(deployed),"Spawned PCO did not survive carrier expiry");
        auto& graph=world.dynamics(deployed).graph;const auto positions=bf::vehiclePositions(graph);
        const auto& spawned=world.modelDefinition(deployed);
        if(mortarArt){
            unsigned pieces=0;
            std::vector<size_t> visiblePieces;
            for(size_t n=0;n<spawned.nodes.size();++n){
                const auto& node=spawned.nodes[n];
                if(node.name.rfind("neodisplay_",0)!=0)continue;
                bf::demand(!node.mesh.empty()&&!graph.nodes[n]->hasResponse,"Missing or physical display mesh");
                visiblePieces.push_back(n);++pieces;
            }
            bf::demand(pieces==4,"Private deployed mortar model lacks its four mesh attachments");
            const auto p=graph.nodes.front()->object.worldPosition();
            std::cout<<"EMPLACED_MORTAR meshes="<<pieces<<" ground_clearance="<<(p.y-r->terrain.heightAt(p.x,p.z))<<std::endl;
            if(prefix){
                r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(p+bf::V3{1.6f,1.25f,2.3f},p+bf::V3{0,.5f,0}));
                capture("mortar-emplaced");
                std::vector<uint32_t> old;
                for(auto n:visiblePieces){auto& flags=graph.nodes[n]->object.flags;old.push_back(flags);flags&=~2u;}
                capture("mortar-emplaced-without-meshes");
                for(size_t i=0;i<visiblePieces.size();++i)graph.nodes[visiblePieces[i]]->object.flags=old[i];
                r->snapshotCamera.reset();
                const auto pixels=presentationPixelDifference([prefix stringByAppendingString:@"-mortar-emplaced.png"],
                    [prefix stringByAppendingString:@"-mortar-emplaced-without-meshes.png"],8);
                std::cout<<"EMPLACED_MORTAR_PIXELS "<<pixels<<std::endl;
                bf::demand(pixels>150,"Private mortar parts did not reach the visible scene");
            }
        }
        if(direct)bf::demand(!spawned.spawnPlacement&&spawned.team==0,"Carried item acquired an unrelated map spawner");
        else bf::demand(spawned.spawnPlacement&&spawned.spawnPlacement->teamOnVehicle==placement->definition.teamOnVehicle&&
            (!placement->definition.teamOnVehicle||int(spawned.team)==placement->definition.team),"Spawned PCO team assignment differs from ObjectSpawner");
        const bool enterable=std::any_of(spawned.nodes.begin(),spawned.nodes.end(),[](const auto& node){return node.type=="entrypoint";});
        if(enterable){
            bf::demand(!positions.empty(),"Deployed PCO has no authored control station");
            const auto entry=bf::vehicleEntryPoint(graph,positions.front().owner);bf::demand(bool(entry),"Deployed PCO has no authored entry point");
            const bool carriedPco=item->firearms().definition().magazineType==3;
            if(!carriedPco)human.state().object.setPhysicsPosition(graph.nodes[*entry]->object.worldPosition());
            input={};input.use=true;tick(input);bf::demand(world.drivenModel()==deployed,"Ordinary Use did not enter deployed PCO");
            for(unsigned n=0;n<45;++n)tick();capture("deployed-gunner");
            std::string mountedGun;
            if(direct){
                const auto gun=std::find_if(spawned.nodes.begin(),spawned.nodes.end(),[](const auto& node){return node.type=="firearms";});
                bf::demand(gun!=spawned.nodes.end(),"Deployed vehicle lacks a mounted gun");
                mountedGun=gun->name;
                if(carriedPco){
                    const auto node=size_t(gun-spawned.nodes.begin());
                    auto direction=[&]{return bf::originalMatrixMultiply(world.modelWorld(deployed,node),
                            bf::originalRigidInverse(world.modelWorld(deployed,0))).columns[2].xyz;};
                    const auto initial=direction();input={};input.soldier.mouseX=.35f;
                    for(unsigned i=0;i<12;++i)tick(input);
                    const auto turned=direction();input={};input.soldier.mouseY=-.35f;
                    for(unsigned i=0;i<12;++i)tick(input);
                    bf::demand(simd_distance(turned,initial)>.001f&&std::abs(direction().y-turned.y)>.0001f,
                        "Mounted mortar did not traverse and elevate on player input");
                }
            }
            struct DeployedImpact {std::optional<bf::V3> launch,hit;std::string name;};
            auto traced=std::make_shared<DeployedImpact>();auto& projectiles=world.weaponProjectiles();
            auto originalImpact=projectiles.impact;
            if(direct)projectiles.impact=[traced,originalImpact](uint64_t id,const bf::VehicleProjectileDefinition& shell,
                bf::V3 start,bf::ObjectNode& object,const bf::PointProjectileHit& hit,bf::VehicleDynamics* target,
                size_t targetNode,bool objectHit){
                traced->launch=start;traced->hit=hit.point;traced->name=shell.name;
                if(originalImpact)originalImpact(id,shell,start,object,hit,target,targetNode,objectHit);
            };
            const auto gunShots=world.weaponShots();input={};input.fire=true;tick(input);
            for(unsigned n=0;n<20;++n)tick();bf::demand(world.weaponShots()>gunShots,"Deployed PCO failed ordinary mounted fire input");
            capture("deployed-fired");
            if(direct){
                for(unsigned n=0;n<300&&!traced->hit;++n)tick();
                projectiles.impact=std::move(originalImpact);
                bf::demand(traced->hit.has_value(),"Deployed weapon failed to produce a live contact before expiry");
                const auto offset=*traced->hit-*traced->launch;
                bf::demand(simd_length(offset)>10,"Deployed shell struck its own emplacement or nearby terrain");
                std::cout<<"DEPLOYED_CONTACT projectile="<<traced->name<<" displacement="<<simd_length(offset)
                    <<" ground_error="<<traced->hit->y-r->terrain.heightAt(traced->hit->x,traced->hit->z)<<'\n';
                if(direct->pickupRadius>0&&std::getenv("OPENBF42_AUDIT_ITEM_PICKUP")){
                    const auto mountedAmmo=world.weaponAmmo(deployed,mountedGun);
                    const auto& root=graph.nodes.front()->object;
                    input={};input.use=true;tick(input);
                    bf::demand(!world.driving(),"Could not leave equipment for pickup");
                    for(unsigned n=0;n<65;++n)tick();
                    auto& soldier=human.state().object;
                    const auto previous=graph.nodes.front()->object.worldPosition();
                    if(!carriedPco)soldier.setPhysicsPosition(previous+bf::V3{0,1,0});
                    const int beforePickup=item->firearms().ammo();
                    input={};input.pickup=true;tick(input);
                    bf::demand(item->firearms().ammo()==beforePickup+1&&world.modelRemoved(deployed),
                        "Pickup did not return one round and withdraw the deployed object");
                    input={};input.seat=itemSlot;tick(input);
                    for(unsigned n=0;n<75;++n)tick();
                    bf::demand(world.soldierInventory()->selectedItem()==item&&item->enabled(),"Recovered hand item could not be selected");
                    bool foundRoof=false;
                    bf::CollisionTraversalContext context;
                    for(size_t index=0;index<world.modelCount()&&!foundRoof;++index){
                        if(world.modelRemoved(index)||world.modelDestroyed(index))continue;
                        auto& g=world.dynamics(index).graph;
                        if(g.model.nodes.front().type!="playercontrolobject")continue;
                        auto& hull=g.nodes.front()->object;
                        auto* geometry=bf::objectQueryGeometry(hull,context);
                        if(!geometry||!geometry->faces)continue;
                        const auto centre=hull.worldPosition();
                        const float radius=hull.boundingRadius(context);
                        const bf::V3 start=centre+bf::V3{0,radius+1,0},ray={0,-2.f*(radius+1),0};
                        auto hit=geometry->faces->query(hull.worldTransform(),start,ray,0);
                        if(!hit)continue;
                        const auto forward=soldier.worldTransform().columns[2].xyz*direct->rootOffset.z;
                        soldier.setPhysicsPosition(hit->point+bf::V3{0,1,0}-forward);
                        const auto shots=world.weaponShots();
                        input={};input.fire=true;tick(input);
                        for(unsigned n=0;n<75;++n)tick();
                        bf::demand(world.weaponShots()==shots&&world.modelRemoved(deployed)&&item->firearms().ammo()==beforePickup+1,
                            "A deployment through vehicle geometry spent ammunition or activated the object");
                        foundRoof=true;
                    }
                    bf::demand(foundRoof,"No live collision roof for the placement veto");
                    const float y=r->terrain.heightAt(previous.x,previous.z);
                    soldier.setPhysicsPosition({previous.x,y+1.4f,previous.z});
                    input={};input.fire=true;tick(input);
                    for(unsigned n=0;n<100&&world.modelRemoved(deployed);++n)tick();
                    bf::demand(!world.modelRemoved(deployed)&&world.modelCount()==models+1&&
                        &world.dynamics(deployed).graph.nodes.front()->object==&root&&world.weaponAmmo(deployed,mountedGun)==mountedAmmo,
                        "Redeployed equipment lost its mounted ammunition or object identity");
                    std::cout<<"EQUIPMENT_PICKUP returned=1 roof_veto=1 retained_identity=1 mounted_ammo="<<mountedAmmo.value_or(-1)<<'\n';
                }
            }
        }else{
            bf::demand(positions.empty(),"Seatless deployed object unexpectedly exposes a control station");
            capture("deployed");
        }
    }
    std::cout<<"PASS handheld121 "<<wanted<<" actual_team="<<team<<" kit="<<kitName<<" slot="<<itemSlot<<" shots="<<world.weaponShots()-before<<" new_models="<<world.modelCount()-models<<'\n';
}
