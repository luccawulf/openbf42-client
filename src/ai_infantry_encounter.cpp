// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_infantry_encounter_internal.hpp"
#include "game_profile.hpp"
#include "ai_cover_selection.hpp"
#include "ai_infantry_objective.hpp"
#include "ai_server_playing.hpp"
#include "ai_main_level_commands.hpp"
#include "conquest_object.hpp"
#include "projectile_damage.hpp"
#include "soldier_armed_visual.hpp"
namespace bf {
namespace {
template<class Registry>void declarations(Vfs& assets,const std::string& script,Registry& registry){
    AiStartupConsole con([&](const std::string& path)->std::optional<std::string>{if(assets.contains(path))return assets.text(path);return {};},
        [&](const AiStartupCommand& c){auto r=registry.command(c.name,c.args,{c.source.file,c.source.line});
            return AiStartupCommandResult{r.status==AiCommandStatus::Applied?AiStartupCommandStatus::Applied:
                r.status==AiCommandStatus::Rejected?AiStartupCommandStatus::Rejected:AiStartupCommandStatus::Unsupported,r.diagnostic};});
    if(!con.run({script})||!con.diagnostics.empty())throw std::runtime_error("Encounter declaration failed in "+script);
}
}
AiEncounterWorld::AiEncounterWorld(Vfs& assets,const Terrain& t,const Scene& scene,bool practiceMode)
    :terrain(t),practice(practiceMode),pool({[this]{return originalSpawnRandom(seed);},uniform}),
    paths(assets,t.prefix+"/",{t.worldSize,t.worldSize}),navTerrain(originalAiPatchTerrain(t)),
    fog(WorldFog::load(assets.text(t.prefix+"/init.con"))),cameras(SoldierPoseCameras::load(assets.text("objects/soldiers/common/commonsoldierdata.inc"))),
    materials(loadContactMaterials(assets,bf::gamePath("game/materialmanagerdefine.con"))),damage(DamageMaterials::load(assets)),
    deployment(SoldierSpawnCatalog::load(assets,t.prefix,VehicleModels{},"singleplayer")),
    kits(SoldierInventoryCatalog::load(assets,{deployment.kits.at({2,1}),deployment.kits.at({1,1})})),
    objectHierarchy(scene.aiHierarchy),catalog(VehicleWeaponCatalog::load(assets,kits.weaponProjection(),{},&objectHierarchy)),
    scenery(scene,t.worldSize),collision(t.worldSize,materials.materials),projectiles(catalog,t,materials.materials,&random,practiceMode?&ids:nullptr),
    hand(templates,guns,[this](const auto& weapon){return projectiles.initializeAiWeaponProjectile(weapon,now,now);},clock),
    actors(assets,t,scene,materials.materials,damage,ids),
    primary(live,templates,paths,aiKits,hand,{clock,portals.mobileServices(),
        [this](int side,bool unit,uint32_t h){grids->grid(side,unit).addInfo(h);},
        [this](int side,bool unit,uint32_t h){grids->grid(side,unit).removeInfo(h);},
        [this](int side,bool unit,uint32_t h){grids->grid(side,unit).updatePosition(h);}}),
    knowledge(live,primary,{clock,[this]{return gridSettings.sides();},
        [this](int side,bool unit,uint32_t h){grids->grid(side,unit).addInfo(h);},
        [this](int side,bool unit,uint32_t h){grids->grid(side,unit).removeInfo(h);},
        [this](int side,bool unit,uint32_t h){grids->grid(side,unit).safeRemoveInfo(h);},
        [this](int side,bool unit,uint32_t h){grids->grid(side,unit).addAndUpdatePosition(h);},{}}),
    sight(assets,t,scene,uniform){
    declarations(assets,"objects/soldiers/common/ai/objects.con",templates);
    declarations(assets,"objects/items/basekit/ai/objects.con",aiKits);
    std::set<std::string> loaded;
    for(auto& e:kits.items)if(e.second.properties.count("aitemplate")&&!e.second.properties.at("aitemplate").empty()){
        auto file=(std::filesystem::path(e.second.source).parent_path()/"ai/weapons.con").string();
        if(loaded.insert(file).second)declarations(assets,file,guns);
    }
    paths.bindAStarResources(pool);
    auto read=[&](const std::string& p)->std::optional<std::string>{if(assets.contains(p))return assets.text(p);return {};};
    AiStartupConsole nav(read,[&](const AiStartupCommand& c){return paths.dispatch(c);});nav.relativePaths=true;
    AiStartupInvocation start{t.prefix+"/aipathfinding.con"};start.args[0]="host";demand(nav.run(start),"Encounter path declarations failed");
    AiStartupConsole base(read,[&](const AiStartupCommand& c){
        auto r=capacity.dispatch(c);
        if(r.status==AiStartupCommandStatus::Unsupported&&capacity.radio())r=capacity.radio()->dispatch(c);
        return r;
    });
    base.relativePaths=true;base.constant=originalAiStartupConstant;
    demand(base.run({bf::gamePath("game/aidefault.con")})&&capacity.radio(),"Encounter requires original AI capacity and radio");
    if(practice)trackedProjectiles=std::make_unique<AiBotProjectileSlots>([this]{return capacity.maximumBots();},
        [](const ObjectNode& o){return const_cast<ObjectNode&>(o).worldPosition();});
    if(practice)declarationOwners=std::make_unique<AiServerSpawnBehaviorCatalog>(live,[this]{return capacity.maximumBots();});
    AiStartupConsole entries(read,[&](const AiStartupCommand& c){
        auto r=settings.dispatch(c);
        if(r.status==AiStartupCommandStatus::Unsupported)r=behaviors.dispatch(c);
        return r.status==AiStartupCommandStatus::Unsupported?morals.dispatch(c):r;
    });
    demand(entries.run({bf::gamePath("game/AIBehaviours.con")}),"Encounter interpreter declaration failed");
    AiStartupConsole gridSetup(read,[&](const auto& c){
        auto r=gridSettings.dispatch(c);
        if(r.status==AiStartupCommandStatus::Unsupported)r=worldMapSettings.dispatch(c);
        if(practice&&r.status==AiStartupCommandStatus::Unsupported)r=originalAiBotScheduleSettings(c,[this]() -> auto& {return manager.config;});
        if(practice&&r.status==AiStartupCommandStatus::Unsupported)r=practiceSettings.dispatch(c);
        if(practice&&canonical(c.name)=="ai.saienable"&&c.args.size()==1){
            demand(c.args[0]=="0"||c.args[0]=="1","Unsupported strategic enable value");
            practicePolicy.strategicEnabled=uint8_t(c.args[0]=="1");return AiStartupCommandResult{AiStartupCommandStatus::Applied,{}};
        }
        return r;
    });
    gridSetup.relativePaths=true;gridSetup.constant=originalAiStartupConstant;
    demand(gridSetup.run({bf::gamePath("game/aidefault.con")})&&gridSetup.run({t.prefix+"/ai.con",{"host"}}),
        "Missing infantry environment grid settings");
    AiEnvironmentGridSources shape{[this]{return gridSettings.sides();},[this]{return gridSettings.dimension();},
        [&t]{return t.worldSize;},[&t]{return t.worldSize;},{}};
    grids=std::make_unique<AiEnvironmentGrids>(shape,AiInformationGridProviders{live.handles(),
        [this](void* raw)->const AiSpawnWorldPosition&{
            if(auto* r=live.identify(raw))return gridPositions[raw]=r->position();
            auto* k=knowledge.world().identify(raw);demand(k,"Unknown encounter grid position");return k->position();
        },
        [this](void* raw){
            if(auto* r=live.identify(raw)){
                if(!(r->flags&1u))return 0.f;
                if(auto* c=sight.coverInfo(*r))return c->physical->radius();
                return primary.physical(*r->object).radius(r->handle);
            }
            auto* k=knowledge.world().identify(raw);demand(k,"Unknown encounter grid radius");
            if(!(k->flags()&1u))return 0.f;
            return knowledge.physical(knowledge.world().getInformation(k->object(),k->observerSide())).radius();
        },
        [this](void* raw){
            if(auto* r=live.identify(raw)){(void)r->sort();return;}
            auto* k=knowledge.world().identify(raw);demand(k,"Unknown encounter grid sort");(void)k->sort();
        }});
    sight.bindActors(owners,actors,live,primary,knowledge,map,manager,clock);
    projectiles.configureWorld(&scenery,&collision);
    projectiles.controlledObjectForPlayer=[this](int id)->ObjectNode*{auto* o=owners.find(id);return o&&o->player.alive?&o->soldier()->state().object:nullptr;};
}
AiEncounterWorld::~AiEncounterWorld(){
    primary.clear();
    for(auto& owner:owners.records())if(auto* soldier=owner->soldier()){
        owner->hand.resetHeldState();actors.remove(*soldier);
    }
}
void AiEncounterWorld::spawn(size_t i,const M4& placement,bool bot,bool spawnPoint){
    RespawnPlayer player;player.id=int(i+1);player.team=i?1:2;
    auto& owner=owners.add(player,bot);IndependentSoldierSpawn req;
    req.playerId=player.id;req.team=player.team;req.soldierTemplate=deployment.soldierTemplates.at(player.team);
    req.kitTemplate=deployment.kits.at({player.team,1});req.creationWorld=placement;
    auto actor=actors.create(req);auto& visual=actors.definition(*actor);auto& root=actor->state().object;
    actor->finishRootSpawn(spawnPoint?originalSoldierSpawnPosition(placement):placement.columns[3].xyz,{});portals.registerPassing(root,visual.portalPassing.coordinate);
    primary.construct(AiSoldierBinding::forActor(owner,*actor),visual);primary.initialize(root);
    if(bot)owner.replaceOwnedSoldier(std::move(actor));
    else {humanLife=std::move(actor);owner.bindLocalSoldier(*humanLife);}
    actors.enterCrew(owner,[&]{owner.soldier()->setFirstPersonAnimation(!bot);});
    primary.enter(root,owner.player.team);knowledge.attachEntered(root);
    owner.player.alive=true;
    auto& inv=owner.hand.inventory;inv=std::make_unique<SoldierInventory>(kits,catalog,nullptr,&random);
    inv->observeItems([this](HandWeaponState& item){
        auto id=nextPool++;pools.emplace(&item,id);
        if(!item.firearms().definition().projectile.empty())projectiles.prepareWeaponPool(id,item.firearms().definition());
        hand.initialize(item);
    },[this](HandWeaponState& item){hand.remove(item);projectiles.releaseWeaponPool(pools.at(&item));pools.erase(&item);});
    inv->constructKitItems(req.kitTemplate);auto geometry=inv->kit()->worldGeometry;demand(bool(geometry),"Encounter kit has no geometry");
    owner.hand.kitOwner=uint64_t(1)<<32|i;
    owner.hand.kitRoot=&scenery.addMeshRoot(owner.hand.kitOwner,geometry->mesh,geometry->geometry,geometry->scale,ObjectNode::rootFlag|0x400,kitTemplateClass);
    for(auto& entry:inv->items())entry.second->bindZoom(&owner.hand.zoom);
    inv->constructItemObjectPoses(*owner.hand.kitRoot);inv->bindItemObjectOwner(root);
    inv->pickupRetained(now,0,[&]{
        owner.soldier()->resetDefaultAnimations();return owner.soldier()->lowerAnimation()->flags();
    },[&]{primary.updateObject(root);primary.initializeKit(root,originalAiKitType(inv->kit()->type));});
}
void AiEncounterWorld::registerOpponents(){
    for(size_t i=0;i<bots.size();++i){
        auto& bot=bots[i];auto& owner=actor(i);if(!owner.bot)continue;
        bot.isDead=[&owner]{return !owner.player.alive;};
        bot.side=[&owner]{return owner.player.team;};
        bot.lod=[]{return 0;}; // Both encounter participants explicitly run at Full.
        bot.currentEquipment=[this,&owner]{return live.information(owner.soldier()->state().object);};
        botPlayers[i].vehicle=[&owner]{return &owner.soldier()->state().object;};
        manager.add(bot,false);
    }
    rebuildBotMap();
}
void AiEncounterWorld::rebuildBotMap(){
    AiBotObjectMapServices binding;
    binding.player=[this](AiBotRuntimeEntry& entry)->const AiBotObjectMapPlayer&{
        for(size_t i=0;i<bots.size();++i)if(&bots[i]==&entry)return botPlayers[i];
        throw std::runtime_error("Encounter player has no registered bot");
    };
    binding.objectAi=[this](ObjectNode& o)->std::optional<const void*>{return primary.identity(o);};
    binding.pluginFlags=[this](const void* identity){
        for(auto& owner:owners.records())if(primary.identity(owner->soldier()->state().object)==identity)
            return templates.definition(actors.definition(*owner->soldier()).aiTemplate)->pluginMask;
        throw std::runtime_error("Unknown encounter AI object");
    };
    map.rebuild(manager,binding);
}
void AiEncounterWorld::stepBotManager(float dt){
    practiceClock.tick(dt);
    const double base=practicePolicy.systemQuotient*practiceClock.timeIncrease();
    practiceClock.beginAction();
    AiBotRuntimeProviders p;
    p.capturePlanClock=[this]{return &practiceClock;};p.budgetTime=budgetTime;
    p.botSkill=[this]{return practiceSettings.botSkill;};
    p.buildObjectMap=[this]{rebuildBotMap();};
    // Direct infantry projectiles use the ordinary Soldier damage pipeline.
    // This mode has no virtual hit source enqueuing BotInfo damage.
    AiEnvironmentGlobals environment;
    p.updateDamages=[&]{AiServerBotDamageServices s;s.environment=&environment;originalAiUpdateBotDamages(manager,s);};
    p.pathfinding=[this](double budget){pathScheduler.action(map,manager.config,budget,budgetTime);};
    p.hearing=[this](double budget){hearing->dispatch(budget);};
    // The practice order takes the SAI's place. Preserve Wake's original bot
    // share of the frame; its unused strategic time does not go to these bots.
    trackedProjectiles->update();
    manager.action(practicePolicy.botBudget(base),p);
    capacity.radio()->update(capacity.maximumBots(),practiceClock);
}
struct AiInfantryEncounter::Impl {
    AiInfantryEncounter& presentation;
    std::unique_ptr<VehicleModels> flagModels;
    std::vector<std::unique_ptr<ConquestFlagObject>> flags;
    AiEncounterWorld world;
    std::unique_ptr<AiInfantryObjective> objective;
    std::array<std::unique_ptr<AiEncounterFire>,2> plans;
    std::array<std::unique_ptr<SoldierArmedVisual>,2> visuals;
    std::vector<AiEncounterShot> events;
    std::array<uint64_t,2> roundsFired{};
    Impl(AiInfantryEncounter& output,Vfs& assets,const Terrain& terrain,const Scene& scene,AiEncounterMode mode)
        :presentation(output),world(assets,terrain,scene,mode==AiEncounterMode::FlagObjective){
        auto& w=world;
        if(mode==AiEncounterMode::FlagObjective){
            w.sight.configureCovers(w.objectHierarchy,w.live,*w.grids,w.clock);
            objective=std::make_unique<AiInfantryObjective>(assets,terrain,w.paths,w.deployment,w.capacity.maximumBots());
            flagModels=std::make_unique<VehicleModels>(VehicleModels::load(assets,terrain.prefix,"singleplayer"));
            for(const auto& point:objective->game().catalog().points){
                auto flag=std::make_unique<ConquestFlagObject>(*flagModels,point,point.team);
                w.collision.addInitialStatic(flag->graph());flags.push_back(std::move(flag));
            }
            w.spawn(0,objective->spawn(0),false,true);w.spawn(1,objective->spawn(1),true,true);
        }else{
            // Scenario deployment, in the same coordinate system as Wake's soldier
            // path map. The actors receive no subsequent position or aim correction.
            const auto* soldier=w.templates.definition("Soldier");
            demand(soldier&&soldier->plugins[2]&&soldier->plugins[2]->mobile,"Encounter requires authored infantry navigation");
            const auto maps=w.paths.localVehicle(soldier->plugins[2]->mobile->vehicleNumber);const auto& grid=maps.map->level(maps.minimumLevel);
            constexpr unsigned x=1406,z=705,endZ=745;
            for(unsigned zz=z;zz<=endZ;++zz)for(unsigned xx=x-2;xx<=x+2;++xx)
                demand(!grid.pixel(xx,zz),"Wake encounter corridor changed on the soldier path map");
            V3 a={float(x),w.navTerrain.height(x,z)+1,float(z)};
            V3 b={float(x),w.navTerrain.height(x,endZ)+1,float(endZ)};
            AiMapPosition ma{},mb{};
            demand(originalAiEncodeMapPosition(*maps.strategicMap,grid,{x,0,z},ma)&&
                originalAiEncodeMapPosition(*maps.strategicMap,grid,{x,0,endZ},mb),"Encounter deployment is outside navigation");
            demand(a.y>terrain.waterLevel&&b.y>terrain.waterLevel,"Encounter deployment is submerged");
            w.spawn(0,placementTransform(a,{}),mode==AiEncounterMode::Spectator);
            w.spawn(1,placementTransform(b,V3{180,0,0}),true);
        }
        w.registerOpponents();
        if(objective)w.hearing=std::make_unique<AiInfantryEncounterHearing>(w);
        for(size_t i=0;i<2;++i){
            auto& o=w.actor(i);auto* item=o.hand.inventory->selectedItem();
            if(o.bot){
                plans[i]=std::make_unique<AiEncounterFire>(w,i,bool(objective));
                if(objective){
                    plans[i]->forwardReload=[this,&o](const HandWeaponState&){
                        if(auto* item=o.hand.inventory->selectedItem())reloadMessage(o,*item);
                    };
                    objective->issueOrder(*plans[i],w.uniform);
                }
            }
            o.hand.zoom.handOffsetTarget=item->definition().cameraPosition;
            visuals[i]=std::make_unique<SoldierArmedVisual>(assets,w.actors.animationStates(),o,w.actors.body(*o.soldier()),!o.bot);
            for(const auto& [slot,held]:o.hand.inventory->items())
                o.hand.sounds[slot]=std::make_unique<VehicleWeaponSoundState>(
                    held->firearms().definition().soundScripts,[this]{return originalSpawnRandom(world.seed);});
            o.hand.presentedSlot=o.hand.inventory->selectedIndex();
            o.hand.inventory->observeSelection([this,&o,i](int slot){
                auto& hand=o.hand;
                if(hand.world){
                    auto& old=*hand.inventory->items().at(hand.presentedSlot);
                    sounds(hand.sounds.at(hand.presentedSlot)->stop(handSoundOwner(old),*hand.world));
                    hand.world.reset();
                }
                hand.presentedSlot=slot;
                hand.zoom.handOffsetTarget=hand.inventory->selectedItem()->definition().cameraPosition;
                visuals[i]->selectionChanged();
            });
            o.soldier()->observeDeath([this,&o]{o.player.alive=false;world.actors.releaseDeadCrew(o);});
        }
        if(objective){
            w.projectiles.aiFired=[this](const auto& projectile){
                if(!projectile.firingPlayer)return;
                for(size_t i=0;i<plans.size();++i)if(plans[i]&&world.actor(i).player.id==*projectile.firingPlayer)
                    plans[i]->firedProjectile(projectile);
            };
            w.projectiles.aiTimeout=[this](const auto& projectile){
                if(!projectile.firingPlayer)return;
                for(size_t i=0;i<plans.size();++i)if(plans[i]&&world.actor(i).player.id==*projectile.firingPlayer)
                    plans[i]->projectileTimeout(*projectile.objectId);
            };
        }
        w.projectiles.event=[this](const auto& e){if(presentation.weaponEvent)presentation.weaponEvent(e);};
        w.projectiles.soundEvent=[this](const auto& e){if(presentation.weaponSound)presentation.weaponSound(e);};
        w.projectiles.impact=[this](uint64_t id,const VehicleProjectileDefinition& def,V3 launch,ObjectNode& source,
            const PointProjectileHit& hit,VehicleDynamics*,size_t,bool objectHit){
            SoldierPreview* soldier=nullptr;
            for(const auto& o:world.owners.records())if(reinterpret_cast<uintptr_t>(&o->soldier()->state().object)==hit.target)soldier=o->soldier();
            ProjectileImpactInputs input;input.projectileRootPosition=source.worldPosition();input.relativePoint=hit.relativePoint();
            input.launchPosition=launch;input.velocity=hit.relativeVelocity;input.normal=hit.normal;input.attackerMaterial=hit.sourceMaterial;
            input.targetMaterial=hit.targetMaterial;input.objectHit=objectHit;
            if(soldier){input.targetArmor=soldier->obstacleArmor();input.sameRoot=&source.root()==&soldier->state().object.root();}
            auto plan=originalProjectileImpact(def,world.damage,input);
            if(plan.collisionEffect&&presentation.weaponEvent){
                VehicleWeaponEvent e;e.kind=VehicleWeaponEvent::Kind::Impact;e.owner=id;e.world=collisionEffectTransform(plan.point,plan.normal);
                e.velocity=hit.relativeVelocity;e.attackerMaterial=input.attackerMaterial;e.targetMaterial=input.targetMaterial;
                e.angle=plan.absoluteCosine;e.speed=plan.speed;e.effectSelectionAngle=plan.effectSelectionAngle;presentation.weaponEvent(e);
            }
            if(plan.giveDirectDamage&&soldier)soldier->damageAt(plan.directDamage,plan.damageOrigin);
            // The server sends object contacts to AICollisionHandler +8. A
            // terrain/water miss uses +0x18 (shooter correction only).
            if(objective&&plan.collisionEffect){
                const auto projectile=world.projectiles.projectileForRoot(source);
                if(projectile&&projectile->firingPlayer)if(auto* shooter=world.owners.find(*projectile->firingPlayer)){
                    if(plan.giveDirectDamage&&soldier&&projectile->firingWeapon)
                        for(size_t i=0;i<plans.size();++i)if(plans[i]&& &world.actor(i)==shooter)
                            plans[i]->projectileDamage(*projectile->firingWeapon,soldier->state().object);
                    if(objectHit)for(size_t i=0;i<plans.size();++i)if(plans[i]&&world.actor(i).soldier()==soldier)
                        plans[i]->observeProjectile(AiFireObservation::DirectHit,*shooter,source.worldPosition());
                    for(size_t i=0;i<plans.size();++i)if(plans[i]&& &world.actor(i)==shooter)
                        plans[i]->projectileContact(*projectile->objectId,soldier?&soldier->state().object:nullptr,plan.point,objectHit);
                    if(objectHit)for(auto& actor:plans)if(actor)actor->observeProjectile(AiFireObservation::IndirectHit,*shooter,source.worldPosition());
                }
            }
        };
    }
    ~Impl(){world.projectiles.aiFired={};world.projectiles.aiTimeout={};}
    void sounds(const std::vector<GameplaySoundEvent>& events){
        if(presentation.weaponSound)for(auto& e:events)presentation.weaponSound(e);
    }
    void begin(SoldierPlayerOwner& owner,SoldierPreviewInput in,bool fire,bool alt){
        auto* s=owner.soldier();
        auto* item=owner.hand.inventory->selectedItem();
        s->setItemReady(item->ready());in.fire=fire&&item->animationReady();in.alternateFire=alt&&item->alternateAnimationReady();
        if(!owner.bot){
            const auto recoil=owner.hand.recoil.sample(item->definition().poseDeviation.at(s->pose()));
            in.recoilX=recoil[0];in.recoilY=recoil[1];
        }
        s->observeHandWeaponInput([item,in](unsigned pose,bool jumping){
            item->updateDeviation({in.forward,in.strafe,in.mouseX,in.mouseY,pose,jumping});
        });
        demand(s->beginPlayerSimulation(in),"Encounter soldier refused decoded action");
    }
    uint64_t handSoundOwner(HandWeaponState& item)const{
        return (uint64_t(0x5e)<<48)|(world.pools.at(&item)<<8);
    }
    void weaponChildren(size_t index,VehicleWeaponEvent::Kind kind){
        if(!presentation.weaponEvent)return;
        auto& owner=world.actor(index);
        auto* item=owner.hand.inventory?owner.hand.inventory->selectedItem():nullptr;
        if(!item||!item->enabled())return;
        auto* soldier=owner.soldier();
        const auto& children=item->firearms().definition().childEffects;
        const auto held=item->objectPose().worldTransform();
        const auto source=handSoundOwner(*item);
        for(size_t n=0;n<children.size();++n){
            VehicleWeaponEvent e;e.kind=kind;e.owner=source+n+1;e.effect=children[n].effect;
            e.emitterParent={WeaponEffectParent::Kind::Soldier,index};
            e.world=originalMatrixMultiply(children[n].relative,held);
            e.velocity=soldier->state().physics.velocity;presentation.weaponEvent(e);
        }
    }
    void reloadMessage(SoldierPlayerOwner& owner,HandWeaponState& item){
        auto* soldier=owner.soldier();auto& state=item.firearms();
        if(soldier->dead()||(soldier->lowerAnimation()->flags()&2))return;
        if(item.reload(!owner.bot)&&!state.definition().soundScripts.empty()&&presentation.weaponSound){
            GameplaySoundEvent event;event.owner=handSoundOwner(item);event.performance=state.definition().soundScripts.front();
            event.patches={1};event.pose=item.objectPose().worldTransform();event.position=event.pose->columns[3].xyz;presentation.weaponSound(event);
        }
        if(state.reloadRemaining()==state.definition().reloadTime)soldier->triggerReloadAnimation();
    }
    void weapon(size_t index,SoldierPreviewInput in,bool fire,bool alternate,bool reload){
        auto& w=world;auto& o=w.actor(index);auto* s=o.soldier();auto& inventory=*o.hand.inventory;
        auto& item=*inventory.selectedItem();auto& state=item.firearms();auto& root=s->state().object;
        const auto handle=w.live.information(root)->handle;const auto camera=o.bot?w.primary.control(root).cameraTransformation(handle):s->cameraWorld();
        const M4 held=item.objectPose().worldTransform();o.hand.world=held;
        const auto id=w.pools.at(&item),soundId=handSoundOwner(item);
        auto& sound=*o.hand.sounds.at(item.definition().itemIndex);
        const float fireBefore=state.fireRemaining(),heatBefore=state.overheatRemaining();
        VehicleWeaponFireContext ctx;ctx.inputIndex=w.tick;ctx.cameraObjectWorld=camera;
        ctx.localHumanPlayer=!o.bot;
        if(!o.bot)ctx.calculateSoldierRecoil=[&]{o.hand.recoil.begin(item.definition(),w.tick);};
        ctx.realizeProjectiles=[&](const auto& pending){for(const auto& shot:pending){
            w.projectiles.spawn(w.catalog.projectiles.at(canonical(shot.projectile)),shot,&root,w.now,w.now,id,o.player.id);
            if(objective)for(auto& plan:plans)if(plan)plan->observeProjectile(AiFireObservation::Shot,o,shot.world.columns[3].xyz);
            ++roundsFired.at(index);
            events.push_back({shot.world.columns[3].xyz,simd::normalize(shot.velocity),index});
        }};
        ctx.fireChildren=[&]{weaponChildren(index,VehicleWeaponEvent::Kind::Muzzle);};
        const bool forwarded=!s->dead()&&!(s->lowerAnimation()->flags()&2);
        const auto reloadCurrent=[&]{reloadMessage(o,item);};
        ctx.forwardReloadMessage=reloadCurrent;
        const uint32_t before=state.fireSerial();
        item.fire(fire,forwarded,held,s->state().physics.velocity,-14.73f,30,&ctx);
        sounds(sound.observeInput(fire&&forwarded&&state.reloadRemaining()<=0,fireBefore,
            heatBefore,state.fireSerial()!=before,soundId,held));
        if(forwarded&&alternate)item.alternateFire(true,true,&ctx);
        if(reload)reloadCurrent();
        // GameServer::checkPlayerTriggers dispatches numbered messages after
        // firing/reloading the previously held item. AI input uses the same bits.
        if(objective&&o.bot&&forwarded)for(unsigned action=14;action<=21;++action)if(o.aiInput.test(action)){
            s->recoveryState().beginMessage();
            const int selected=int(action-13);
            const auto lower=s->lowerAnimation()->flags();
            inventory.selectNumbered(selected,lower,w.now,o.hand.recoil.remaining);
        }
        // As in the normal local player, Fire uses the already-selected camera
        // and starts recoil before this tick's look, stance and aim input.
        if(!o.bot)begin(o,in,fire,alternate);
        VehicleWeaponUpdateCallbacks callbacks;callbacks.forwardReloadMessage=reloadCurrent;
        inventory.update(1.f/30,30,[&]{state.ejectClip();},&callbacks);
        sounds(sound.update(1.f/30,30,state.ammo(),soundId,held));
    }
    void step(const SoldierPreviewInput& human,bool reload){
        auto& w=world;events.clear();constexpr float dt=1.f/30;
        if(objective)w.stepBotManager(dt);
        std::array<AiPlayerInput,2> decisions;std::array<bool,2> living;
        for(size_t i=0;i<2;++i){
            auto& actor=w.actor(i);living[i]=!actor.soldier()->dead();
            if(plans[i])decisions[i]=objective?actor.aiInput:plans[i]->decide();
        }
        ++w.tick;
        for(size_t i=0;i<2;++i){
            auto* s=w.actor(i).soldier();s->setWorldTime(w.now);
            if(!living[i]){s->updateRetainedNormal(dt);continue;}
            const auto& a=decisions[i];SoldierPreviewInput in;in.forward=a.get(3);in.strafe=a.get(0);in.mouseX=a.get(4);in.mouseY=a.get(5);
            in.jump=a.test(9);in.walk=a.test(12);in.prone=a.test(28);in.crouch=a.test(29);
            auto& owner=w.actor(i);if(!owner.bot)in=human;
            const bool fire=owner.bot?a.test(8):in.fire;
            const bool alt=!owner.bot&&in.alternateFire;
            if(owner.bot)begin(owner,in,fire,alt);
            weapon(i,in,fire,alt,owner.bot?a.test(24):reload);
        }
        w.projectiles.updateNormal(dt,w.now,w.now);
        for(size_t i=0;i<2;++i){auto* s=w.actor(i).soldier();if(living[i])s->integratePlayerSimulation();else s->integrateRetained();}
        w.projectiles.integrate();w.scenery.beginFrame();
        auto* a=w.actor(0).soldier();auto* b=w.actor(1).soldier();
        auto ordered=SoldierPreview::prepareGridCohort({a,b});w.collision.beginFrame(*a,{b},&ordered);SoldierPreview::finishGridCohort(ordered);
        w.projectiles.gatherPoints();w.projectiles.gatherBodies();
        for(size_t i=0;i<2;++i)if(!living[i]){auto* s=w.actor(i).soldier();s->gatherRetainedContacts([&](float delta){w.collision.gatherSoldier(*s,delta);});}
        w.projectiles.solvePoints();w.projectiles.solveBodies();
        for(size_t i=0;i<2;++i){auto* s=w.actor(i).soldier();if(living[i])s->finishPlayerSimulation(w.collision.frameStamp(),[&](float delta){w.collision.gatherSoldier(*s,delta);});else s->solveRetainedContacts();
            s->visualUpdate(dt);s->finishAnimationFrame();}
        w.projectiles.finishFrame();
        for(size_t i=0;i<2;++i)weaponChildren(i,VehicleWeaponEvent::Kind::MuzzleMove);
        w.now=double(w.tick)/30;
        for(auto& o:w.owners.records()){
            auto& soldier=*o->soldier();auto& root=soldier.state().object;
            // Authored SimpleObject/Armor expiry, after the retained corpse
            // has finished its final frame. Real and observer-side Known share
            // the original primary destructor's ordered generation release.
            if(soldier.removed())w.primary.remove(root);
            else w.live.updateInformationTime(root,float(w.now));
        }
    }
};
AiInfantryEncounter::AiInfantryEncounter(Vfs& a,const Terrain& t,const Scene& s,AiEncounterMode m):impl_(std::make_unique<Impl>(*this,a,t,s,m)){}
AiInfantryEncounter::~AiInfantryEncounter(){impl_.reset();}
void AiInfantryEncounter::step(){impl_->step({},false);}
void AiInfantryEncounter::step(const SoldierPreviewInput& input,bool reload){
    demand(humanControlled(),"Player input requires a playable encounter");impl_->step(input,reload);
}
bool AiInfantryEncounter::humanControlled()const{return !actor(0).bot;}
void AiInfantryEncounter::refreshWeaponVisualPoses(){
    for(size_t i=0;i<impl_->world.owners.records().size();++i)
        if(!actor(i).soldier()->dead())impl_->weaponChildren(i,VehicleWeaponEvent::Kind::MuzzlePose);
}
const ConquestState* AiInfantryEncounter::objectiveGame()const{return impl_->objective?&impl_->objective->game():nullptr;}
const VehicleModels* AiInfantryEncounter::objectiveModels()const{return impl_->flagModels.get();}
size_t AiInfantryEncounter::objectiveIndex()const{demand(bool(impl_->objective),"No active infantry objective");return impl_->objective->pointIndex();}
void AiInfantryEncounter::finishDisplayFrame(float seconds){
    if(impl_->objective){
        std::vector<ConquestPlayer> players;
        for(const auto& owner:impl_->world.owners.records())
            players.push_back({owner->player.id,owner->player.team,owner->player.alive,owner->soldier()->state().object.worldPosition()});
        for(const auto& event:impl_->objective->advance(seconds,players))impl_->flags.at(event.point)->selectTeam(event.team);
    }
    if(humanControlled())if(auto* item=actor(0).hand.inventory->selectedItem();item&&item->enabled())item->zoom().frame(seconds);
}
const SoldierPlayerOwner& AiInfantryEncounter::actor(size_t i)const{return impl_->world.actor(i);}
const SoldierBodyVisualModel& AiInfantryEncounter::body(size_t i)const{return impl_->world.actors.body(*actor(i).soldier());}
const SoldierFirstPersonModel* AiInfantryEncounter::firstPerson(size_t i)const{return impl_->visuals.at(i)->firstPerson();}
const HandheldModel* AiInfantryEncounter::heldModel(size_t i)const{return impl_->visuals.at(i)->held();}
const std::string& AiInfantryEncounter::soldierTemplate(size_t i)const{return impl_->world.deployment.soldierTemplates.at(actor(i).player.team);}
const std::vector<AiEncounterShot>& AiInfantryEncounter::shotEvents()const{return impl_->events;}
std::vector<VehicleProjectileVisual> AiInfantryEncounter::projectileVisuals(bool inFlightOnly)const{return impl_->world.projectiles.visuals(inFlightOnly);}
std::string AiInfantryEncounter::selectedBehavior(size_t i)const{
    const auto& plan=impl_->plans.at(i);
    return plan?plan->selectedBehavior():std::string{};
}
uint64_t AiInfantryEncounter::shots(size_t i)const{return impl_->roundsFired.at(i);}
uint64_t AiInfantryEncounter::frames()const{return impl_->world.tick;}
double AiInfantryEncounter::time()const{return impl_->world.now;}
}
