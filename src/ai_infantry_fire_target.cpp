// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_vehicle_positions.hpp"
#include "retail_ai_curves.hpp"
#include "ai_infantry_fire_target.hpp"
#include "particle_effects.hpp"
#include "ai_waypoints.hpp"
#include "ppc_numeric.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
template<class F,class... A> decltype(auto) call(const F& f,A&&... a){demand(bool(f),"Missing original Fire target provider");return f(std::forward<A>(a)...);}
struct View {
    const AiFireTargetInformation& object;
    explicit View(const AiFireTargetInformation& v):object(v){demand(bool(v.real)!=bool(v.known),"Fire Information requires exactly one real/known generation");}
    uint32_t handle()const{return object.real?object.real->handle:object.knownHandle;}
    uint32_t types()const{return object.real?object.real->types:object.known->types();}
    uint32_t flags()const{return object.real?object.real->flags:object.known->flags();}
    int side()const{return object.real?object.real->side:object.known->side();}
    V3 position()const{const auto p=object.real?object.real->position():object.known->position();return {p[0],p[1],p[2]};}
    float temperature()const{return object.real?object.real->temperature:object.known->temperature();}
};
float square(V3 p){return std::fma(float(p.z),float(p.z),std::fma(float(p.x),float(p.x),float(p.y*p.y)));}
float length(V3 p){return float(std::sqrt(double(square(p))));}
float dot(V3 a,V3 b){return std::fma(float(a.z),float(b.z),std::fma(float(a.x),float(b.x),float(a.y*b.y)));}
int category(const AiFireTargetInformation& o){const int n=call(o.strengthType);demand(n>=0&&n<6,"Native guard: Fire Physical class outside original array");return n;}
float modifiedSoftStep(float x){const float base=std::fma(2.f,x,-.95f);const float power=float(std::pow(double(base),21.));return std::fma(1.012f,power,1.f);}
const std::array<float,34>& variationTable(){static const auto table=[](){std::array<float,34> out{};const float step=1.f/33.f;
    for(unsigned i=0;i<=33;++i)out[i]=modifiedSoftStep(float(double(i)*double(step)));
    out[0]=modifiedSoftStep(0);out[33]=modifiedSoftStep(1);return out;}();return table;}
bool ordered(const AiFireTargetServices& s,uint8_t behavior){return call(s.isOrderedBehavior,behavior)&&call(s.isTakingOrders);}
bool orderedTarget(const AiFireTargetServices& s,uint8_t behavior,unsigned count,uint32_t target){
    if(!ordered(s,behavior))return false;const auto& list=call(s.orderList,behavior);
    // PPC cntlzw/slw tests list.size()>count (not equality or nonemptiness).
    if(list.size()<=count)return false;return std::find(list.begin(),list.end(),target)!=list.end();
}
void clear(AiFireTargetState& state,const AiFireTargetServices& s,bool changed,bool invalidate){state.changed=changed;call(s.setFiringTarget,UINT32_MAX);call(s.resetGenerator);state.urgency=0;if(invalidate)state.target=UINT32_MAX;}
}
float originalAiFireWeaponStrength(int strength,int ammunition,float unconfirmed){
    if(ammunition==-1)ammunition=65536;
    if(ammunition<1)return 0;
    return float(strength)/(1.f+std::fma(20.f,unconfirmed,10.f)/float(ammunition));
}
float& AiFireTargetShared::feedbackFor(uint32_t h){return feedback.try_emplace(h,-10000.f).first->second;}
const std::array<float,101>& originalAiFireDecliningCurveValues(){return retailGameplayTables().declining;}
float originalAiFireDecliningCurve(float value){
    if(value>1)return 1;if(value<0)return 0;
    const float scaled=100.f*value;const int index=std::clamp(originalPpcFctiwz(scaled),0,99);
    // Original0x6090d8 subtracts the scaled value from ITSELF. Its apparent
    // interpolation is quantized, including value==1 returning entry99.
    const auto& declining=originalAiFireDecliningCurveValues();
    const float fraction=scaled-scaled;return std::fma(1.f-fraction,declining[size_t(index)],fraction*declining[size_t(index)+1]);
}
float originalAiFirePairVariation(uint32_t own,uint32_t terminalTarget){
    ParticleRandom random((own+2u*terminalTarget)&0x7fffffffu);const float x=random.uniform();
    const float step=1.f/33.f;const int index=originalPpcFctiwz(x/step);if(index>=33)return x;
    demand(index>=0,"Native guard: Fire custom curve index outside table");const float fraction=(x-float(step*float(index)))/step;
    const auto& table=variationTable();return std::fma(fraction,table[size_t(index)+1]-table[size_t(index)],table[size_t(index)]);
}
void originalAiUnarmedFireTarget(AiFireTargetState& state,uint8_t behavior,bool reevaluate,float weight,const AiFireTargetServices& s){
    if(!reevaluate){
        state.changed=!call(s.resolve,state.target);
        if(state.changed){call(s.setFiringTarget,UINT32_MAX);state.urgency=0;}
        else call(s.addFireInclination,state.urgency);
        return;
    }
    const auto& armour=call(s.armourClassValues);
    const auto* own=call(s.current);
    demand(own&&own->real,"Unarmed Fire requires actual controlled Information");
    const View self(*own);
    const int ownClass=category(*own),side=self.side();
    const V3 position=self.position();
    const uint32_t previous=state.target;
    const auto* area=call(s.assignedArea);
    const float ownArea=area&&!originalAiStrategicAreaContains(*area,position)?.75f:1.f;
    float previousScore=0,best=0;
    bool foundPrevious=false;
    unsigned orderCount=0;
    for(const auto* spotted:call(s.enemies)){
        demand(spotted,"Missing classified Unarmed Fire enemy record");
        const auto* target=call(s.resolve,spotted->information);
        if(!target)continue;
        const View seen(*target);
        if(seen.side()==side||!(seen.flags()&1u)||(seen.types()&(0x40000u|0x200000u|0x1000000u)))continue;
        if(call(target->health)<=0)continue;
        const V3 point=target->mobile?call(target->mobile->positionEstimate):spotted->worldPoint;
        const float distance=std::max(length(point-position),.5f);
        if(distance>250.f)continue;
        float lost=1;
        if(spotted->lost){
            demand(spotted->lostTime.has_value(),"Unarmed Fire lost sight without its timestamp");
            lost=1.f/std::fma(.05f,float(call(s.time)-double(*spotted->lostTime)),1.f);
        }
        if(orderedTarget(s,behavior,orderCount,seen.handle()))++orderCount;
        const float region=own->mobile&&area&&!originalAiStrategicAreaContains(*area,point)?ownArea*.75f:ownArea;
        const float attenuation=lost/std::max(.1f,.2f*(1.5f*distance));
        auto orderWeight=[&](uint32_t h){
            if(!orderedTarget(s,behavior,orderCount,h))return 1.f;
            ++orderCount;return call(s.orderedMemoryFactor);
        };
        float score=0;
        if(seen.types()&0x20000000u){
            const float rating=armour[size_t(category(*target))]*seen.temperature();
            score=(region*(orderWeight(seen.handle())*rating))*attenuation;
        }else{
            if(!(seen.flags()&8u)||!call(target->occupied,side))continue;
            uint32_t cursor=call(target->childrenCursor);
            const auto targetClass=category(*target);
            float strength=0;
            for(const auto* child=target;child;child=call(s.resolve,call(target->nextChild,cursor,side))){
                const View childView(*child);
                const float threat=call(child->unit).battle[size_t(ownClass)];
                strength+=threat;
                const float rating=armour[size_t(targetClass)]*(childView.temperature()+threat);
                score=std::fma(region,orderWeight(childView.handle())*rating,score);
            }
            score*=attenuation;
            if(strength<=float(call(s.harmlessThreshold)))score*=.33f;
        }
        if(seen.handle()==previous){foundPrevious=true;previousScore=score;}
        if(score>best){best=score;state.target=seen.handle();}
    }
    float radio=1.f+call(s.radioValue,0x25u);
    radio*=1.f+call(s.radioValue,0x2bu);
    radio*=1.f-call(s.radioValue,0x26u);
    if(!(best>0)){
        state.changed=!foundPrevious;call(s.setFiringTarget,UINT32_MAX);state.urgency=0;return;
    }
    const bool retained=foundPrevious&&1.2f*previousScore>best;
    if(retained)state.target=previous;
    if(ordered(s,behavior)&&call(s.orderList,behavior).empty())best*=call(s.orderedMemoryFactor);
    state.changed=!retained;
    state.urgency=(radio*weight)*originalAiFireDecliningCurve(2.f*best);
    call(s.addFireInclination,state.urgency);
}
float originalAiInfantryFireTargetUrgency(AiFireTargetState& state,uint8_t behavior,bool reevaluate,float weight,const AiFireTargetServices& s){
    if(!reevaluate){
        if(!call(s.generatorInitiated)){state.changed=false;state.urgency=0;return 0;}
        if(!call(s.resolve,state.target)){clear(state,s,true,false);return 0;}
        state.changed=false;call(s.addFireInclination,state.urgency);return state.urgency;
    }
    const double now=call(s.time);const auto& armour=call(s.armourClassValues);
    demand(s.shared,"Fire requires its original shared feedback map");auto& shared=*s.shared;
    if(float(now-double(shared.feedbackSweep))>60.f){for(auto i=shared.feedback.begin();i!=shared.feedback.end();)if(!call(s.resolve,i->first))i=shared.feedback.erase(i);else ++i;shared.feedbackSweep=float(now);}
    const auto* own=call(s.current);demand(own&&own->real,"Fire requires actual own-side current Information");const View self(*own);const int side=self.side();const V3 position=self.position();
    if(!(self.types()&0x40u)&&!(self.types()&0x10u)){
        const float water=call(s.waterHeight,position.x,position.z),ground=call(s.terrainHeight,position.x,position.z);
        if(water-ground>.75f){clear(state,s,true,false);return 0;}
    }
    demand(own->unit&&(s.station||((self.types()&0x400000u)&&own->mobile&&s.armament&&s.armament->hasInformation(*own->real))),"Fire ordinary infantry requires actual Unit/Mobile/Armament");
    const int ownClass=category(*own);
    const int exposedClass=call(s.currentUnitProperty).hasExposedSoldier?call(s.exposedSoldierStrengthType):-1;
    demand(exposedClass>=-1&&exposedClass<6,"Invalid exposed soldier strength class");
    auto sightPoint=[&](const AiFireTargetInformation& target,const AiSpottedObject& seen){
        const auto& pose=target.real?target.real->transformation():target.known->transformation();
        V3 world;
        for(unsigned i=0;i<3;++i){const auto p=seen.localPoint;
            const float xy=std::fma(float(pose.columns[0][i]),float(p.x),float(pose.columns[1][i])*float(p.y));
            world[i]=pose.columns[3][i]+std::fma(float(pose.columns[2][i]),float(p.z),xy);
        }
        return world;
    };
    const uint32_t previous=state.target;const int previousWeapon=state.weapon;bool previousFound=false;float previousScore=0,best=0;int candidateWeapon=-1;unsigned orderedCount=0;
    const auto* area=call(s.assignedArea);
    const float ownArea=area&&!originalAiStrategicAreaContains(*area,position)?.75f:1.f;
    for(const auto* spotted:call(s.enemies)){
        demand(spotted,"Native guard: null spotted-enemy entry");const auto* target=call(s.resolve,spotted->information);if(!target)continue;const View seen(*target);
        if(side==seen.side()||!target->health||(seen.types()&(0x40000u|0x200000u|0x1000000u)))continue;
        if(call(target->health)<=0)continue;
        if(spotted->field28){demand(spotted->field30.has_value(),"Fire prediction gate reads unrecovered SpottedObject+0x30");if(*spotted->field30<0)continue;}
        if(float(now-double(shared.feedbackFor(seen.handle())))<20.f){
            float speed=own->mobile?call(own->mobile->speedMagnitude):0.f;if(seen.flags()&4u){demand(target->mobile.has_value(),"Fire target Mobile flag lacks actual plugin");speed+=call(target->mobile->speedMagnitude);}
            if(speed<2.f)continue;call(s.setHadPrecisionTime,float(call(s.time)));
        }
        float attackingFactor=1;
        if(const auto stamp=call(s.attackingSince,seen.handle())){float age=float(now-double(*stamp))/30.f;if(0.f>age)age=0;else if(1.f<age)age=1;attackingFactor=std::fma(-.5f,age,1.5f);}
        const V3 targetPosition=target->mobile?call(target->mobile->positionEstimate):spotted->worldPoint;
        V3 direction=targetPosition-position;float distance=length(direction);if(distance!=0)direction*=1.f/distance;if(distance<.5f)distance=.5f;
        if(!own->mobile){
            if(spotted->lost)continue;
            auto& control=s.station->control(*own->real->object);
            (void)control.cameraBasePosition(self.handle());
            if(!control.validatePosition(self.handle(),sightPoint(*target,*spotted)))continue;
        }
        float lostFactor=1;if(spotted->lost){demand(spotted->lostTime.has_value(),"Fire lost target lacks original timestamp");lostFactor=1.f/std::fma(.05f,float(now-double(*spotted->lostTime)),1.f);}
        std::array<float,8> weaponScores{};float bestWeapon=0,maxRange=0;std::shared_ptr<AiFireWeapon> selected;int slot=-1;
        size_t slotCount=s.station?8:s.armament->weapons(self.handle()).size();demand(slotCount<=8,"Invalid Fire slot table");
        for(size_t n=0;n<slotCount;++n){
            std::shared_ptr<AiFireWeapon> weapon=s.station?s.station->fireWeapon(self.handle(),int(n)):s.armament->weapon(self.handle(),int(n));
            if(!weapon)continue;
            const auto& definition=weapon->definition();const int targetClass=category(*target);const int strength=definition.battleStrength[size_t(targetClass)];
            const float spent=spotted->estimates[n]-spotted->previousEstimates[n];
            weaponScores[n]=originalAiFireWeaponStrength(strength,weapon->ammunition(),spent);
            if(weaponScores[n]>bestWeapon){bestWeapon=weaponScores[n];selected=weapon;slot=int(n);}if(definition.maximumRange>maxRange)maxRange=definition.maximumRange;
        }
        if(bestWeapon==0)continue;demand(bool(selected),"Fire weapon maximum has no original IWeapon");
        const V3 velocity=target->mobile?call(target->mobile->velocity):V3{0,0,0};const float speed=length(velocity);
        float region=ownArea;
        if(own->mobile&&!(self.types()&0x10u)&&area&&!originalAiStrategicAreaContains(*area,targetPosition))region*=.75f;
        float movement=0;bool specialAir=false;
        if(seen.types()&0x10u){if(!(s.station?s.station->isAntiAircraft(self.handle()):s.armament->isAntiAircraft(self.handle()))){if(distance>.5f*maxRange||speed>5.f){movement=0;specialAir=true;}}
            else if(distance<.9f*maxRange){movement=1;specialAir=true;}}
        if(!specialAir){
            if(target->mobile&&distance>maxRange){
                const float ownMax=own->mobile?call(own->mobile->maximumSpeed):0.f;const V3 ownVelocity=own->mobile?call(own->mobile->velocity):V3{};
                if(!(call(target->mobile->maximumSpeed)-ownMax>5.f))movement=.25f;
                else {const V3 currentVelocity=call(target->mobile->velocity);const V3 sideways={direction.z,0,-direction.x};float forward=dot(direction,currentVelocity)-dot(direction,ownVelocity);if(forward<0)forward=0;
                    float lateral=dot(sideways,currentVelocity)-dot(sideways,ownVelocity);if(lateral<0)lateral=0;
                    movement=.25f/std::fma(.5f,length(currentVelocity),std::fma(2.f,lateral,std::fma(2.f,forward,1.f)));}
            }else {region=.5f;movement=target->mobile?1.f/std::fma(.5f,length(call(target->mobile->velocity)),1.f):1.f;}
        }
        if(distance>maxRange){
            if(!own->mobile||distance-maxRange>5.f*call(own->mobile->maximumSpeed))continue;
        }else if(!own->mobile){
            V3 aim=sightPoint(*target,*spotted);
            if(target->mobile)aim+=call(target->mobile->positionEstimate)-seen.position();
            if(call(s.blockedFireLine,call(s.cameraPosition),aim,
                    std::array<ObjectNode*,3>{own->real->object,target->real?target->real->object:&target->known->object(),nullptr},
                    call(s.botLod)!=0,.7f,true))continue;
        }
        demand(!(seen.types()&0x20000000u),"Fire ITTargetTemperature branch is not admitted");
        if(!(seen.flags()&8u)||!call(target->occupied,side))continue;
        uint32_t cursor=call(target->childrenCursor),terminal=seen.handle();const int targetClass=category(*target);float score=0,enemyStrength=0;
        const AiFireTargetInformation* child=target;
        while(child){const View childView(*child);const auto* source=child;const uint32_t occupied=call(child->occupiedObject,side);if(occupied!=UINT32_MAX)if(const auto* occupant=call(s.resolve,occupied))source=occupant;
            const auto& strength=call(source->unit).battle;const float threat=strength[size_t(ownClass)];enemyStrength+=threat;
            float order=1;if(orderedTarget(s,behavior,orderedCount,terminal)){++orderedCount;order=call(s.orderedMemoryFactor);}
            const float integerThreat=float(originalPpcFctiwz(exposedClass<0?threat:std::max(threat,strength[size_t(exposedClass)])));const float thermal=integerThreat+childView.temperature();const float both=thermal+call(own->unit).battle[size_t(targetClass)];
            const float rating=armour[size_t(targetClass)]*both;score=std::fma(region,order*rating,score);
            terminal=call(target->nextChild,cursor,side);child=call(s.resolve,terminal);
        }
        float range=1.f-distance/float(1.5f*maxRange);if(!(0.f<range))range=0;
        float factor=bestWeapon*range;factor=lostFactor*factor;factor=movement*factor;factor=attackingFactor*factor;factor=region*factor;score*=factor;
        const auto& chosen=selected->definition();const float rangeWeight=std::fma(.1f,chosen.maximumRange-chosen.minimumRange,chosen.minimumRange)/distance;
        score*=originalAiFirePairVariation(self.handle(),terminal);score*=rangeWeight;
        if(enemyStrength<=float(call(s.harmlessThreshold)))score*=.33f;
        if(seen.flags()&8u){if(previous==seen.handle()){previousFound=true;previousScore=score;}if(score>best){best=score;candidateWeapon=slot;state.target=seen.handle();}}
    }
    float radio=1.f+call(s.radioValue,0x25u);radio*=1.f+call(s.radioValue,0x2bu);radio*=1.f-call(s.radioValue,0x26u);
    if(!(best>0)){clear(state,s,!previousFound,true);return 0;}
    if(previousFound&&1.2f*previousScore>best){state.target=previous;state.weapon=previousWeapon;}
    else {previousFound=false;candidateWeapon=state.weapon;}
    // The retail overwrite above is intentional: first evaluation may pass
    // -1 to BBPFire, which performs its own weapon selection in createPlan.
    call(s.setFiringTarget,state.target);call(s.initializeGenerator,state.target,candidateWeapon);
    if(ordered(s,behavior)&&call(s.orderList,behavior).empty())best*=call(s.orderedMemoryFactor);
    state.changed=!previousFound;state.urgency=(radio*weight)*originalAiFireDecliningCurve(2.f*best);call(s.addFireInclination,state.urgency);return state.urgency;
}
}
