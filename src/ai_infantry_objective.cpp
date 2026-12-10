// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_infantry_objective.hpp"
#include "game_profile.hpp"
#include "ai_control_point_status.hpp"
#include "ai_infantry_take_cover_behavior.hpp"
#include "ai_strategic_roster.hpp"
#include "ai_infantry_encounter_internal.hpp"
#include "ai_server_spawn_selection.hpp"
#include "ai_strategic_area_registry.hpp"
#include "ai_waypoint_orders.hpp"
#include <algorithm>
namespace bf {
namespace {
using Status=AiStartupCommandStatus;
void readHost(AiStartupConsole& console,const std::string& file){
    AiStartupInvocation script{file};script.args[0]="host";
    const auto before=console.diagnostics.size();
    if(!console.run(script)||console.diagnostics.size()!=before){
        const auto& d=console.diagnostics;
        throw std::runtime_error("Objective declaration "+file+": "+(d.size()<=before?"unavailable":d[before].source.file+
            ":"+std::to_string(d[before].source.line)+" "+d[before].message));
    }
}
float horizontalDistance(V3 a,V3 b){a.y=b.y=0;return simd_length_squared(a-b);}
}
struct AiInfantryObjective::Impl {
    const Terrain& terrain;
    const AiPathfindingSetup& paths;
    ConquestState state;
    AiInterpreterSetup settings;
    AiStrategicAreaRegistry areas;
    AiTakeCoverStrategicAreas strategicObjects;
    AiStrategicRoster attackingRoster;
    size_t point=0;
    const AiStrategicAreaRegistry::Area* target=nullptr;
    std::array<M4,2> spawns;
    int infantryType=-1;
    Impl(Vfs& assets,const Terrain& t,const AiPathfindingSetup& p,const SoldierSpawnCatalog& catalog,size_t maximumBots)
        :terrain(t),paths(p),state(ConquestCatalog::loadCoop(assets,t.prefix)),
        areas({[this]{return &paths;},[this]{return &settings;},[this](auto lo,auto center){
            return originalAiFindStrategicControlPoint(state.catalog(),lo,center);}}),attackingRoster(maximumBots){
        const auto& all=state.catalog().points;
        // Choosing this particular engagement is a practice-scenario input.
        auto cp=std::find_if(all.begin(),all.end(),[](const auto& d){return canonical(d.name)=="the_beach";});
        demand(cp!=all.end()&&!cp->unableToChangeTeam&&cp->team==2,"Missing Allied landing beach objective");
        point=size_t(cp-all.begin());
        AiStartupConsole console([&](const std::string& file)->std::optional<std::string>{
            if(assets.contains(file))return assets.text(file);return {};
        },[&](const AiStartupCommand& c){
            auto r=settings.dispatch(c);
            if(r.status==Status::Unsupported)r=areas.dispatch(c);
            // Commands for AIBotBehaviour, logs etc belong to other projections.
            return r.status==Status::Unsupported?AiStartupCommandResult{Status::Applied,{}}:r;
        });
        console.relativePaths=true;
        readHost(console,bf::gamePath("game/aibehaviours.con"));
        readHost(console,t.prefix+"/ai/strategicareas.con");
        for(auto* area:areas.areas())if(area->controlPointId==int(point)){
            demand(!target,"Ambiguous landing beach strategic area");target=&areas.areaFor(*area);
        }
        demand(target,"Landing beach lacks an associated strategic area");
        bindAiTakeCoverStrategicAreas(strategicObjects,areas.areas());
        infantryType=p.vehicleIndex("Infantery");
        demand(infantryType>=0&&size_t(infantryType)<target->orderPositions.size(),"Missing infantry order map");
        auto to=worldOrder();
        demand(simd_distance(cp->position,to)<=cp->radius,"Infantry order position does not reach capture radius");
        const auto& group=catalog.groups.at(cp->spawnGroup);
        auto inputs=[&](const SoldierSpawnPoint& sp){return originalServerGroundSpawnInputs(sp,t);};
        auto allied=catalog.eligible(group.id,cp->team,inputs,false);
        demand(!allied.empty(),"No legal Allied beach spawn");
        // Co-op previously declared these Axis landing placements in group 1.
        // Its Allied flag now owns the group. Stage an already-landed Japanese
        // soldier at an authored beach placement, outside active capture.
        std::optional<size_t> landing;
        for(auto n:group.points){
            const auto& sp=catalog.points.at(n);
            const auto pos=sp.authoredWorld.columns[3].xyz;
            if(sp.vehicle>=0||sp.enterOnSpawn||sp.aiEnterOnSpawn||pos.y<=t.waterLevel||
               !originalSpawnPointActive(sp,inputs(sp),true)||simd_distance(cp->position,pos)<=cp->radius)continue;
            if(!landing||horizontalDistance(pos,to)<horizontalDistance(catalog.points[*landing].authoredWorld.columns[3].xyz,to))landing=n;
        }
        demand(landing.has_value(),"Mission has no eligible land placement to stage the Japanese beachhead");
        spawns[1]=catalog.points.at(*landing).authoredWorld;
        auto farthest=std::max_element(allied.begin(),allied.end(),[&](size_t a,size_t b){
            const auto distance=[&](size_t n){return horizontalDistance(catalog.points[n].authoredWorld.columns[3].xyz,spawns[1].columns[3].xyz);};
            return distance(a)<distance(b);
        });
        demand(*farthest!=*landing,"Mission requires two distinct infantry placements");
        spawns[0]=catalog.points.at(*farthest).authoredWorld;
    }
    V3 worldOrder()const{
        const auto pos=target->orderPositions.at(size_t(infantryType));
        return {pos[0],terrain.facetedCollisionSurfaceAt(pos[0],pos[1]).height,pos[1]};
    }
    AiOrderStrategicObject areaOrder(const AiStrategicAreaRegistry::Area& a,const std::function<float()>& uniform)const{
        auto& r=a.runtime;AiOrderStrategicObject out;out.id=*r.objectId;
        out.landingZoneUser=[&a](int type){return originalAiLandingZoneUser(a.landingZoneUsers,type);};
        out.position=[&r](int side){return r.spatial.sidePosition.at(size_t(side-1));};
        out.radius=[&r](int side){return r.spatial.extentRadius.at(size_t(side-1));};
        out.randomPosition=[&r,uniform](int side,float scale){return originalAiStrategicAreaRandomPosition(r.spatial,side,scale,uniform);};
        out.orderPosition=[&a](int type,int side){
            if(type>=0&&size_t(type)<a.orderPositions.size())return a.orderPositions.at(size_t(type));
            return a.runtime.spatial.sidePosition.at(size_t(side-1));
        };return out;
    }
};
AiInfantryObjective::AiInfantryObjective(Vfs& v,const Terrain& t,const AiPathfindingSetup& p,const SoldierSpawnCatalog& catalog,size_t maximumBots)
    :impl_(std::make_unique<Impl>(v,t,p,catalog,maximumBots)){}
AiInfantryObjective::~AiInfantryObjective()=default;
const M4& AiInfantryObjective::spawn(size_t i)const{return impl_->spawns.at(i);}
size_t AiInfantryObjective::pointIndex()const{return impl_->point;}
V3 AiInfantryObjective::orderPosition()const{return impl_->worldOrder();}
ConquestState& AiInfantryObjective::game(){return impl_->state;}
const ConquestState& AiInfantryObjective::game()const{return impl_->state;}
void AiInfantryObjective::issueOrder(AiEncounterFire& fire,const std::function<float()>& uniform)const{
    auto& p=*impl_;
    const auto start=p.spawns[1].columns[3].xyz;
    std::vector<AiStrategicGravityProvider> gravity;
    for(auto* a:p.areas.areas())gravity.push_back({*a->objectId,[a](auto pos,int side){
        return originalAiStrategicAreaGravity(a->spatial,pos,side);}});
    auto closest=originalAiClosestStrategicObject(gravity,{start.x,start.y,start.z},1);
    demand(closest&&*closest==*p.target->runtime.objectId,"Staged landing is outside the destination's strategic area");
    auto order=p.areaOrder(*p.target,uniform);
    AiWaypointServices services;
    services.area=[this](int id)->std::optional<AiWaypointArea>{
        auto* a=impl_->areas.areaById(id);
        if(!a)return {};
        return AiWaypointArea{&a->spatial,[a](int side){return a->tacticalStatus(side);}};
    };
    // The practice host issues this waypoint directly. Only a strategic team
    // assignment populates the SAI BotInfo that Fire and TakeCover consult.
    fire.orderedStrategicObject=[this](unsigned slot) -> const AiTakeCoverStrategicObject*{
        auto* area=impl_->areas.areaById(impl_->attackingRoster.orderedObject(int(slot)));
        return area?&impl_->strategicObjects.at(area):nullptr;
    };
    fire.issueGroundOrder(order,{},std::move(services));
}
std::vector<ConquestControlEvent> AiInfantryObjective::advance(float dt,const std::vector<ConquestPlayer>& players){
    auto& p=*impl_;
    auto events=p.state.advanceFrame(dt,players);
    // Waypoint queries in this practice world observe the actual captured
    // owner's change. Full SAI observation/statistical scheduling is separate.
    for(const auto& event:events)if(event.teamChanged){
        for(auto* area:p.areas.areas())if(area->controlPointId==int(event.point)){
            for(int side:{1,2}){
                auto& status=area->sides[size_t(side-1)].status;
                status=originalAiControlPointAreaStatus(status,event.team,side);
            }
        }
    }
    return events;
}
}
