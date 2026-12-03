// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_infantry_special.hpp"
#include "ai_infantry_fire_selection.hpp"

#include "ai_plan_combiners.hpp"
#include <algorithm>
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {namespace {
template<class F,class... A> decltype(auto) call(const F& f,A&&... a){
    demand(bool(f),"Missing original MedicAssist provider");return f(std::forward<A>(a)...);
}
struct View {
    const AiMedicInformation& object;
    explicit View(const AiMedicInformation& o):object(o){demand(bool(o.real)!=bool(o.known),"Medic needs exactly one actual Information carrier");}
    uint32_t handle()const{return object.real?object.real->handle:object.knownHandle;}
    uint32_t types()const{return object.real?object.real->types:object.known->types();}
    uint32_t flags()const{return object.real?object.real->flags:object.known->flags();}
    int side()const{return object.real?object.real->side:object.known->side();}
    V3 position()const{const auto p=object.real?object.real->position():object.known->position();return {p[0],p[1],p[2]};}
    const M4& transformation()const{return object.real?object.real->transformation():object.known->transformation();}
    float temperature()const{return object.real?object.real->temperature:object.known->temperature();}
};
float square(V3 p){return std::fma(float(p.z),float(p.z),std::fma(float(p.x),float(p.x),float(p.y*p.y)));}
float length(V3 p){return float(std::sqrt(double(square(p))));}
float dot(V3 a,V3 b){return std::fma(float(a.z),float(b.z),std::fma(float(a.x),float(b.x),float(a.y*b.y)));}
int category(const AiMedicInformation& o,int count){const int c=call(o.strengthType);demand(c>=0&&c<count,"Medic Physical strength class outside original array");return c;}
uint64_t mask(int32_t value){return uint64_t(int64_t(value));}
uint64_t triggerMask(unsigned input){const unsigned shift=input&63u;return mask(shift<32?int32_t(uint32_t(1)<<shift):0);}
std::shared_ptr<AiFireTriggerPlan> trigger(unsigned input,int behavior){
    return std::make_shared<AiFireTriggerPlan>(input,false,[](AiPlanContext&){return true;},
        [](AiPlanContext&){return false;},AiFireCondition{},triggerMask(input),behavior);
}
std::vector<AiFireSelectionWeapon> slots(AiSoldierArmament& armament,uint32_t handle){
    std::vector<AiFireSelectionWeapon> out;const auto snapshot=armament.weapons(handle);
    for(size_t n=0;n<snapshot.size();++n){if(!snapshot[n]){out.push_back({});continue;}
        auto weapon=armament.weapon(handle,int(n));demand(bool(weapon),"Medic Armament has a slot without its actual weapon");
        out.push_back({&weapon->definition(),[weapon]{return weapon->ammunition();}});}
    return out;
}
}
void originalAiMedicFriendlyUnits(V3 p,std::vector<uint32_t>& output,const AiMedicAssistServices& s){
    const auto* current=call(s.current);output.clear();if(!current)return;
    const int predicateSide=call(s.side),gridSide=call(s.side);
    auto include=[&](void* pointer){const View v(call(s.gridInformation,pointer));return v.side()==predicateSide&&(v.flags()&8u);};
    call(s.grid,0,true).withinCircle({p.x,p.z},40.f,output,include);
    call(s.grid,gridSide,true).withinCircle({p.x,p.z},40.f,output,include);
}
bool originalAiMedicApplicable(const AiLiveInformation& information,const AiSoldierArmament& armament){
    if(!(information.flags&16u))return false;
    demand(armament.hasInformation(information),"Published Medic Armament lacks its actual generation binding");
    const auto& weapons=armament.weapons(information.handle);
    for(size_t n=0;n<weapons.size();++n)if(weapons[n]){
        const auto weapon=armament.weapon(information.handle,int(n));
        demand(bool(weapon),"Medic applicability requires its real weapon");if(weapon->definition().healing)return true;
    }
    return false;
}
void originalAiMedicInitialize(AiMedicGeneratorState& state,uint32_t target,int weapon){
    state.initiated=true;state.target=target;state.weapon=weapon;
}
void originalAiMedicReset(AiMedicAssistState& state){
    state.generator.initiated=false;state.urgency=0;state.changed=true;state.target=UINT32_MAX;
}
static bool traceMedicApproach(const AiMedicAssistServices& services,int searchType,const View& target,
        V3 position,float weaponRange,AiMapPoint& validPoint){
    const auto& forward=target.transformation().columns[2];
    const float offset=(weaponRange+call(target.object.radius))-1.f;
    return call(services.traceValidPoint,searchType,AiMapPoint{position.x,position.z},
        AiMapPoint{position.x+(-forward.x)*offset,position.z+(-forward.z)*offset},validPoint);
}
float originalAiMedicAssistUrgency(AiMedicAssistState& state,uint8_t behavior,bool reevaluate,
    float weight,const AiMedicAssistServices& s){
    if(!reevaluate){
        demand(state.target.has_value(),"Medic cheap evaluation reads unwritten constructor target");
        const auto* target=call(s.resolve,*state.target);
        // Original reads Bot side before the candidate side virtual.
        const int side=target?call(s.side):0;
        if(!target||View(*target).side()!=side){
            state.changed=state.urgency!=0;state.urgency=0;state.generator.initiated=false;return 0;}
        state.changed=false;if(!state.generator.initiated)state.urgency=0;return state.urgency;
    }
    const int count=call(s.strengthClasses);demand(count>=0&&count<=6,"Native Medic guard: authored strength array size");
    const auto* own=call(s.current);demand(own&&own->real,"Medic requires actual current own-side Information");
    const View self(*own);const V3 origin=self.position();
    if(!(self.types()&0x40u)&&!(self.types()&0x10u)){
        const float water=call(s.waterHeight,origin.x,origin.z),ground=call(s.terrainHeight,origin.x,origin.z);
        if(water-ground>.75f){state.changed=true;call(s.setFiringTarget,UINT32_MAX);state.generator.initiated=false;state.urgency=0;return 0;}
    }
    const bool hasMobile=(self.flags()&4u)!=0;int searchType=-2;
    if(hasMobile){demand(s.mobile&&s.mobile->hasInformation(*own->real),"Medic Mobile flag lacks actual own Mobile");searchType=s.mobile->searchType(self.handle());}
    demand(s.armament&&s.armament->hasInformation(*own->real),"Medic requires actual own Armament");
    const auto weapons=slots(*s.armament,self.handle());
    std::array<int,6> selected;selected.fill(-1);std::array<int,6> strength{};std::array<float,6> rangeSquared{};
    for(size_t n=0;n<weapons.size();++n){const auto& w=weapons[n];if(!w.definition||!w.definition->healing||call(w.ammunition)<=1)continue;
        for(int c=0;c<count;++c)if(w.definition->battleStrength[size_t(c)]>strength[size_t(c)]){
            strength[size_t(c)]=w.definition->battleStrength[size_t(c)];selected[size_t(c)]=int(n);
            rangeSquared[size_t(c)]=w.definition->maximumRange*w.definition->maximumRange;}}
    std::vector<uint32_t> candidates;originalAiMedicFriendlyUnits(origin,candidates,s);
    const float soldierRadio=1.f+call(s.radioValue,0x28u),otherRadio=1.f+call(s.radioValue,0x36u);
    float total=0,best=0;uint32_t target=0;int weapon=-1;unsigned orderedCount=0;
    for(uint32_t h:candidates){const auto* o=call(s.resolve,h);if(!o)continue;const View seen(*o);if(!(seen.flags()&1u))continue;
        const int c=category(*o,count);if(selected[size_t(c)]==-1)continue;
        const float health=call(o->health);if(!(health<.95f&&health>0))continue;
        const V3 position=seen.position(),normal=call(s.terrainNormal,position.x,position.z);
        const auto& transform=seen.transformation();const V3 up={transform.columns[1][0],transform.columns[1][1],transform.columns[1][2]};
        if(dot(up,normal)<.7071f)continue;
        if(call(o->unitProperty).alwaysTargetSoldier)continue;
        // PPC ble branches on !GT, including unordered comparison.
        if(square(position-origin)>rangeSquared[size_t(c)]){
            if(!hasMobile)continue;
            if(call(o->unitProperty).useNoPathfindingToGetToObject){
                // 0x6cedb4 reads the squared range table here. The plan constructor
                // below separately loads the weapon's unsquared maximum range.
                AiMapPoint valid{};
                if(!traceMedicApproach(s,searchType,seen,position,rangeSquared[size_t(c)],valid))continue;
            }else if(!call(s.pointIsValid,searchType,AiMapPoint{position.x,position.z}))continue;
        }
        bool ordered=false;
        if(call(s.isOrderedBehavior,behavior)&&call(s.isTakingOrders)&&call(s.orderList,behavior).size()>orderedCount){
            const auto& list=call(s.orderList,behavior);const auto& second=call(s.orderList,behavior);
            const auto found=std::find(second.begin(),second.end(),h);const auto& end=call(s.orderList,behavior);
            demand(&list==&second&&&list==&end,"Medic order list identity changed within original read sequence");ordered=found!=end.end();
        }
        const float distance=length(position-origin);float numerator=seen.temperature();
        if(ordered){++orderedCount;numerator=call(s.orderedMemoryFactor)*numerator;}
        const float value=numerator/float(originalAiSCurve(health)*distance);total+=value;
        const float ranked=value*((seen.types()&0x400000u)?soldierRadio:otherRadio);
        if(ranked>best){best=ranked;target=h;weapon=selected[size_t(category(*o,count))];}
    }
    if(call(s.isOrderedBehavior,behavior)&&call(s.isTakingOrders)&&call(s.orderList,behavior).empty())total*=call(s.orderedMemoryFactor);
    state.urgency=weight*float(4.f*originalAiFireDecliningCurve(total));
    state.changed=state.target?std::optional<bool>(*state.target!=target):std::nullopt;
    state.target=target;originalAiMedicInitialize(state.generator,target,weapon);return state.urgency;
}
namespace {
int selectMedicWeapon(AiSoldierArmament& armament,uint32_t handle,int preferred,float distance,
        const AiMedicInformation& target){
    const int strength=call(target.strengthType);
    const auto weapons=slots(armament,handle);
    return originalAiChooseFireWeapon(weapons,preferred,distance,strength,false,true);
}
}
AiPlanCondition originalAiObjectMovedCondition(uint32_t handle,float radius,AiConditionObjects objects){
    struct State {V3 position{0,0,0};};auto state=std::make_shared<State>();const float radiusSquared=radius*radius;
    return [handle,radiusSquared,objects=std::move(objects),state](AiPlanContext&){
        const auto object=call(objects,handle);if(!object)return false;
        if(!(square(call(object->position)-state->position)>radiusSquared))return false;
        state->position=call(object->position);return true;
    };
}
std::shared_ptr<AiPlanStatement> originalAiMedicAssistPlan(AiMedicGeneratorState& state,int behavior,
    bool hasPlan,std::shared_ptr<AiPlanStatement>& current,const AiMedicPlanServices& s){
    if(!state.initiated){if(s.clearDebugger)s.clearDebugger();call(s.clearContext);current.reset();return {};}
    demand(state.target&&state.weapon,"Medic generator forced before target/weapon initialization");
    if(hasPlan&&current&&current->behaviorId==behavior&&current->id()==14&&current->infoType()==0){
        const auto old=std::dynamic_pointer_cast<AiInfantryFireInfoPlan>(current);
        demand(bool(old),"Medic Fire-wrapper identity lacks concrete carrier");if(old->target==*state.target)return current;
    }
    if(s.clearDebugger)s.clearDebugger();current.reset();call(s.clearContext);
    const auto* own=call(s.objects.current);const auto* target=call(s.objects.resolve,*state.target);
    if(!own||!(View(*own).flags()&8u)||!(View(*own).flags()&4u)||!target)return {};
    const View self(*own),seen(*target);demand(own->real,"Medic plan requires actual own-side Information");
    auto* armament=s.objects.armament;auto* mobile=s.objects.mobile;
    demand(armament&&armament->hasInformation(*own->real)&&mobile&&mobile->hasInformation(*own->real)&&
        s.control&&s.control->hasInformation(self.handle()),"Medic plan lacks actual Armament/Mobile/Control");
    const auto destination=seen.position(),origin=self.position();const float distance=length(destination-origin);
    const int selected=selectMedicWeapon(*armament,self.handle(),*state.weapon,distance,*target);
    if(selected==-1){call(own->updateObject);return {};}
    auto weapon=armament->weapon(self.handle(),selected);demand(bool(weapon),"Medic selected slot lost its actual weapon");
    const auto& definition=weapon->definition();demand(definition.activationInput&&definition.fireInput,"Medic weapon input is unwritten");
    auto serial=std::make_shared<AiSerialPlan>(behavior);
    if(*definition.activationInput==55)serial->append(std::make_shared<AiResetControlsPlan>(true,false,true,behavior));
    else{auto activation=std::make_shared<AiParallelPlan>(behavior);
        activation->append(std::make_shared<AiResetControlsPlan>(true,false,true,behavior));
        activation->append(trigger(*definition.activationInput,behavior));serial->append(activation);}
    const auto magazine=[weapon]{return weapon;};
    auto charged=originalAiNotCondition(originalAiWeaponMagazineCondition(magazine,[]{return 2;},false));
    bool wrapperFlag=false;
    if((own->real&&own->real==target->real)||(own->known&&own->known==target->known)){
        auto child=std::make_shared<AiIfPlan>(std::move(charged),trigger(*definition.fireInput,behavior),nullptr,behavior,true);
        serial->append(std::make_shared<AiWhilePlan>(originalAiObjectHealthCondition(*state.target,.95f,s.conditions),child,behavior));
    }else{
        const float range=float(.9f*definition.maximumRange)+call(target->radius);
        const auto& unit=call(target->unitProperty);
        auto finished=[objects=s.conditions,h=*state.target,
            near=originalAiObjectDistanceTest(*state.target,range,false,false,s.conditions,s.currentHandle)]{
            return !call(objects,h)||near();
        };
        if(unit.useNoPathfindingToGetToObject){
            AiMapPoint valid{};const View seen(*target);
            traceMedicApproach(s.objects,mobile->searchType(self.handle()),seen,seen.position(),definition.maximumRange,valid);
            AiMoveToFindingArguments args;args.target={valid[0],0,valid[1]};
            args.breakCondition=std::move(finished);args.behavior=behavior;args.cacheZero=true;
            args.property44=mobile->maximumSpeed(self.handle());args.property48=mobile->maximumSpeed(self.handle());
            args.controls=mask(originalAiWaypointDriveControls(s.control->property(self.handle())));
            auto move=call(s.createMovement,std::move(args));demand(bool(move),"Medic requires a vehicle approach point");serial->append(move);
        }else{
            AiMoveToObjectFindingArguments args;args.target=*state.target;args.range=range;
            args.breakCondition=[finished](AiPlanContext&){return finished();};
            args.property44=mobile->maximumSpeed(self.handle());args.property48=mobile->maximumSpeed(self.handle());
            args.controls=mask(originalAiWaypointDriveControls(s.control->property(self.handle())));args.behavior=behavior;args.cacheTwo=true;
            args.reinitializeCondition=originalAiObjectMovedCondition(*state.target,.5f*range,s.conditions);args.minimumDistance=0;
            auto move=call(s.createMoveToObject,std::move(args));demand(bool(move),"Medic requires concrete MoveToObjectFinding");serial->append(move);
        }
        serial->append(std::make_shared<AiResetControlsPlan>(true,true,true,behavior));
        auto conditions=originalAiAndCondition({originalAiObjectExistsCondition(*state.target,s.conditions),
            originalAiObjectHealthCondition(*state.target,.95f,s.conditions),
            originalAiObjectDistanceCondition(*state.target,range,false,false,s.conditions,s.currentHandle)});
        auto look=[&]{return std::make_shared<AiLookAtObjectPlan>(s.aim,*state.target,.08726646f,
            [](AiPlanContext&){return false;},mask(originalAiFireLookControls(s.control->property(self.handle()))),behavior);};
        auto heal=std::make_shared<AiParallelPlan>(behavior);heal->append(look());heal->append(trigger(*definition.fireInput,behavior));
        auto otherwise=look();auto choose=std::make_shared<AiIfPlan>(std::move(charged),heal,otherwise,behavior,true);
        serial->append(std::make_shared<AiWhilePlan>(std::move(conditions),choose,behavior));wrapperFlag=!call(target->unitProperty).hasExposedSoldier;
    }
    auto result=std::make_shared<AiInfantryFireInfoPlan>(*state.target,wrapperFlag,false,selected,serial,behavior);
    demand(s.input,"Medic plan lacks actual BotMain PlayerInput");originalAiBotResetControls(*s.input,self.types(),s.isDead,true,true,true);
    return result;
}
namespace {
class MedicBehavior final:public AiDecisionBehavior {
    AiMedicAssistServices urgencyServices_;AiMedicPlanServices planServices_;AiMedicAssistState state_;
    bool initiated()const override{return state_.generator.initiated;}
    std::shared_ptr<AiPlanStatement> createPlan(AiBotPlanState& bot)override{
        return originalAiMedicAssistPlan(state_.generator,definition.id,!bot.invalid&&bool(bot.plan),bot.plan,planServices_);
    }
public:
    MedicBehavior(AiBehaviorDeclaration d,AiMedicAssistServices u,AiMedicPlanServices p,AiMedicAssistState state):
        AiDecisionBehavior(std::move(d)),urgencyServices_(std::move(u)),planServices_(std::move(p)),state_(std::move(state)){}
    const char* missingPlanProvider()const override{
        const auto& g=state_.generator;const auto& s=planServices_;
        if(!g.initiated||!g.target||!g.weapon||!s.targetUsesVirtualFire||!s.targetUsesVirtualFire(*g.target))return nullptr;
        const auto* own=call(s.objects.current);const auto* target=call(s.objects.resolve,*g.target);
        if(!own||!own->real||!target||(own->real->types&0x10u)||(own->real->flags&12u)!=12u)return nullptr;
        const View self(*own);auto& armament=*s.objects.armament;
        const int selected=selectMedicWeapon(armament,self.handle(),*g.weapon,length(View(*target).position()-self.position()),*target);
        if(selected<0)return nullptr;
        for(int slot:{armament.activeWeapon(self.handle()),selected}){
            if(slot<0)continue;
            auto weapon=armament.weapon(self.handle(),slot);
            if(weapon&&!weapon->definition().indirect&&(!s.supportsVirtualWeapon||!s.supportsVirtualWeapon(*weapon)))
                return "MedicAssist requires distant target virtual-hit simulation";
        }
        return nullptr;
    }
    void calculate(bool evaluate,float weight)override{
        urgency=originalAiMedicAssistUrgency(state_,definition.id,evaluate,weight,urgencyServices_);
        demand(state_.changed.has_value(),"Medic first changed flag depends on an unwritten retail target allocation");changed=*state_.changed;
    }
    void reset()override{originalAiMedicReset(state_);urgency=0;activeUrgency=1e-4f;changed=true;}
    void resetGenerator()override{state_.generator.initiated=false;}
    void forceInitiated()override{state_.generator.initiated=true;}
    bool applicable(const AiLiveInformation& information)const override{
        demand(urgencyServices_.armament,"Medic applicability lacks actual Armament");return originalAiMedicApplicable(information,*urgencyServices_.armament);
    }
};
}
std::shared_ptr<AiDecisionBehavior> originalAiInfantryMedicBehavior(const AiBehaviorDeclaration& declaration,
    AiMedicAssistServices urgency,AiMedicPlanServices plan,AiMedicAssistState initial){
    demand(declaration.urgencyGenerator=="BBMedicAssist"&&declaration.planGenerator=="BBPMedicAssist","Wrong original MedicAssist factory declaration");
    return std::make_shared<MedicBehavior>(declaration,std::move(urgency),std::move(plan),std::move(initial));
}
}
