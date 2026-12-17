// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_spawned_bot.hpp"
#include "ai_server_bot_movement.hpp"
#include "ai_infantry_encounter_sight.hpp"
#include "player_ownership.hpp"
#include "soldier_preview.hpp"
#include "ai_goto_waypoint.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_strategic_side.hpp"

namespace bf {
namespace {
AiInformationGrid& grid(const AiServerSoldierWorldSources& p,int side,bool primary){
    auto* grids=p.grids ? p.grids() : nullptr;
    demand(grids,"Soldier Information requires the published BFEnvironment grids");
    return grids->grid(side,primary);
}
AiSoldierPrimaryServices primaryServices(const AiServerSoldierWorldSources& p){
    return {p.time,p.portals,
        [&p](int side,bool primary,uint32_t h){grid(p,side,primary).addInfo(h);},
        [&p](int side,bool primary,uint32_t h){grid(p,side,primary).removeInfo(h);},
        [&p](int side,bool primary,uint32_t h){grid(p,side,primary).updatePosition(h);}};
}
AiSoldierKnowledgeServices knowledgeServices(const AiServerSoldierWorldSources& p){
    return {p.time,p.numberOfSides,
        [&p](int side,bool primary,uint32_t h){grid(p,side,primary).addInfo(h);},
        [&p](int side,bool primary,uint32_t h){grid(p,side,primary).removeInfo(h);},
        [&p](int side,bool primary,uint32_t h){grid(p,side,primary).safeRemoveInfo(h);},
        [&p](int side,bool primary,uint32_t h){grid(p,side,primary).addAndUpdatePosition(h);},
        p.sectorInformation};
}
}
AiServerSoldierWorld::AiServerSoldierWorld(AiLiveInformationWorld& live,const AiTemplateRegistry& templates,
        const AiPathfindingSetup& path,AiKitRegistry& kits,AiHandWeaponWorld& handWeapons,AiServerSoldierWorldSources sources)
    :live_(live),sources_(std::move(sources)),primary_(live,templates,path,kits,handWeapons,primaryServices(sources_)),
      knowledge_(live,primary_,knowledgeServices(sources_)){}
void AiServerSoldierWorld::initialize(SoldierPlayerOwner& player,SoldierPreview& actor,const SoldierVisualDefinition& visual){
    auto& root=actor.state().object;
    if(primary_.construct(AiSoldierBinding::forActor(player,actor),visual)){
        try{primary_.initialize(root);}
        catch(...){primary_.remove(root);throw;}
    }
}
void AiServerSoldierWorld::entered(SoldierPlayerOwner& owner){
    auto* soldier=owner.soldier();
    demand(soldier,"Server soldier entry lacks BFPlayer's attached soldier");
    auto& root=soldier->state().object;
    if(!primary_.identity(root))return;
    if(primary_.enter(root,owner.player.side()))knowledge_.attachEntered(root);
}
void AiServerSoldierWorld::initializeKit(ObjectNode& root,int type){
    if(primary_.identity(root))primary_.initializeKit(root,type);
}
bool AiServerSoldierWorld::remove(ObjectNode& root){return primary_.remove(root);}
float AiServerSoldierWorld::physicalRadius(void* entry){
    if(const auto* real=live_.identify(entry)){
        if(!(real->flags&1u))return 0.f;
        return primary_.physical(*real->object).radius(real->handle);
    }
    auto* known=knowledge_.world().identify(entry);
    demand(known,"Grid radius reached unknown Information");
    if(!(known->flags()&1u))return 0.f;
    const auto handle=knowledge_.world().getInformation(known->object(),known->observerSide());
    return knowledge_.physical(handle).radius();
}

double AiServerSoldierWorld::time()const{
    demand(bool(sources_.time),"Spawned bot requires original game timer");
    return sources_.time();
}

AiServerSpawnedBot::AiServerSpawnedBot(AiRegisteredBot& registered,AiServerSoldierWorld& soldiers,
        AiInterpreterSetup& settings,AiAStarPool& paths)
    :registered_(registered),soldiers_(soldiers),settings_(settings),
      equipment_(soldiers.information(),registered.bot(),paths,equipmentProviders()){}
AiServerVehiclePositions* AiServerSpawnedBot::vehicle(ObjectNode& object)const{
    auto* owner=vehicles_?vehicles_(object):nullptr;
    demand(!owner||owner->owns(object),"Bot equipment resolver returned a different vehicle's owner");
    return owner;
}
const AiUnitProperty& AiServerSpawnedBot::unitProperty(const AiLiveInformation& info){
    if(auto* owner=vehicle(*info.object)){
        auto& unit=owner->unit(*info.object);demand(unit.hasInformation(info),"Vehicle equipment Unit generation changed");
        return unit.property(info.handle);
    }
    auto& unit=soldiers_.primary().unit(*info.object);demand(unit.hasInformation(info),"Soldier equipment Unit generation changed");
    return unit.property(info.handle);
}
AiBotEquipmentProviders AiServerSpawnedBot::equipmentProviders(){
    AiBotEquipmentProviders result;
    result.currentObject=[this]{
        auto& bot=registered_.bot();auto& player=registered_.lifecycle().player();
        auto* root=player.controlledObject();
        AiPlayerAssociationServices associations;
        associations.objectAi=[&](ObjectNode& controlled)->std::optional<const void*>{
            if(auto* owner=vehicle(controlled))return &owner->position(controlled);
            demand(player.soldier() && &controlled==&player.soldier()->state().object,
                "Spawned bot controlled a vehicle without an admitted vehicle AI owner");
            return soldiers_.primary().identity(controlled);
        };
        return AiBotControlledAI{root,bot.player().getCurrentVehicle(associations)};
    };
    result.informationHandle=[this](const AiBotControlledAI& controlled,int side){
        if(auto* owner=vehicle(*controlled.object)){
            demand(&owner->position(*controlled.object)==controlled.identity,"Controlled vehicle AI generation changed");
            auto& world=soldiers_.information();const auto* current=world.attached(*controlled.object);
            demand(current,"Controlled vehicle lost its Information binding");
            demand(current->side==side,"Vehicle equipment needs an observer-side Known generation");
            return world.getOwnInformation(*controlled.object).handle;
        }
        demand(soldiers_.primary().identity(*controlled.object)==controlled.identity,"Controlled AI generation changed");
        return soldiers_.knowledge().world().getInformation(*controlled.object,side);
    };
    result.playerAlive=[this]{return registered_.lifecycle().player().player.alive;};
    result.gameTime=[this]{return soldiers_.time();};
    result.physical=[this](const AiLiveInformation& info)->std::optional<AiBotEquipmentPhysical>{
        if(auto* owner=vehicle(*info.object)){
            // BotMain requests the AIObject's directly owned Physical (slot 1).
            // A secondary passenger can carry a linked IPIPhysical without this.
            if(!owner->position(*info.object).definition.plugins[1])return std::nullopt;
            auto& component=owner->physical();const auto h=info.handle;
            return AiBotEquipmentPhysical{[&component,h]{return component.hasPhysicsEnabled(h);},
                [&component,h](int side){return component.enablePhysics(h,side);},
                [&component,h](int side){return component.disablePhysics(h,side);}};
        }
        if(!(info.flags&1u))return std::nullopt;
        auto& component=soldiers_.primary().physical(*info.object);const auto h=info.handle;
        return AiBotEquipmentPhysical{[&component,h]{return component.hasPhysicsEnabled(h);},
            [&component,h](int side){return component.enablePhysics(h,side);},
            [&component,h](int side){return component.disablePhysics(h,side);}};
    };
    result.resetAllControls=[this]{
        auto& bot=registered_.bot();const auto* info=soldiers_.information().lookup(bot.currentEquipment);
        demand(info,"Control reset lost new equipment");
        originalAiBotResetControls(bot.input,info->types,[this]{return originalAiLiveBotIsDead(registered_.lifecycle().player());},true,true,true);
    };
    return result;
}
void AiServerSpawnedBot::bindSchedule(AiServerSpawnScheduleSources sources){
    auto& bot=registered_.bot();auto& entry=registered_.lifecycle().schedule();
    // isDead and setPlayerAlive are already bound to the actual BFPlayer by registration.
    entry.side=[&bot]{return bot.side;};
    entry.lod=[&bot]{return bot.lod;};
    entry.currentEquipment=[this,&bot]{return soldiers_.information().lookup(bot.currentEquipment);};
    entry.setCurrentEquipment=[&bot](uint32_t h){bot.currentEquipment=h;};
    entry.reset=[this,&bot,&registry=sources.behaviors]{
        // BotMain::reset 0x7032f0. The manager clears current equipment and
        // AIPlayer.alive after this call. Registration and the AI orders live on.
        bot.plan.field23c=false;
        if(bot.plan.plan){bot.plan.plan.reset();bot.plan.invalid=true;}
        bot.orders().clearOrderedTargets();
        for(unsigned i=0;i<registry.botBehaviorCount();++i){
            const auto& row=bot.behaviorSlots.at(i);
            demand(row.has_value(),"Bot reset reached an unwritten original behavior slot");
            if(*row&&(*row)->hasPlanGenerator())(*row)->resetGenerator();
        }
        equipment_.resetPathfinding();
        bot.vision.clearSpotted();bot.classifiedVision={};
        bot.incomingFire.clearIncoming();
        bot.sense.candidates.clear();
        bot.sense.lastScanTime=soldiers_.time()-1000000.;
        bot.sense.nextCandidate=0;bot.sense.phase=0;
    };
    entry.hasPlan=[&bot]{return !bot.plan.invalid;};
    entry.hasDefaultPlan=[&bot]{return bot.plan.defaultPlan;};
    entry.rearm=[this,refill=std::move(sources.weaponRefill)](const AiLiveInformation& i,float amount,int side){
        if(auto* mounted=vehicle(*i.object)){mounted->rearm(i.handle,amount,side);return;}
        soldiers_.primary().armament(*i.object).rearm(i.handle,amount,side,refill);
    };
    entry.updatePlayerAction=[&bot,actions=std::move(sources.playerAction)](bool over){
        originalAiPreparePlayerAction(bot.input,over);bot.player().addInput(bot.input,actions);
    };
    entry.updatePathfinding=[&bot](const double& budget,bool& pending,bool* busy){
        if(bot.movement){
            const auto result=bot.movement->tick(budget);
            pending=result.pending;if(busy)*busy=result.busy;return result.accepted;
        }
        pending=false;if(busy)*busy=false;
        // updatePotentialObstacles0x7048dc clears the restriction vector on
        // exactly this empty retained-map branch, even for a failed Path.
        if(bot.obstacleWorld)bot.obstacleWorld->update();
        else{
            demand(bot.potentialObstacles.empty(),"Assigned path needs the retained nonempty obstacle refresh");
            bot.restrictions.clear();
        }
        auto& path=bot.paths.at(bot.activePath);path.searchBudget=budget;
        demand(bot.activeCache!=4,"Assigned temporary path needs its actual predecessor/continuation");
        if(path.phase==AiBotPathPhase::Ready)return true;
        if(path.phase==AiBotPathPhase::Failed)return false;
        throw std::runtime_error("Assigned strategic/local path needs original goal and AStar continuation");
    };
    entry.executePlan=[this,&bot,&entry,&slots=sources.projectiles,&registry=sources.behaviors,
            altitude=std::move(sources.terrainAltitude)](double){
        demand(bot.interpreter,"Spawned soldier has no current equipment interpreter");
        AiPlanContext context{bot.input,bot.wasDead,[&bot]{return bot.player().getIsAlive();},unsigned(bot.lod),*bot.interpreter,
            bot.fireEntry.get(),bot.fireWrapperEntry.get()};
        context.planeAirborne=[&bot]{return bot.field225;};
        context.planeSpeed=[this,&entry]{
            const auto* info=entry.currentEquipment();
            auto* owner=info?vehicle(*info->object):nullptr;
            demand(owner&&(info->flags&4u),"Plane reset requires its live Mobile Information");
            return owner->mobile().speedMagnitude(info->handle);
        };
        context.boatForwardSpeed=[this,&entry]{
            const auto* info=entry.currentEquipment();
            auto* owner=info?vehicle(*info->object):nullptr;
            demand(owner&&(info->flags&4u),"Boat control requires its live Mobile Information");
            const auto speed=owner->mobile().speed(info->handle);
            const auto forward=info->transformation().columns[2];
            return std::fma(forward.z,speed.z,std::fma(forward.x,speed.x,forward.y*speed.y));
        };
        AiBotPlanProviders plan;
        plan.passedProjectile=[&]{return slots.readForPlan(bot.id(),bot.plan.projectileMemory);};
        plan.removePassedProjectile=[&]{slots.remove(bot.id());};
        plan.currentEquipment=entry.currentEquipment;
        // getCurrentEquipment virtual+d0 is the +a0 load. The later object
        // and pose reads use that same retained word directly, with a fresh
        // generation check at each use (6fa4ec and 7057ec).
        plan.currentObject=entry.currentEquipment;
        plan.equipmentType=[this](const AiLiveInformation& i){return unitProperty(i).equipmentType;};
        plan.refreshUnit=[this](const AiLiveInformation& i){
            if(auto* owner=vehicle(*i.object))owner->unit(*i.object).setTime(i.handle,soldiers_.time());
            else soldiers_.primary().unit(*i.object).setTime(i.handle,soldiers_.time());
        };
        plan.defaultBehavior=[&](int equipment)->std::optional<AiBotDefaultBehavior>{
            const int id=registry.defaultBehavior(equipment);
            if(id<0)return {};
            return bot.decisions().defaultBehavior(unsigned(id),bot.plan);
        };
        plan.isDead=entry.isDead;plan.terrainAltitude=altitude;
        plan.pollRequestedPose=[&]{
            originalAiPollSoldierPose(bot.requestedPose,bot.input,soldiers_.time(),[&]()->std::optional<int>{
                const auto* info=entry.currentEquipment();if(!info)return {};
                if(vehicle(*info->object))return originalAiObjectSoldierPose(false,0);
                auto* actor=registered_.lifecycle().player().soldier();
                demand(actor&&info->object==&actor->state().object,"Requested pose needs the retained soldier generation");
                return originalAiObjectSoldierPose(true,int(actor->pose()));
            });
        };
        originalAiExecuteBotPlan(bot.plan,context,plan);
    };
}
void AiServerSpawnedBot::bindSensing(AiServerSpawnSenseSources sources,AiInfantryEncounterSight* spatialWorld){
    auto& entry=registered_.lifecycle().schedule();auto& bot=registered_.bot();
    const auto clock=sources.budgetTime;
    if(spatialWorld){
        spatialWorld->bindObserverMemory(entry,bot.vision);
        sources.revisit=spatialWorld->memoryPass(registered_.lifecycle().player(),bot.vision,clock,&bot.sense,
            entry.currentEquipment,[&bot,camera=sources.playerCamera]{return bot.player().getCameraTransformation(camera);},&entry);
    }
    auto equipment=equipmentProviders();
    AiBotDecisionServices decision{clock,[this]{return soldiers_.time();},{},std::move(equipment.resetAllControls)};
    AiDecisionEquipmentServices change;
    change.controlledHandle=[current=std::move(equipment.currentObject),handle=std::move(equipment.informationHandle),&bot]()->std::optional<uint32_t>{
        const auto controlled=current();if(!controlled.identity)return {};
        return handle(controlled,bot.side);
    };
    change.updateVehicle=[this](bool* noAI){return equipment_.update(noAI);};
    change.published=[this](uint32_t h){return soldiers_.information().handles().lookup(h)!=nullptr;};
    change.refreshBehaviors=[this]{demand(bool(refreshBehaviors_),"Missing equipment behavior refresh");refreshBehaviors_();};
    change.notifyStrategy=[this]{demand(bool(notifyStrategy_),"Missing strategic equipment notification");notifyStrategy_();};
    entry.decisionMaking=[&bot,decision=std::move(decision),change=std::move(change)](double budget){
        return bot.decisions().decide(budget,bot.plan,decision,change);
    };
    memory_=AiMemoryUpdateServices{std::move(sources.hearing),std::move(sources.revisit),entry.side,
        [this](uint32_t h)->std::optional<AiVisionSideInformation>{
            auto* raw=soldiers_.information().handles().lookup(h);if(!raw)return {};
            if(const auto* real=soldiers_.information().identify(raw))return AiVisionSideInformation{[real]{return real->side;}};
            auto* known=soldiers_.knowledge().world().identify(raw);demand(known,"Memory classification reached unsupported Information");
            return AiVisionSideInformation{[known]{return known->side();}};
        },[this,&entry]()->std::optional<int>{
            const auto* i=entry.currentEquipment();if(!i||!(i->flags&1u))return {};
            if(auto* owner=vehicle(*i->object))return owner->physical().strengthType(i->handle);
            return soldiers_.primary().physical(*i->object).strengthType(i->handle);
        },[this]{return soldiers_.time();}};
    memory_.vision.budgetTime=clock;memory_.hearing.cpuTime=clock;memory_.hearing.aiTime=memory_.aiTime;
    memory_.hearing.lastFireTime=[&bot]{return bot.firing.lastFireTime;};
    listener_={entry.side,[&bot]{return bot.currentEquipment;},&bot.hearing,&memory_.hearing};
    entry.updateMemory=[this,&bot](double budget){
        bot.classifiedVision=originalAiUpdateMemory(budget,bot.hearing,bot.vision,bot.incomingFire,memory_).sight;
    };
    entry.sense=[this,&bot,&entry,spatialWorld,sources=std::move(sources)](double budget){
        AiSenseObserver observer;AiVisionInformation view;M4 camera;V3 position;
        AiBotSenseServices sense;
        sense.cpuTime=sources.budgetTime;sense.aiTime=[this]{return soldiers_.time();};
        sense.botSide=entry.side;sense.viewDistance=sources.viewDistance;
        sense.currentInformation=[this,&entry,&view,&position,&observer]()->const AiSenseObserver*{
            const auto* info=entry.currentEquipment();if(!info)return nullptr;
            view.handle=info->handle;view.actualObjectWorld=[info]{return info->transformation();};
            view.setTime=[this,info](double t){soldiers_.information().updateInformationTime(*info->object,float(t));};
            observer.sight=&view;observer.object=info->object;observer.types=[info]{return info->types;};
            observer.position=[info,&position]()->const V3&{const auto xyz=info->position();position={xyz[0],xyz[1],xyz[2]};return position;};
            return &observer;
        };
        sense.camera=[&]()->const M4&{camera=bot.player().getCameraTransformation(sources.playerCamera);return camera;};
        sense.queryObjects=sources.queryObjects;sense.resolveTarget=sources.resolveTarget;
        sense.target=sources.target;sense.target.botSide=entry.side;
        sense.propagation=sources.propagation;sense.propagation.botSide=entry.side;
        sense.propagation.aiTime=sense.aiTime;sense.propagation.observerIdentity=&entry;
        if(spatialWorld){
            const auto& owner=registered_.lifecycle().player();
            auto* controlled=owner.controlledObject();
            demand(owner.soldier()&&controlled&&(controlled==&owner.soldier()->state().object||
                (owner.soldier()->seated()&&vehicle(*controlled))),"Sight requires the actual controlled soldier or vehicle station");
            spatialWorld->scan(bot.sense,budget,bot.vision,sources.sharedSort,std::move(sense));
        }
        else originalAiSense(bot.sense,budget,bot.vision,sources.sharedSort,sense);
    };
}
bool AiServerSpawnedBot::updateEquipment(){return equipment_.update();}
void AiServerSpawnedBot::bindEquipmentChanges(std::function<AiBotBehaviorSet&()> currentBehaviors,
        std::function<AiStrategicSide*()> currentSide,const AiStrategicAreaRegistry& areas){
    refreshBehaviors_=[this,currentBehaviors=std::move(currentBehaviors)]{
        auto& bot=registered_.bot();
        const auto* own=soldiers_.information().lookup(bot.currentEquipment);
        if(!own||!(own->flags&8u))return;
        AiBotRefresh refresh(soldiers_.information(),bot.decisions(),settings_,currentBehaviors(),bot.interpreter,bot.waypoints,
            [this](const AiLiveInformation& i)->const AiUnitProperty&{return unitProperty(i);});
        refresh.update();
    };
    notifyStrategy_=[this,currentSide=std::move(currentSide),&areas]{
        auto* side=currentSide();
        demand(side&&side->side()==registered_.bot().side,"Equipment change requires the bot's strategic side");
        originalAiChangeStrategicEquipment(*side,int(registered_.lifecycle().index()),areas,
            [this](AiStrategicBot& target){return aliveInformation(target);},
            [this](int type){return settings_.vehicleGroup(type);});
    };
}
void AiServerSpawnedBot::changedVehicle(ObjectNode* previous,bool strategicEnabled){
    auto& player=registered_.lifecycle().player();
    if(previous){
        const auto* ai=soldiers_.information().attached(*previous);
        if(ai){
            auto* owner=vehicle(*previous);demand(owner,"Old PCO AI lost its placed vehicle owner");
            if(owner->position(*previous).definition.plugins[1])
                owner->physical(*previous).enableObjectPhysics(soldiers_.information(),ai->side);
        }
    }
    if(player.aiLifecycle.inTransition||originalAiLiveBotIsDead(player))return;
    equipment_.update();
    demand(bool(refreshBehaviors_),"Living equipment change requires the new authored behaviors");
    refreshBehaviors_();
    registered_.bot().plan.invalid=true;
    if(strategicEnabled)notifyStrategy_();
}
const AiStrategicAliveInformation* AiServerSpawnedBot::aliveInformation(AiStrategicBot& target){
    demand(&target==&registered_.lifecycle().strategic(),"Wrong bot supplied for strategic alive equipment");
    const auto handle=registered_.bot().currentEquipment;
    if(!soldiers_.information().lookup(handle))return nullptr;
    const auto current=[this,handle]()->const AiLiveInformation&{
        const auto* value=soldiers_.information().lookup(handle);
        demand(value,"Strategic alive equipment lost its Information generation");return *value;
    };
    aliveView_.unitType=(current().flags&8u)!=0;
    aliveView_.hasMobile=(current().flags&4u)!=0;
    aliveView_.position=[current]{return current().position();};
    aliveView_.equipmentType=[this,current]{const auto& i=current();return unitProperty(i).equipmentType;};
    aliveView_.mobileVehicleNumber=[this,current]{const auto& i=current();if(auto* owner=vehicle(*i.object))return owner->mobile().searchType(i.handle);return soldiers_.primary().mobile(*i.object).searchType(i.handle);};
    return &aliveView_;
}
bool AiServerSpawnedBot::notify(AiBotBehaviorSet& behaviors,const std::function<bool()>& strategicEnabled,
                                const AiStrategicAliveProviders& strategic){
    auto& bot=registered_.bot();
    AiBotRefresh refresh(soldiers_.information(),bot.decisions(),settings_,behaviors,bot.interpreter,bot.waypoints,
        [this](const AiLiveInformation& i)->const AiUnitProperty&{return unitProperty(i);});
    AiBotSpawnProviders p;
    p.updateBotVehicle=[this]{equipment_.update();};p.updateBot=[&]{refresh.update();};
    p.currentEquipment=[&]{return bot.currentEquipment;};p.strategicAiEnabled=strategicEnabled;
    auto& lifecycle=registered_.lifecycle();auto& player=lifecycle.player();
    if(player.aiLifecycle.inTransition)
        demand(player.soldier()&&player.controlledObject()&&(player.controlledObject()==&player.soldier()->state().object||vehicle(*player.controlledObject())),
            "BotManager reached a controlled vehicle without an admitted vehicle AI owner");
    return lifecycle.spawned(player.controlledObject(),soldiers_.information(),p,strategic);
}
}
