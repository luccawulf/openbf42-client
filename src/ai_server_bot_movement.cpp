// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_bot_movement.hpp"
#include "ai_tracked_drive.hpp"
#include "ai_car_drive.hpp"
#include "ai_infantry_ground.hpp"
#include "ai_infantry_avoid.hpp"
#include "ai_infantry_scout.hpp"
#include "ai_server_spawned_bot.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_main_construction.hpp"
#include "ai_strategic_area_registry.hpp"
#include "player_ownership.hpp"

namespace bf {
const AiLiveInformation& AiServerBotMovement::equipment()const{
    auto* i=world_.information().lookup(bot_.currentEquipment);
    auto* player=bot_.player().getBFPlayer();auto* soldier=player?player->soldier():nullptr;
    demand(i&&soldier&&player->controlledObject()==i->object,"Navigation lost the bot's controlled equipment");
    demand(soldier->seated()?vehicle(*i)!=nullptr:i->object==&soldier->state().object,
        "Navigation requires the registered soldier or occupied vehicle position");
    return *i;
}
AiServerVehiclePositions* AiServerBotMovement::vehicle(const AiLiveInformation& i)const{
    return vehicles_?vehicles_(*i.object):nullptr;
}
AiObjectMobile& AiServerBotMovement::mobile(const AiLiveInformation& i)const{
    if(auto* v=vehicle(i))return v->mobile();
    return world_.primary().mobile(*i.object);
}
template<class F> decltype(auto) AiServerBotMovement::withPhysical(const AiLiveInformation& i,F f)const{
    if(auto* v=vehicle(i))return f(v->physical(*i.object),i.handle);
    return f(world_.primary().physical(*i.object),i.handle);
}
AiServerBotMovement::AiServerBotMovement(AiRegisteredBot& registered,AiServerSoldierWorld& world,
        AiMainConstruction& main,const Terrain& terrain,const AiStrategicAreaRegistry& areas,
        AiPlayerCameraServices cameras,std::function<float()> random,AiServerVehicleResolver vehicles)
    :bot_(registered.bot()),world_(world),vehicles_(std::move(vehicles)),progress_(main.pathfinding().resources(),bot_.pathStorage),
    planner_(progress_,main.pathfinding().setup(),main.pathfinding().resources(),{
        [this]{const auto& i=equipment();return size_t(mobile(i).searchType(i.handle));},
        [&main]{return main.clock().updateTime();},random,[this]{
            if(bot_.obstacleWorld){bot_.obstacleWorld->update();return;}
            demand(bot_.potentialObstacles.empty(),"Registered path requires populated potential-obstacle refresh");
            bot_.restrictions.clear();
        },originalAiPatchTerrain(terrain)},&bot_.restrictions,&bot_.obstaclesChanged),
    physical_{[this]{return withPhysical(equipment(),[](auto& p,uint32_t h){return p.sphereLocalOffset(h);});},
        [this]{auto p=equipment().position();return V3{p[0],p[1],p[2]};},
        [this]()->const M4&{return equipment().transformation();},
        [this]{return withPhysical(equipment(),[](auto& p,uint32_t h){return p.smallestRadius(h);});}},
    avoidance_(main.pathfinding().setup(),bot_.potentialObstacles,{
        [this]{return &equipment();},physical_,[this]{auto& i=equipment();return mobile(i).searchType(i.handle);},
        [this](uint32_t h){demand(bool(bot_.obstacleWorld),"Movement lost its retained obstacle owner");return bot_.obstacleWorld->resolve(h);},
        &AiObstacleInformation::facing,[this,&main](int type,AiMapPosition p){
            return originalAiNearStrategicPosition(main.pathfinding().setup(),type,p,random_);
        }}),
    initialize_(progress_,main.pathfinding().setup(),main.pathfinding().resources(),planner_,bot_.smoothing.failureCounters[0],{
        [this]{return &equipment();},[this]()->std::optional<int>{auto& i=equipment();return mobile(i).searchType(i.handle);},
        [this](V3& p){auto& i=equipment();return mobile(i).validPosition(i.handle,p);},
        [this]{auto& i=equipment();if(auto* v=vehicle(i))return v->spawnerHolding(*i.object);
            demand(!i.object->parent,"Attached soldier requires its actual ObjectSpawner");return false;},
        [this]{return bot_.side;},[this](int side)->std::optional<uint32_t>{
            auto& i=equipment();auto* v=vehicle(i);auto* holder=v?v->spawnerPco(*i.object):nullptr;
            if(!holder)return {};
            auto* parent=vehicles_(*holder);return parent?std::optional<uint32_t>(parent->informationForSide(*holder,side)):std::nullopt;
        },[this](uint32_t h){demand(bool(bot_.obstacleWorld),"Held vehicle requires its obstacle owner");bot_.obstacleWorld->add(h);},
        [this]{return bot_.potentialObstacles.size();},[this](auto& points){return avoidance_.specialized(equipment(),points);}}),
    smooth_(progress_,planner_,main.pathfinding().setup(),main.pathfinding().resources(),bot_.smoothing,{
        [this]{auto& i=equipment();return size_t(mobile(i).searchType(i.handle));},physical_,
        [this]{auto& i=equipment();return mobile(i).rotationalSpeed(i.handle);},
        [this]{auto& i=equipment();return mobile(i).speedMagnitude(i.handle);},
        [this]{return bot_.potentialObstacles.size();},[this]()->std::optional<std::vector<V3>>{
            std::vector<V3> points;if(!avoidance_.resolve(points))return {};return points;
        }}),random_(std::move(random)){
    auto& s=pose_.movement;
    s.information=[this]{return world_.information().lookup(bot_.currentEquipment);};
    s.hasMobile=[this](const auto& i){return (i.flags&4u)&&mobile(i).hasInformation(i);};
    s.physicsEnabled=[this](const auto& i){return withPhysical(i,[](auto& p,uint32_t h){return p.hasPhysicsEnabled(h);});};
    s.enablePhysics=[this](const auto& i){
        const int side=vehicle(i)?i.side:bot_.side;
        withPhysical(i,[side](auto& p,uint32_t h){p.enablePhysics(h,side);});
    };
    s.observeMobileTemplate=[this](const auto& i){(void)mobile(i).property(i.handle);};
    s.mobileMaximumSpeed=[this](const auto& i){return mobile(i).maximumSpeed(i.handle);};
    s.cameraWorld=[this,cameras=std::move(cameras)]()->const M4&{cameraMatrix_=bot_.player().getCameraTransformation(cameras);return cameraMatrix_;};
    s.controlTemplate=[this](const auto& i){return world_.primary().control(*i.object).property(i.handle).infantry();};
    s.cameraRelativeYaw=[this](const auto& i){return world_.primary().control(*i.object).cameraRelativeRotation(i.handle).x;};
    s.time=[this]{return world_.time();};
    s.controlLevel=[this,&main,&areas]{
        auto* roster=main.strategicRoster(bot_.side);demand(roster,"Infantry movement requires the bot's strategic side");
        auto* record=roster->info(bot_.id());auto* area=record?areas.areaById(record->presentObject):nullptr;
        return area?area->control(bot_.side):0.f;
    };
    s.attackerStrength=[this]{return bot_.incomingFire.attackerStrength();};
    s.waterLevel=[&terrain](float,float){return terrain.waterLevel;};s.terrainHeight=originalAiPatchTerrain(terrain).height;
    s.requestSoldierPose=[this](unsigned pose){bot_.requestedPose.requested=int(pose);};
    pose_.currentPose=[this](const auto& i){
        auto& e=equipment();demand(&i==&e,"Pose queried another soldier generation");
        return int(originalAiObjectSoldierPose(true,int(bot_.player().getBFPlayer()->soldier()->pose())));
    };
    auto& medium=s.medium;
    medium.aloft=[this]{const auto* soldier=bot_.player().getBFPlayer()->soldier();return soldier&&soldier->jumping();};
    medium.disablePhysics=[this](const auto& i){
        auto* source=world_.information().attached(*i.object);
        demand(source,"Medium movement lost its AI object");
        withPhysical(i,[side=source->side](auto& p,uint32_t h){p.disablePhysics(h,side);});
    };
    medium.objectPosition=[](const auto& i){return i.object->worldPosition();};
    medium.objectTransform=[](const auto& i){return i.object->worldTransform();};
    medium.mobileProperty=[this](const auto& i)->const AiMobileProperty&{
        return mobile(i).objectProperty();
    };
    medium.timeIncrease=[&main]{return main.clock().timeIncrease();};
    medium.currentSoldierPose=pose_.currentPose;
    medium.ground=[this,&terrain](float x,float z){
        const auto& current=equipment();
        return withPhysical(current,[&](auto& physical,uint32_t h){
            return originalAiEquipmentPathGround(bot_,world_,terrain,current,physical.smallestRadius(h),[&]{return physical.radius(h);},x,z);
        });
    };
    medium.setTransform=[this](const auto& i,const M4& matrix){
        if(auto* v=vehicle(i))v->setTransformation(i,matrix,bot_.side);
        else world_.primary().setTransformation(i,matrix,bot_.side);
    };
    AiBoatObstacles obstacles={[this](std::vector<uint32_t>& out){
                if(bot_.obstacleWorld)bot_.obstacleWorld->appendHandles(out);
                else demand(bot_.potentialObstacles.empty(),"Movement lost its retained obstacle owner");
            },[this](uint32_t h)->std::optional<AiBoatObstacle>{
                const auto* obstacle=bot_.obstacleWorld->resolve(h);
                if(!obstacle||!obstacle->physical)return {};
                const auto p=obstacle->position();
                return AiBoatObstacle{{p[0],p[2]},obstacle->physical->radius()};
            }};
    s.fullBoatDrive=[this,&main,obstacles](const AiLiveInformation& i,std::array<float,2> direction,unsigned& status,
            AiBoatSpeedHistory& history,AiPlayerInput& input){
        auto* v=vehicle(i);demand(v,"Full boat control requires its live vehicle");
        return originalAiFullBoatCommand(i,mobile(i),v->physical(*i.object),v->control(*i.object),
            main.pathfinding().setup(),[&]{v->releaseFromSpawner(i);},obstacles,direction,status,history,input);
    };
    s.fullCarDrive=[this,&main,&terrain,obstacles](const AiLiveInformation& i,std::array<float,2> direction,
            unsigned& status,AiPlayerInput& input){
        auto* v=vehicle(i);demand(v,"Car AI control requires its live vehicle");
        return originalAiFullCarCommand(i,mobile(i),v->physical(*i.object),v->control(*i.object),
            main.pathfinding().setup(),obstacles,direction,status,input,
            [&terrain](float x,float z){return terrain.collisionNormalAt(x,z);},
            [&terrain]{return terrain.collisionNormalAt(.5f*float(uint32_t(terrain.worldSize)/terrain.side),0);});
    };
    s.fullTrackedDrive=[this,&main,&terrain,obstacles](const AiLiveInformation& i,std::array<float,2> direction,
            unsigned& status,AiBoatSpeedHistory& history,AiPlayerInput& input,bool emergency){
        auto* v=vehicle(i);demand(v,"Tracked AI control requires its live vehicle");
        return originalAiFullTrackedCommand(i,mobile(i),v->physical(*i.object),v->control(*i.object),
            main.pathfinding().setup(),obstacles,direction,status,history,input,emergency,
            [&terrain](float x,float z){return terrain.collisionNormalAt(x,z);},
            [&terrain]{
                // PPC fctiwz on both NaNs yields INT_MIN. HeightMap masks both
                // coordinates to zero. The unordered compare at 0x2e7a0c takes
                // the second triangle (u > v) of cell (0,0).
                return terrain.collisionNormalAt(.5f*float(uint32_t(terrain.worldSize)/terrain.side),0);
            });
    };
    s.mediumBoat.releaseFromSpawner=[this](const auto& i){
        auto* v=vehicle(i);demand(v,"Boat movement lost the controlled vehicle");v->releaseFromSpawner(i);
    };
    s.mediumBoat.physicalHeight=[this](const auto& i){
        return withPhysical(i,[](auto& p,uint32_t h){auto bounds=p.localBounds(h);return bounds.maximum.y-bounds.minimum.y;});
    };
    s.mediumBoat.groundHeightAndNormal=[&terrain](float x,float z,V3& out){
        const auto sample=terrain.facetedCollisionSurfaceAt(x,z);out=sample.normal;return sample.height;
    };
    s.mediumBoat.validPosition=[&main](int vehicle,std::array<float,2> point){
        return main.pathfinding().setup().isValidPosition(vehicle,point);
    };
}
std::shared_ptr<AiMoveToFindingPlan> AiServerBotMovement::moveToPoint(AiMoveToFindingArguments args){
    return std::make_shared<AiMoveToFindingPlan>(std::move(args),initialize_,progress_,smooth_,physical_,pose_.movement,random_);
}
std::shared_ptr<AiMoveToObjectFindingPlan> AiServerBotMovement::moveToObject(AiMoveToObjectFindingArguments args,
        const AiPathfindingSetup& navigation,decltype(AiMoveToObjectServices::target) target){
    AiMoveToObjectServices services;
    services.movement=pose_.movement;services.target=std::move(target);
    services.searchType=[this]{const auto& i=equipment();return mobile(i).searchType(i.handle);};
    services.ownValidPosition=[this](V3& p){const auto& i=equipment();return mobile(i).validPosition(i.handle,p);};
    return std::make_shared<AiMoveToObjectFindingPlan>(std::move(args),initialize_,progress_,smooth_,
        navigation,physical_,std::move(services),random_);
}
void AiServerBotMovement::bindAvoid(AiInfantryAvoidPlanServices& plan,const AiPathfindingSetup& navigation){
    plan.currentHandle=[this]{return bot_.currentEquipment;};
    plan.searchType=[this](const AiAvoidInformation& own){
        const auto& current=equipment();
        demand(own.information==&current,"Avoid navigation queried a different controlled generation");
        return mobile(current).searchType(current.handle);
    };
    plan.navigationBox=[&navigation](int type,AiMapPoint p){return originalAiAvoidNavigationBox(navigation,type,p);};
    plan.minimumLevel=[&navigation](int type){return navigation.localVehicle(size_t(type)).minimumLevel;};
    plan.waypointGoal=[this](V3& point){return bot_.waypoints.require().goalPoint(point);};
    plan.controlProperty=[this](const AiAvoidInformation& own)->const AiControlProperty&{
        const auto& current=equipment();auto* v=vehicle(current);
        demand(own.information==&current,"Avoid requires its controlled generation");
        if(v)return v->control(*current.object).property(current.handle);
        return world_.primary().control(*current.object).property(current.handle);
    };
    plan.pose=pose_;
    plan.sharedUniform=random_;
    plan.reachedEndOfPath=[this]{return originalAiReachedEndOfPath(progress_.active());};
}
void AiServerBotMovement::bind(AiGotoWaypointPlanServices& plan,AiServerVehiclePositions* currentVehicle){
    plan.pose=pose_;plan.sharedUniform=random_;
    if(currentVehicle){
        plan.createBoatLookAhead=[this,currentVehicle](uint64_t mask,int behavior){
            AiLookDirectionServices look;
            look.information=&world_.information();look.currentHandle=[this]{return bot_.currentEquipment;};
            look.vehicleControl=&currentVehicle->control(*equipment().object);
            look.playerCamera=[this]()->std::optional<M4>{return pose_.movement.cameraWorld();};
            return originalAiBoatLookAhead(std::move(look),mask,behavior);
        };
        plan.createBoatDirect=[this](AiMoveToDirectArguments a){
            return std::make_shared<AiMoveToDirectPlan>(std::move(a),pose_.movement,
                [this]{return originalAiReachedEndOfPath(progress_.active());},random_);
        };
    }
    plan.createMovement=[this](AiMoveToFindingArguments args){
        return moveToPoint(std::move(args));
    };
}
}
