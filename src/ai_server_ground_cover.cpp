// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_spawn_behaviors.hpp"
#include "ai_server_bot_movement.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_server_vehicle_score.hpp"
#include "ai_infantry_encounter_sight.hpp"
#include "ai_bot_capacity.hpp"
#include "ai_plan_combiners.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {namespace {
ObjectNode& node(const AiFireTargetInformation& i){return i.real?*i.real->object:i.known->object();}
V3 position(const AiFireTargetInformation& i){
    const auto p=i.real?i.real->position():i.known->position();return {p[0],p[1],p[2]};
}
float square(V3 d){return std::fma(float(d.z),float(d.z),std::fma(float(d.x),float(d.x),float(d.y*d.y)));}
float length(V3 d){return float(std::sqrt(double(square(d))));}
struct GroundCoverWorld {
    AiChangeObjects targets;
    std::function<ObjectNode*(uint32_t)> sector;
    AiCoverSelectionServices selection;
    AiInfantryTakeCoverPlanServices plan;
    std::function<float()> radio;
    std::function<double()> time;
    std::function<std::optional<V3>(uint32_t,ObjectNode&)> sampleVehicle;
};
class GroundVehicleTakeCover final:public AiDecisionBehavior {
    AiBotMainOwner& bot_;std::shared_ptr<GroundCoverWorld> world_;
    AiInfantryTakeCoverGeneratorState state_;
    const char* unavailable_=nullptr;
    bool initiated()const override{return state_.initiated;}
    void inactive(){state_.initiated=false;changed=false;urgency=0;}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState& bot)override;
public:
    GroundVehicleTakeCover(const AiBehaviorDeclaration& d,AiBotMainOwner& b,std::shared_ptr<GroundCoverWorld> w):
        AiDecisionBehavior(d),bot_(b),world_(std::move(w)){}
    void calculate(bool full,float weight)override;
    void resetGenerator()override{state_.initiated=false;unavailable_=nullptr;}
    void reset()override{resetGenerator();state_.cover=UINT32_MAX;urgency=0;activeUrgency=1e-4f;changed=true;}
    void forceInitiated()override{state_.initiated=true;}
    const char* missingUrgencyProvider()const override{return unavailable_;}

};
void GroundVehicleTakeCover::calculate(bool full,float weight){
    unavailable_=nullptr;
    if(!full){changed=false;if(!state_.initiated)urgency=0;return;}
    const auto& enemies=bot_.classifiedVision.enemies;const auto fire=bot_.incomingFire.incoming();
    if(enemies.empty()&&fire.empty()){inactive();return;}
    auto& w=*world_;const uint32_t own=bot_.currentEquipment;const auto* self=w.targets(own);
    demand(self&&self->real&&self->mobile,"Ground vehicle cover requires its controlled Mobile");
    const V3 origin=position(*self);const unsigned strength=unsigned(self->strengthType());
    demand(strength<6,"Ground vehicle cover has an invalid strength class");
    std::array<float,8> sums{},maxima{};std::array<AiTakeCoverDanger,8> sources{};float total=0;
    auto add=[&](V3 p,float score,AiTakeCoverDanger source){
        const V3 d=p-origin;constexpr float diagonal=0x1.6a09e6p-1f;
        const float a=std::fma(diagonal,float(d.z),diagonal*float(d.x));
        const float b=std::fma(-diagonal,float(d.z),diagonal*float(d.x));
        const unsigned first=d.z<0?(d.x<0?3u:2u):(d.x<0?0u:1u);
        const unsigned second=a<0?(b<0?7u:6u):(b<0?4u:5u);
        total+=score;sums[first]+=score;sums[second]+=score;
        if(score>maxima[first]){maxima[first]=score;sources[first]=source;}
        if(score>maxima[second]){
            if(source.kind!=AiTakeCoverDanger::Fire)maxima[second]=score;
            sources[second]=source;
        }
    };
    for(const auto* f:fire){
        const float age=float(w.time()-double(f->time));
        float score=f->strength[strength]/std::fma(age,f->decay,1.f);
        if(!f->amplified)score*=.8f;
        add(V3{f->first[0],f->first[1],f->first[2]},score,{AiTakeCoverDanger::Fire,f,UINT32_MAX});
    }
    size_t ordered=0;const auto id=definition.id;
    const bool takingOrders=bot_.orders().isOrderedBehavior(id)&&bot_.morale().takingOrders();
    const auto& orders=bot_.orders().targets(id);
    auto orderWeight=[&](uint32_t h){
        if(takingOrders&&ordered<orders.size()&&std::find(orders.begin(),orders.end(),h)!=orders.end()){
            ++ordered;return bot_.memory().orderedFactor;
        }return 1.f;
    };
    std::optional<uint32_t> priority;
    auto* ownSector=w.sector(own);
    for(const auto* spotted:enemies){
        const uint32_t h=spotted->information;const auto* target=w.targets(h);if(!target)continue;
        const int side=target->real?target->real->side:target->known->side();
        const auto flags=target->real?target->real->flags:target->known->flags();
        if(side==bot_.side||!originalAiChangeVehicleOccupied(h,bot_.side,w.targets)||!(flags&8u))continue;
        const V3 p=position(*target);float distance=std::max(5.f,length(p-origin));
        if(ownSector&&w.sector(h)==ownSector)distance*=.5f;
        auto cursor=target->childrenCursor();float score=0;
        for(const auto* unit=target;unit;unit=w.targets(*priority)){
            if(!priority&&takingOrders&&ordered<orders.size()){
                // r19 has no defined first-root value in 0x6d4bd0's order comparison.
                unavailable_="Ordered vehicle cover requires its first target priority";inactive();return;
            }
            score=unit->unit().battle[strength]/distance;
            if(priority)score*=orderWeight(*priority);
            priority=target->nextChild(cursor,bot_.side);
            if(*priority==UINT32_MAX)break;
        }
        add(p,score,{AiTakeCoverDanger::Information,nullptr,h});
    }
    if(!(total>0)){inactive();return;}
    const auto index=size_t(std::max_element(sums.begin(),sums.end())-sums.begin());
    const auto source=sources[index];V3 danger{};ObjectNode* excluded=nullptr;
    if(source.kind==AiTakeCoverDanger::Fire){const auto& p=source.fire->first;danger={p[0],p[1],p[2]};}
    else if(source.kind==AiTakeCoverDanger::Information){
        const auto* target=w.targets(source.information);if(!target){inactive();return;}
        danger=position(*target);excluded=w.sector(source.information);
    }else{inactive();return;}
    const auto cover=originalAiGroundVehicleCover(danger,excluded,orderWeight,w.selection);
    if(cover.handle==UINT32_MAX){inactive();return;}
    total*=cover.multiplier;
    if(takingOrders&&orders.empty())total*=bot_.memory().orderedFactor;
    if(!(total>0)){inactive();return;}
    if(source.kind==AiTakeCoverDanger::Fire)originalAiInfantryTakeCoverInitialize(state_,danger,cover.point,cover.handle);
    else originalAiInfantryTakeCoverInitialize(state_,source.information,cover.point,cover.handle,w.plan.conditions.aim.resolve);
    changed=true;
    urgency=weight*((1.f+w.radio())*std::fma(originalAiFireDecliningCurve(total),
        originalAiSCurve(.1f*std::max(10.f,length(danger-origin))),-.19f));
}
std::shared_ptr<AiPlanStatement> GroundVehicleTakeCover::createPlan(AiBotPlanState& bot){
    auto& s=world_->plan;auto& aim=s.conditions.aim;const int id=definition.id;
    if(!state_.initiated){s.clearContext();bot.plan.reset();return {};}
    if(!bot.invalid&&bot.plan&&bot.plan->behaviorId==id){
        const auto* old=dynamic_cast<const AiTakeCoverInfoPlan*>(bot.plan.get());
        if(old&&old->dangerPosition&&old->dangerIsObject==state_.dangerIsObject){
            if(state_.dangerIsObject){
                const auto* a=aim.resolve(state_.danger);const auto* b=aim.resolve(old->danger);
                if(a&&b&&&node(*a)==&node(*b)&&square(position(*b)-*old->dangerPosition)<1.f)return bot.plan;
            }else if(square(state_.dangerPosition-*old->dangerPosition)<9.f)return bot.plan;
        }
    }
    bot.plan.reset();s.clearContext();
    const auto* own=s.look.information->lookup(s.look.currentHandle());
    const auto* cover=world_->selection.resolve(state_.cover);
    if(!own||!aim.station||!cover||!cover->physical||!state_.coverPosition)return {};
    const auto* enemy=state_.dangerIsObject?aim.resolve(state_.danger):nullptr;
    if(state_.dangerIsObject&&!enemy)return {};
    const V3 danger=enemy?position(*enemy):state_.dangerPosition;
    auto sampled=world_->sampleVehicle(state_.cover,node(*cover));
    if(!sampled){
        AiObjectSightSamplePoint sample{};
        originalAiObjectSightSample(s.coverSampleTarget(state_.cover),{},*s.sampleTraversal,*s.sampleBindings,
            *s.sampleWorkspace,s.sharedUniform,sample);
        sampled=sample.world;
    }
    const auto& mobile=aim.station->mobile().property(own->handle);
    const auto map=s.navigation->localVehicle(size_t(mobile.vehicleNumber));
    AiMapPoint projected{};
    (void)originalAiMapTrace(map.map->level(map.minimumLevel),{state_.coverPosition->x,state_.coverPosition->z},
        {sampled->x,sampled->z},&projected);
    const V3 destination={projected[0],0,projected[1]};
    const float speed=aim.station->mobile().maximumSpeed(own->handle),radius=speed<4.f?4.f:.5f*speed;
    const auto& controls=s.look.vehicleControl->property(own->handle);
    AiMoveToFindingArguments args;args.target=destination;args.behavior=id;
    args.property44=args.property48=speed;args.controls=uint64_t(int64_t(originalAiWaypointDriveControls(controls)));
    args.breakCondition=[progress=s.pathProgress,resolve=s.look.information,current=s.look.currentHandle,destination,radius]{
        if(!originalAiReachedEndOfPath(progress->active()))return false;
        const auto* self=resolve->lookup(current());if(!self)return true;
        const auto p=self->position();const float x=p[0]-destination.x,z=p[2]-destination.z;
        return std::fma(x,x,z*z)<=radius*radius;
    };
    const auto never=[](AiPlanContext&){return false;};
    const auto lookControls=uint64_t(int64_t(originalAiFireLookControls(controls)));
    const auto from=own->position();
    auto parallel=std::make_shared<AiParallelPlan>(id,false);
    parallel->append(s.createMovement(std::move(args)));
    if(enemy)parallel->append(std::make_shared<AiLookAtObjectPlan>(aim,state_.danger,.314f,never,lookControls,id));
    else parallel->append(std::make_shared<AiLookInDirectionPlan>(s.look,danger-V3{from[0],from[1],from[2]},.314f,never,lookControls,id));
    auto serial=std::make_shared<AiSerialPlan>(id);
    serial->append(std::make_shared<AiResetControlsPlan>(true,false,false,id));serial->append(parallel);
    if(enemy)return std::make_shared<AiTakeCoverInfoPlan>(state_.danger,aim.resolve,serial,id);
    return std::make_shared<AiTakeCoverInfoPlan>(danger,serial,id);
}
}
std::shared_ptr<AiDecisionBehavior> AiServerSpawnBehaviorCatalog::groundVehicleCover(const AiBehaviorDeclaration& d,
        AiRegisteredBot& registered,AiServerSoldierWorld& world,AiServerVehiclePositions& vehicle,
        const AiServerVehicleResolver& vehicles,const AiInfantryFireDecisionServices& fire){
    demand(coverSight_&&placements_&&actors_&&navigation_&&fire.internal,"Ground vehicle cover requires the hosted AI environment");
    auto w=std::make_shared<GroundCoverWorld>();auto& bot=registered.bot();
    w->targets=originalAiServerStationInformation(world,*actors_,*placements_,vehicles);
    w->time=[&world]{return world.time();};
    w->radio=[this,&bot]{return navigation_->capacity.radio()->strength(0x29,bot.id());};
    auto object=[&world](uint32_t h)->ObjectNode*{
        if(const auto* r=world.information().lookup(h))return r->object;
        if(const auto* k=world.knowledge().world().lookup(h))return &k->object();
        return nullptr;
    };
    w->sector=[targets=w->targets,vehicles,&world,object](uint32_t h)->ObjectNode*{
        const auto* target=targets(h);if(!target||!target->mobile)return nullptr;
        if(auto* station=vehicles(node(*target)))return object(station->sector(h));
        if(target->known)return object(world.knowledge().mobile(h).sector());
        return object(world.primary().mobile(node(*target)).sector(h,[&world](ObjectNode& o,int side)->std::optional<uint32_t>{
            if(!world.information().attached(o))return {};
            return world.information().getSharedInformation(o,side).handle;}));
    };
    auto& sel=w->selection;
    auto cache=std::make_shared<std::map<uint32_t,AiCoverSelectionInformation>>();
    sel.resolve=[this,&world,vehicles,cache](uint32_t h)->const AiCoverSelectionInformation*{
        const auto* real=world.information().lookup(h);const auto* known=real?nullptr:world.knowledge().world().lookup(h);
        if(!real&&!known){cache->erase(h);return nullptr;}
        if(real)if(const auto* cover=coverSight_->coverInfo(*real))return cover;
        auto& o=real?*real->object:known->object();
        if(auto* v=vehicles(o))return v->coverSelection(h,o);
        auto& view=(*cache)[h];view.real=real;view.known=known;view.knownHandle=h;return &view;
    };
    auto owner=std::make_shared<AiCoverSelectionInformation>();
    sel.current=[owner,&bot,resolve=sel.resolve,targets=w->targets]()->const AiCoverSelectionInformation*{
        const auto* current=targets(bot.currentEquipment);const auto* cover=resolve(bot.currentEquipment);
        if(!current||!cover)return nullptr;
        *owner=*cover;static_cast<AiFireTargetInformation&>(*owner)=*current;return owner.get();
    };
    sel.actualMobileProperty=[&vehicle,&bot]()->const AiMobileProperty&{return vehicle.mobile().property(bot.currentEquipment);};
    sel.navigation=&navigation_->pathfinding;sel.side=[&bot]{return bot.side;};
    auto* grids=world.sources().grids();demand(grids,"Ground vehicle cover requires registered grids");
    sel.grid=[grids](int side,bool primary)->AiInformationGrid&{return grids->grid(side,primary);};
    sel.gridInformation=[&world,resolve=sel.resolve](void* token)->const AiCoverSelectionInformation&{
        if(auto* r=world.information().identify(token))return *resolve(r->handle);
        auto& knowledge=world.knowledge().world();auto* k=knowledge.identify(token);
        demand(k,"Vehicle cover grid read an unregistered generation");return *resolve(knowledge.getInformation(k->object(),k->observerSide()));
    };
    w->sampleVehicle=[this](uint32_t h,ObjectNode& o){return coverSight_->sampleVehicleCover(h,o);};
    auto& plan=w->plan;plan.conditions=fire.internal->conditions;plan.clearContext=[&bot]{bot.clearScriptContext();};
    plan.look.currentHandle=[&bot]{return bot.currentEquipment;};plan.look.information=&world.information();
    plan.look.vehicleControl=&vehicle.control(*registered.lifecycle().player().controlledObject());
    plan.look.playerCamera=[this,&bot]{return bot.player().getCameraTransformation(camera_);};
    plan.navigation=sel.navigation;coverSight_->bindCoverSampling(plan);
    AiGotoWaypointPlanServices motion;bot.movement->bind(motion,&vehicle);
    plan.createMovement=std::move(motion.createMovement);plan.sharedUniform=std::move(motion.sharedUniform);
    plan.pathProgress=&bot.movement->progress();
    return std::make_shared<GroundVehicleTakeCover>(d,bot,std::move(w));
}
}
