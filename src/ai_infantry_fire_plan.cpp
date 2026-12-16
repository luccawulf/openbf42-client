// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_vehicle_positions.hpp"
#include "ai_infantry_fire_plan.hpp"
#include "ai_aimer.hpp"
#include "ai_goto_waypoint.hpp"
#include "ai_plan_combiners.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {namespace {
template<class F,class... A> auto call(const F& f,A&&... a)->decltype(f(std::forward<A>(a)...)){
    demand(bool(f),"Missing original infantry fire-plan provider");return f(std::forward<A>(a)...);
}
uint32_t shift(unsigned n){n&=63u;return n<32?uint32_t(1)<<n:0;}
uint64_t mask(int32_t n){return uint64_t(int64_t(n));}
class Finished final:public AiPlanStatement {
    std::shared_ptr<AiPlanStatement> child_;
public:
    Finished(std::shared_ptr<AiPlanStatement> child,int behavior):AiPlanStatement(behavior),child_(std::move(child)){}
    unsigned id()const override{return 16;}
    // Original inherits BAPStatement::getControls, which returns stored0. It
    // deliberately does not expose its ResetControls child's mask.
    bool executeDefault(AiPlanContext& c,AiPlanFlow& f)override{
        c.interpreter.execute(*child_,c,f);f.done=false;return true;
    }
};
class MagazineSnapshot final:public AiPlanStatement {
    std::shared_ptr<AiFireWeapon> weapon_;std::shared_ptr<int> value_;
public:
    MagazineSnapshot(std::shared_ptr<AiFireWeapon> w,std::shared_ptr<int> value,int behavior):AiPlanStatement(behavior),weapon_(std::move(w)),value_(std::move(value)){}
    unsigned id()const override{return 17;}
    bool executeDefault(AiPlanContext&,AiPlanFlow& f)override{
        const auto& mags=weapon_->magazineRounds();demand(!mags.empty(),"Native guard: original weapon snapshot dereferences first magazine");
        *value_=mags.front();f={true,true};return true;
    }
};
class Notify final:public AiPlanStatement {
    uint32_t target_;std::function<void(uint32_t,int)> notify_;
public:
    Notify(uint32_t target,std::function<void(uint32_t,int)> notify,int behavior):AiPlanStatement(behavior),target_(target),notify_(std::move(notify)){}
    unsigned id()const override{return 29;}
    bool executeDefault(AiPlanContext&,AiPlanFlow& f)override{call(notify_,target_,1);f={true,true};return true;}
};
class Increment final:public AiPlanStatement {
    std::shared_ptr<int> count_;
public:
    Increment(std::shared_ptr<int> value,int behavior):AiPlanStatement(behavior),count_(std::move(value)){}
    unsigned id()const override{return 28;}
    bool executeDefault(AiPlanContext&,AiPlanFlow& f)override{
        *count_=int32_t(uint32_t(*count_)+1u);f={true,true};return true;
    }
};
class End final:public AiPlanStatement {
public:
    explicit End(int behavior):AiPlanStatement(behavior){}
    unsigned id()const override{return 2;}
    bool executeDefault(AiPlanContext&,AiPlanFlow& f)override{f={false,true};return true;}
};
}
std::shared_ptr<AiPlanStatement> originalAiWeaponMagazineSnapshot(std::shared_ptr<AiFireWeapon> w,std::shared_ptr<int> value,int behavior){
    return std::make_shared<MagazineSnapshot>(std::move(w),std::move(value),behavior);
}
std::shared_ptr<AiPlanStatement> originalAiFiringNotification(uint32_t target,std::function<void(uint32_t,int)> notify,int behavior){
    return std::make_shared<Notify>(target,std::move(notify),behavior);
}
void originalAiInfantryFireInitialize(AiInfantryFireGeneratorState& state,uint32_t target,int weapon){
    state.requestedTarget=target;state.requestedWeapon=weapon;
    if(!state.initiated){state.history04=0;state.history14=0;state.history18=0;state.history1c=10;state.firing.target=0xffffffffu;}
    state.initiated=true;
}
float originalAiFirePrecisionRadius(uint32_t types,V3 minimum,V3 maximum){
    if(types&0x10){
        float radius=maximum.z-minimum.z;const float y=maximum.y-minimum.y;
        if(!(y<radius))radius=y;
        const float x=maximum.x-minimum.x;if(!(x<radius))radius=x;
        return 1.f<radius?radius:1.f;
    }
    const float x=maximum.x-minimum.x,y=maximum.y-minimum.y,z=maximum.z-minimum.z;
    const float xy=x+y,total=z+xy,radius=.25f*total;
    return .4f<radius?radius:.4f;
}
int32_t originalAiFireAimControls(const AiControlProperty& p){return int32_t(shift(p.controls[2])|shift(p.controls[3]));}
int32_t originalAiFireLookControls(const AiControlProperty& p){return int32_t(shift(p.controls[4])|shift(p.controls[5]));}
AiFirePlanAim originalAiFirePlanAim(const AiAimServices& services,uint32_t h,uint64_t controls,int behavior,std::optional<V3> point){
    auto stop=[](AiPlanContext&){return false;};
    std::shared_ptr<AiInfantryAimPlan> plan;
    if(point)plan=std::make_shared<AiAimAtPointPlan>(services,h,*point,stop,controls,behavior);
    else plan=std::make_shared<AiAimAtObjectPlan>(services,h,V3{},stop,controls,behavior);
    return {plan,[plan](float radius,bool single){return originalAiAimPrecision(plan,radius,single);}};
}
std::shared_ptr<AiPlanStatement> originalAiInfantryCreateFirePlan(const AiInfantryFiringState& state,int behavior,const AiInfantryFirePlanServices& s){
    demand(s.fire.information&&(s.fire.station||(s.fire.armament&&s.control))&&s.ownTemplate,"Fire plan requires actual own Information/Armament/Control/template");
    const auto handle=call(s.fire.currentHandle);const auto* own=s.fire.information->lookup(handle);
    demand(own&&own->object&&(s.fire.station||(own->object->templateClass==0x9493&&s.fire.armament->hasInformation(*own)&&s.control->hasInformation(handle))),"Fire plan has absent or mismatched Soldier Information");
    demand(!state.poseEnabled||state.pose.has_value(),"Original Fire pose was not produced");
    const auto mobile=s.ownTemplate->plugins[2];
    const bool turnable=mobile&&mobile->mobile&&mobile->mobile->isTurnable;
    std::shared_ptr<AiFireWeapon> weapon=s.fire.station?s.fire.station->fireWeapon(handle,state.weapon):s.fire.armament->weapon(handle,state.weapon);demand(bool(weapon),"Fire plan weapon slot is absent");
    const auto& authored=weapon->firearm().definition();
    const bool heated=!weapon->definition().isThrown&&authored.heatPerFire>authored.coolingPerSecond;
    // Reuse ordinary firearm admission before creating any aim/notification
    // consumers. This temporary leaf has no input or random side effects.
    (void)originalAiOrdinaryFireTrigger(*weapon,[](AiPlanContext&){return false;},[](AiPlanContext&){return false;},behavior);
    demand(bool(s.notifyTarget),"Missing original Spotted shot-notification consumer");
    const auto variable=[weapon]{return weapon;};
    const auto zero=[] {return 0;};const auto yes=[](AiPlanContext&){return true;};const auto no=[](AiPlanContext&){return false;};
    auto root=std::make_shared<AiParallelPlan>(behavior,false);
    if(state.poseEnabled)root->append(std::make_shared<AiWaypointPosePlan>(behavior,unsigned(*state.pose),false,s.pose,s.sharedUniform));
    auto counter=std::make_shared<int>(0);
    auto dead=originalAiObjectHealthCondition(state.target,0,s.objects);
    AiPlanCondition keep=state.count<0?dead:AiPlanCondition([counter,limit=state.count,dead](AiPlanContext& c){return *counter<limit&&!dead(c);});
    const bool reloadable=!authored.autoReload&&weapon->magazines()!=1;
    auto sharedEmpty=std::make_shared<bool>(false);
    auto empty=originalAiWeaponMagazineCondition(variable,zero,false);
    std::vector<AiPlanCondition> reloadConditions;
    if(reloadable)reloadConditions.push_back([empty,sharedEmpty](AiPlanContext& c){return *sharedEmpty=empty(c);});
    if(heated){
        // BAPConWeaponHeat(0.85,0.6) inside NOT. The upper threshold
        // switches to cooling at equality, the lower switches back at equality.
        reloadConditions.push_back([weapon,cooling=false](AiPlanContext&)mutable{
            const float heat=weapon->heat();
            if(cooling){if(heat<=.6f)cooling=false;}
            else if(!(heat<.85f))cooling=true;
            return cooling;
        });
    }
    auto reload=std::make_shared<AiParallelPlan>(behavior);
    if(reloadable){
        auto trigger=std::make_shared<AiFireTriggerPlan>(24,false,yes,no,AiFireCondition{},0x1000000,behavior);
        // getNewSharedCondition returns a reader of the stored bool; it does
        // not run the original magazine predicate a second time.
        reload->append(std::make_shared<AiIfPlan>([sharedEmpty](AiPlanContext&){return *sharedEmpty;},trigger,nullptr,behavior,true));
    }
    reload->append(std::make_shared<AiResetControlsPlan>(*weapon->definition().fireInput,behavior));
    const auto& controls=s.fire.station?s.fire.station->control(*own->object).property(handle):s.control->property(handle);
    auto look=call(s.createLook,state.target,mask(originalAiFireLookControls(controls)),behavior);
    demand(look&&look->id()==19,"Fire plan requires original LookAtObject statement");reload->append(look);
    auto shoot=std::make_shared<AiSerialPlan>(behavior);
    auto firstMagazine=std::make_shared<int>(0);
    shoot->append(originalAiWeaponMagazineSnapshot(weapon,firstMagazine,behavior));
    auto firing=std::make_shared<AiParallelPlan>(behavior,false);
    if(reloadable)firing->append(std::make_shared<Finished>(std::make_shared<AiResetControlsPlan>(24u,behavior),behavior));
    auto aim=call(s.createAim,state.target,mask(originalAiFireAimControls(controls)),behavior,
        state.aimAtPoint?std::optional<V3>(state.aimPoint):std::nullopt);
    demand(aim.statement&&aim.statement->id()==6&&bool(aim.precision),"Fire plan requires original aim and Precision");
    firing->append(aim.statement);
    const auto bounds=call(s.targetBounds,state.target);
    // Original requests both transforms and computes this discarded distance
    // before the type-dependent radius. Preserve observable getter order.
    const auto target=call(s.objects,state.target);demand(bool(target),"Fire plan target Information disappeared during construction");
    const auto tp=call(target->position);const auto op=own->position();
    const float y=tp.y-op[1],x=tp.x-op[0],z=tp.z-op[2];
    (void)std::sqrt(std::fma(z,z,std::fma(x,x,float(y*y))));
    const float radius=originalAiFirePrecisionRadius(call(s.targetTypes,state.target),bounds.first,bounds.second);
    auto precision=aim.precision(radius,!weapon->definition().burst);
    auto stop=originalAiOrCondition({originalAiWeaponMagazineCondition(variable,[firstMagazine]{return *firstMagazine;},true),empty});
    firing->append(originalAiOrdinaryFireTrigger(*weapon,std::move(precision),std::move(stop),behavior));shoot->append(firing);
    auto after=std::make_shared<AiParallelPlan>(behavior,false);
    auto notify=std::make_shared<AiParallelPlan>(behavior);
    notify->append(originalAiFiringNotification(state.target,s.notifyTarget,behavior));
    if(state.count>=0)notify->append(std::make_shared<Increment>(counter,behavior));
    after->append(std::make_shared<AiIfPlan>(originalAiNotCondition(empty),notify,nullptr,behavior,true));
    after->append(std::make_shared<AiResetControlsPlan>(false,true,true,behavior));shoot->append(after);
    std::shared_ptr<AiPlanStatement> choice=std::make_shared<AiIfPlan>(originalAiOrCondition(std::move(reloadConditions)),reload,shoot,behavior,true);
    if(turnable&&s.fire.station&&s.fire.station->position(*own->object).isPrimary()){
        auto combined=std::make_shared<AiParallelPlan>(behavior);
        // 0x69ed10 passes the raw driveTurnControl id in the mask field.
        combined->append(call(s.createTurnTo,state.target,0.0872664601f,mask(int32_t(controls.controls[1])),behavior));
        combined->append(choice);choice=combined;
    }else demand(!turnable||s.fire.station,"Turnable soldier requires its authored hull controls");
    root->append(std::make_shared<AiIfPlan>(std::move(keep),choice,std::make_shared<End>(behavior),behavior,true));return root;
}
}
