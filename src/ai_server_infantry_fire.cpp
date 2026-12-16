// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_spawn_behaviors.hpp"
#include "ai_infantry_target_context.hpp"
#include "ai_main_construction.hpp"
#include "ai_strategic_area_registry.hpp"
#include "ai_bot_capacity.hpp"
#include "ai_server_bot_movement.hpp"
#include "ai_server_infantry_frame.hpp"
#include "ai_server_vehicle_score.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_infantry_encounter_sight.hpp"
#include "ai_infantry_fire_wrapper.hpp"
#include "player.hpp"
#include "server_soldier_actor.hpp"
#include "terrain.hpp"

namespace bf {
namespace {
struct HostedFirePlan {
    AiInfantryFireSelectionServices selection;
    AiInfantryFireInternalServices internal;
    AiInfantryFireWrapperServices wrapper;
    SoldierPoseCameras cameras;
};
V3 observedPosition(const AiFireTargetInformation& info){
    const auto p=info.real?info.real->position():info.known->position();return {p[0],p[1],p[2]};
}
void bindFirePlan(AiInfantryFireDecisionServices& row,AiChangeObjects targets,AiServerVehiclePositions* station,
        AiRegisteredBot& registered,AiServerSoldierWorld& world,AiMainConstruction& main,
        const AiServerInfantryNavigationWorld& navigation,AiInfantryEncounterSight& sight,
        AiPlayerCameraServices cameras,std::function<float()> viewDistance,AiServerVehicleResolver vehicles,
        std::shared_ptr<AiAimer> indirectAimer,const ServerSoldierActors& actors){
    auto& owner=registered.lifecycle().player();auto& bot=registered.bot();
    auto& root=*owner.controlledObject();auto& primary=world.primary();
    auto* armament=station?nullptr:&primary.armament(root);
    auto* control=station?nullptr:&primary.control(root);
    auto* mobile=station?nullptr:&primary.mobile(root);
    auto bindings=std::make_shared<HostedFirePlan>();
    auto handle=[&bot]{return bot.currentEquipment;};
    auto time=[&world]{return world.time();};
    auto camera=[&bot,cameras]{return bot.player().getCameraTransformation(cameras);};
    auto& internal=bindings->internal;
    auto& aim=internal.conditions.aim;
    aim.information=&world.information();aim.control=control;aim.mobile=mobile;aim.armament=armament;aim.station=station;
    aim.currentHandle=handle;aim.time=time;
    aim.resolve=[targets](uint32_t h){return targets(h);};
    aim.primaryObject=[targets](uint32_t h){const auto* v=targets(h);return v&&v->isPrimary();};
    aim.primaryHandle=[targets,&bot](uint32_t h){const auto* v=targets(h);return v?v->primaryInformation(bot.side):UINT32_MAX;};
    aim.spotted=[&bot](uint32_t h){return bot.vision.find(h);};
    aim.gravity=[]{return Player::gravity;};
    aim.correctAim=[&bot,time]{return originalAiCorrectAim(bot.fireCorrection,bot.firing.lastFireTime,time);};
    aim.recordAim=[&bot](V3 direction,std::optional<V3> p){originalAiRecordAim(bot.fireCorrection,direction,p);};
    aim.setHadPrecisionTime=[&bot](float t){bot.firing.hadPrecisionTime=t;};
    auto& conditions=internal.conditions;
    conditions.side=[&bot]{return bot.side;};conditions.lod=[&bot]{return bot.lod;};
    conditions.player=[camera,viewDistance]()->std::optional<AiConditionPlayer>{return AiConditionPlayer{camera,viewDistance};};
    conditions.sight=&sight.queryWorld();conditions.objectAiIdentity=[&sight](ObjectNode& o){return sight.objectIdentity(o);};
    conditions.objectRadius=[targets](uint32_t h){return targets(h)->radius();};
    conditions.primaryInformation=[targets](uint32_t h,int side)->const AiFireTargetInformation*{
        const auto* v=targets(h);return v?targets(v->primaryInformation(side)):nullptr;};
    internal.mobile=mobile;internal.navigation=&navigation.pathfinding;
    internal.clearContext=[&bot]{bot.clearScriptContext();};internal.time=time;
    internal.side=conditions.side;internal.setHadPrecisionTime=aim.setHadPrecisionTime;
    auto& f=internal.final;f.ownTemplate=station?&station->position(root).definition:&primary.definition(root);f.control=control;f.sharedUniform=navigation.sharedUniform;
    f.fire.currentHandle=handle;f.fire.armament=armament;f.fire.station=station;f.fire.time=time;f.fire.information=&world.information();
    f.fire.botSkill=[&main]{return main.turnSettings().botSkill;};
    f.fire.targetTypes=[&bot,&world]()->std::optional<uint32_t>{
        const auto h=bot.firing.target;
        if(auto* known=world.knowledge().world().lookup(h))return known->types();
        if(auto* real=world.information().lookup(h))return real->types;
        return {};
    };
    f.fire.firingTargetTime=[&bot]{return bot.firing.targetTime.value();};
    f.fire.weaponInput=[&owner]{const auto& input=owner.aiInput;
        return HandWeaponDeviationInput{input.get(3),input.get(0),input.get(4),input.get(5),owner.soldier()->pose(),false};};
    f.objects=[targets](uint32_t h)->std::optional<AiConditionObject>{
        const auto* v=targets(h);if(!v)return {};
        return AiConditionObject{[v]{return observedPosition(*v);},v->mobile?v->mobile->positionEstimate:std::function<V3()>{},v->health};};
    f.targetTypes=[targets](uint32_t h){const auto* v=targets(h);return v->real?v->real->types:v->known->types();};
    f.targetBounds=[&world,vehicles,targets](uint32_t h){
        const auto* v=targets(h);
        auto& object=v->real?*v->real->object:v->known->object();
        auto* vehicle=vehicles(object);
        const auto b=vehicle?(v->real?vehicle->physical(object).localBounds(h):vehicle->knownLocalBounds(h)):
            (v->real?world.primary().physical(object).localBounds(h):world.knowledge().physical(h).localBounds());
        return std::make_pair(b.minimum,b.maximum);
    };
    f.createAim=[aim](uint32_t h,uint64_t mask,int behavior,std::optional<V3> point){return originalAiFirePlanAim(aim,h,mask,behavior,point);};
    f.createLook=[aim](uint32_t h,uint64_t mask,int behavior){
        return std::make_shared<AiLookAtObjectPlan>(aim,h,0.f,[](AiPlanContext&){return false;},mask,behavior);};
    f.notifyTarget=[&bot](uint32_t h,int n){bot.vision.notifyTarget(h,n);};
    f.createTurnTo=[conditions](uint32_t target,float tolerance,uint64_t controls,int behavior){
        return std::make_shared<AiTankTurnToPlan>(target,tolerance,controls,behavior,conditions);};
    internal.createMoveToPoint=[&bot](AiMoveToFindingArguments a){return bot.movement->moveToPoint(std::move(a));};
    internal.createMoveToObject=[&bot,&world,&navigation,targets,vehicles](AiMoveToObjectFindingArguments a){
        return bot.movement->moveToObject(std::move(a),navigation.pathfinding,
            originalAiServerMovementTargets(world,targets,vehicles,bot.side));};
    auto& wrapper=bindings->wrapper;wrapper.station=station;wrapper.information=&world.information();wrapper.known=&world.knowledge().world();
    wrapper.botMap=&main.bots().objectMap();wrapper.manager=&main.bots().runtime();
    wrapper.objectAi=[&sight](ObjectNode& o)->std::optional<const void*>{return sight.objectIdentity(o);};
    wrapper.currentEquipment=handle;wrapper.armament=[&world](const auto& i)->AiSoldierArmament&{return world.primary().armament(*i.object);};
    wrapper.virtualShot=[&bot,&world](const auto& own,uint32_t h,auto& target,unsigned slot,const auto& weapon){
        return world.virtualInfantryShot&&world.virtualInfantryShot(bot,own,h,target,slot,weapon);};
    wrapper.deferVirtualShot=[&bot]{
        const auto& report=bot.decisions().reportDeferredPlan;
        if(!report)return false;
        report("virtual shot","Target LOD and active weapon require virtual-hit simulation");
        return true;
    };
    // Interpreter entries belong to the current equipment. MedicAssist also
    // emits the Fire wrapper and Trigger before the bot ever selects an enemy.
    bot.fireEntry={bindings,&f.fire};
    bot.fireWrapperEntry={bindings,&wrapper};
    auto& selection=bindings->selection;
    selection.navigation=&navigation.pathfinding;selection.mobile=mobile;selection.station=station;
    selection.armament=armament;selection.control=control;selection.physical=station?nullptr:&primary.physical(root);
    selection.cameraPosition=[camera]{return camera().columns[3].xyz;};
    selection.shotsFired=[&owner](const AiHandWeapon& w){return owner.shotsFired(w.item().firearms().definition());};
    selection.mountedShotsFired=[&owner](const VehicleWeaponDefinition& w){return owner.shotsFired(w);};
    selection.weaponPosition=[station,armament,handle](const AiFireWeapon& weapon){
        if(station){
            const auto h=handle();
            for(int i=0;i<8;++i){
                const auto mounted=station->fireWeapon(h,i);
                if(mounted && &mounted->firearm()==&weapon.firearm())return station->fireWeaponPosition(h,i);
            }
            throw std::runtime_error("Indirect fire lost its mounted firearm");
        }
        demand(armament,"Indirect infantry fire requires its actual soldier Armament");
        const auto h=handle();
        for(size_t slot=0;slot<armament->weapons(h).size();++slot)
            if(armament->weapon(h,int(slot)).get()==&weapon)return armament->firePosition(h,int(slot));
        throw std::runtime_error("Indirect fire lost its actual weapon slot");
    };
    selection.indirectLine=[indirectAimer,time,&sight,position=selection.weaponPosition](const AiFireWeapon& weapon,V3 from,V3 to,const std::array<ObjectNode*,3>& ignored){
        AiIndirectLineServices services;
        services.time=time;services.gravity=[]{return Player::gravity;};
        services.weaponPosition=[&weapon,position]{return position(weapon);};
        services.collideLine=[&sight](V3 a,V3 b,const auto& excluded,bool coarse,float scale,bool cover){return sight.blocked(a,b,excluded,coarse,scale,cover);};
        return originalAiHasIndirectLineOfFire(*indirectAimer,weapon.definition(),from,to,ignored,services);
    };
    if(!station){
    auto coverTargets=std::make_shared<AiInfantryTargetInformation>(world.information(),primary,world.knowledge(),actors,owner);
    AiInfantryTakeCoverBehaviorServices coverServices;coverTargets->bindInformation(coverServices);
    auto* grids=world.sources().grids();demand(grids,"Infantry grenade selection requires published information grids");
    coverTargets->bindCoverSelection(coverServices,sight,navigation.pathfinding,*grids,[vehicles](uint32_t h,ObjectNode& node){
        auto* v=vehicles?vehicles(node):nullptr;return v?v->coverSelection(h,node):nullptr;});
    selection.coverInformation=[coverTargets,resolve=coverTargets->coverSelection().resolve](uint32_t h){return resolve(h);};
    }else{
        selection.coverInformation=[&world,&sight,vehicles](uint32_t h)->const AiCoverSelectionInformation*{
            auto* real=world.information().lookup(h);if(real)if(auto* cover=sight.coverInfo(*real))return cover;
            auto* known=world.knowledge().world().lookup(h);if(!real&&!known)return nullptr;
            auto& node=real?*real->object:known->object();auto* vehicle=vehicles(node);
            return vehicle?vehicle->coverSelection(h,node):nullptr;
        };
    }
    selection.sector=[&world,vehicles](uint32_t h){
        auto* real=world.information().lookup(h);auto* known=world.knowledge().world().lookup(h);
        demand(bool(real)!=bool(known),"Grenade sector query lost its actual Information");
        const auto flags=real?real->flags:known->flags();if(!(flags&4u))return UINT32_MAX;
        auto& object=real?*real->object:known->object();
        if(auto* vehicle=vehicles(object))return vehicle->sector(h);
        if(known)return world.knowledge().mobile(h).sector();
        return world.primary().mobile(object).sector(h,[&world](ObjectNode& o,int side)->std::optional<uint32_t>{
            if(!world.information().attached(o))return {};
            return world.information().getSharedInformation(o,side).handle;});
    };
    selection.time=time;selection.sharedUniform=navigation.sharedUniform;
    selection.botRadius=[&bot,station,&root]{
        if(!station)return bot.movement->maximumRemovalDistance();
        auto& physical=station->physical(root);
        const auto h=bot.currentEquipment;
        return originalAiPathRemovalDistance(bot.pathStorage.maximumRemovalDistance,{
            [&]{return physical.sphereLocalOffset(h);},[&]{return root.worldPosition();},
            [&]()->const M4&{return root.worldTransform();},[&]{return physical.smallestRadius(h);}});
    };
    selection.environment.collideLine=[&sight](V3 a,V3 b,const auto& exclude,bool coarse,float scale,bool cover){
        return sight.blocked(a,b,exclude,coarse,scale,cover);};
    selection.environment.sharedUniform=navigation.sharedUniform;
    if(!station){
        for(int pose=1;pose<=3;++pose)bindings->cameras.positions[size_t(pose-1)]=owner.soldier()->aiPoseCameraPosition(pose);
        selection.ownPoseCameras=&bindings->cameras;
    }
    row.selection=&selection;row.internal=&internal;
    auto selectedTarget=[targets,&bot](uint32_t h){
        const auto* target=targets(h);
        if(!target)return h;
        const uint32_t flags=target->real?target->real->flags:target->known->flags();
        return originalAiSelectOccupiedFireTarget(*target,(flags&8u)?&target->unitProperty():nullptr,bot.side,
            [targets](uint32_t id){return targets(id)!=nullptr;},[&bot](uint32_t id){return bot.vision.find(id)!=nullptr;});
    };
    // BBPFireInfantery 695a80..695b10 checks the information's Physical
    // component and this bot's spotted entry. Both Real and Known implement
    // the same interface. Keep the exact generation chosen by the engine.
    auto physicalTarget=[targets,&bot](uint32_t h)->const AiChangeInformation*{
        const auto* target=targets(h);
        if(!target)return nullptr;
        const auto flags=target->real?target->real->flags:target->known->flags();
        if(!(flags&1u))return nullptr;
        demand(!target->known||target->known->observerSide()==bot.side,"Hosted Fire target belongs to another side");
        return target;
    };
    row.unavailableTargetPlan=[&world,&main,&bot,armament,station,&sight,selectedTarget,physicalTarget,vehicles](uint32_t h,int preferred)->const char*{
        h=selectedTarget(h);
        const auto* target=physicalTarget(h);
        if(!target||!bot.vision.find(h))return nullptr;
        auto& object=target->real?*target->real->object:target->known->object();
        const auto identity=sight.objectIdentity(object);
        // An exposed soldier attached to a station keeps its own AI identity;
        // the shared target adapter already resolves the occupied PCO.
        if(!identity||(!world.primary().identity(object)&&!vehicles(object)))
            return "Hosted Fire needs the target's mounted equipment selection";
        auto* own=world.information().lookup(bot.currentEquipment);
        demand(own,"Hosted Fire admission lost its owning soldier");
        const auto a=own->position();const V3 b=observedPosition(*target);
        const float x=a[0]-b.x,y=a[1]-b.y,z=a[2]-b.z;
        const float square=std::fma(z,z,std::fma(x,x,float(y*y)));
        const auto weapons=station?originalAiFireSelectionWeapons(*station,own->handle):originalAiFireSelectionWeapons(*armament,own->handle);
        const float distance=float(std::sqrt(double(square)));const int type=target->strengthType();
        int slot=originalAiChooseFireWeapon(weapons,preferred,distance,type,true,false);
        if(slot<0)slot=originalAiChooseThrownWeapon(weapons,distance,type);
        if(slot<0)return nullptr;
        const auto* d=weapons[size_t(slot)].definition;
        if(auto* enemy=main.bots().objectMap().find(identity,main.bots().runtime());enemy&&enemy->lod()>0&&!world.virtualInfantryShot)
            return "Hosted infantry Fire requires distant target virtual-hit simulation";
        if(station){
            // createPlanInternal calls Armament::setActiveWeapon with this
            // selection before constructing any shared aiming/trigger plans.
            const auto selected=station->fireWeapon(own->handle,slot);
            if(!selected||!station->supportsOrdinaryMountedFire(*selected))return "Mounted Fire needs a special firing mode";
        }else{
            const auto& firearm=armament->weapon(own->handle,slot)->item().firearms().definition();
            const bool alternateThrow=d->fireInput==23&&d->isThrown&&firearm.velocityDependentOnHeat;
            if(d->fireInput!=8&&!alternateThrow)return "Infantry Fire needs its authored trigger plan";
            if(!d->isThrown&&d->indirect)return "Infantry Fire needs its indirect weapon plan";
            // The shared Fire plan reads the selected IWeapon's heat and
            // supplies BAPConWeaponHeat with the original upper/lower limits.
            if(!originalAiHostedPrimaryWeaponSupported(firearm))return "Infantry Fire needs its weapon's magazine and projectile path";
        }
        return nullptr;
    };
    row.bindTarget=[bindings,targets,&bot,&world,&root,&main,&sight,station,selectedTarget,physicalTarget](uint32_t requested){
        const auto h=selectedTarget(requested);
        auto& s=bindings->selection;s.own=world.information().lookup(bot.currentEquipment);
        demand(s.own&&s.own->object==&root,"Hosted Fire generator lost its owning soldier generation");
        const auto* target=physicalTarget(h);
        if(!target||!(s.spotted=bot.vision.find(h)))return false;
        s.target=target;s.replacedTarget=h==requested?nullptr:targets(requested);
        auto& object=target->real?*target->real->object:target->known->object();
        s.targetLod=[&main,identity=sight.objectIdentity(object)]()->std::optional<int>{
            auto* entry=main.bots().objectMap().find(identity,main.bots().runtime());
            if(!entry)return {};return entry->lod();};
        if(!station){
            demand(bool(bot.movement),"Hosted Fire requires the registered soldier's movement engine");
            AiGotoWaypointPlanServices motion;bot.movement->bind(motion,nullptr);
            bindings->internal.final.pose=std::move(motion.pose);
        }
        return true;
    };
}
}
void AiServerSpawnBehaviorCatalog::bindInfantryFireWorld(const Terrain& terrain,AiMainConstruction& main,
        AiBotProjectileSlots& projectiles,const ServerSoldierActors& actors,std::function<float()> viewDistance,AiServerVehicleResolver vehicles){
    auto indirectAimer=std::make_shared<AiAimer>();
    infantryFire=[this,&terrain,&main,&projectiles,&actors,indirectAimer,viewDistance=std::move(viewDistance),vehicles=std::move(vehicles)](AiRegisteredBot& registered,AiServerSoldierWorld& world){
        demand(navigation_.has_value(),"Fire requires the registered server's strategic areas and radio");
        auto& bot=registered.bot();
        demand(placements_,"Hosted Fire needs the actual placed station and soldier hierarchy");
        auto targets=originalAiServerStationInformation(world,actors,*placements_,vehicles);
        auto& controlled=*registered.lifecycle().player().controlledObject();
        auto* station=vehicles(controlled);
        AiInfantryFireDecisionServices decision;
        auto& s=decision.urgency;
        s.station=station;s.armament=station?nullptr:&world.primary().armament(controlled);
        s.currentUnitProperty=[targets,&bot]()->const auto&{return targets(bot.currentEquipment)->unitProperty();};
        s.armourClassValues=[]()->const auto&{static const auto values=originalAiArmourClassValues();return values;};
        s.harmlessThreshold=[]{return 0;}; // addBot passes 0 for BotMain+2c.
        s.current=[targets,&bot]{return targets(bot.currentEquipment);};
        s.cameraPosition=[&bot,cameras=camera_]{return bot.player().getCameraTransformation(cameras).columns[3].xyz;};
        s.botLod=[&bot]{return bot.lod;};
        s.exposedSoldierStrengthType=[&world,&registered]{
            auto& soldier=registered.lifecycle().player().soldier()->state().object;
            const auto& own=world.information().getOwnInformation(soldier);
            return world.primary().physical(soldier).strengthType(own.handle);
        };
        s.blockedFireLine=[this](V3 a,V3 b,std::array<ObjectNode*,3> exclude,bool coarse,float scale,bool cover){
            return coverSight_->blocked(a,b,exclude,coarse,scale,cover);
        };
        s.resolve=targets;
        s.enemies=[&bot]()->const auto&{return bot.classifiedVision.enemies;};
        s.waterHeight=[&terrain](float,float){return terrain.waterLevel;};
        s.terrainHeight=[&terrain](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z).height;};
        s.assignedArea=[this,&main,&bot]()->const AiStrategicAreaSpatial*{
            const auto* roster=main.strategicRoster(bot.side);
            demand(roster,"Fire requires the registered bot's strategic side");
            auto* area=navigation_->areas.areaById(roster->orderedObject(bot.id()));
            return area?&area->spatial:nullptr;
        };
        s.attackingSince=[&bot](uint32_t id)->std::optional<float>{
            float stamp;return bot.incomingFire.isAttacking(id,stamp)?std::optional<float>(stamp):std::nullopt;
        };
        s.setHadPrecisionTime=[&bot](float t){bot.firing.hadPrecisionTime=t;};
        s.isOrderedBehavior=[&bot](uint8_t id){return bot.orders().isOrderedBehavior(id);};
        s.isTakingOrders=[&bot]{return bot.morale().takingOrders();};
        s.orderList=[&bot](uint8_t id)->const auto&{return bot.orders().targets(id);};
        s.orderedMemoryFactor=[&bot]{return bot.memory().orderedFactor;};
        s.radioValue=[this,&bot](unsigned channel){
            auto* radio=navigation_->capacity.radio();demand(radio,"Fire requires the published radio");
            return radio->strength(channel,bot.id());
        };
        s.setFiringTarget=[&bot,&world,&projectiles](uint32_t target){
            originalAiSetFiringTarget(bot.firing,bot.fireCorrection,target,{
                [&world]{return world.time();},
                [&world](uint32_t h)->ObjectNode*{
                    if(auto* real=world.information().lookup(h))return real->object;
                    if(auto* known=world.knowledge().world().lookup(h))return &known->object();
                    return nullptr;
                },[&bot,&projectiles]{projectiles.remove(bot.id());}});
        };
        demand(coverSight_,"Fire requires the host's actual spatial query");
        bindFirePlan(decision,targets,station,registered,world,main,*navigation_,*coverSight_,camera_,viewDistance,vehicles,indirectAimer,actors);
        return decision;
    };
}
}
