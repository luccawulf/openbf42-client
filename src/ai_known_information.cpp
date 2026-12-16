// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_known_information.hpp"
#include "binary.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
AiKnownInformation::AiKnownInformation(ObjectNode& object,const AiTemplateDefinition& definition,int side,float time,
    const std::function<int()>& actualSide):object_(&object),observerSide_(side),observedSide_(0),types_(definition.informationTypes),
    observedTime_(time),degeneration_(definition.degeneration),allowedTimeDiff_(definition.allowedTimeDiff),
    basicTemperature_(definition.basicTemp),temperature_(definition.basicTemp){
    demand(bool(actualSide),"Known Information requires actual object side");
    demand(std::isfinite(time)&&std::isfinite(degeneration_)&&std::isfinite(allowedTimeDiff_),"Native guard: nonfinite Known Information constructor");
    observedSide_=actualSide();
}
void AiKnownInformation::publishPlugin(unsigned type){demand(type<6&&!(flags_&(1u<<type)),"Invalid or duplicate Known Information plugin ID");flags_|=1u<<type;}
const simd::float4x4& AiKnownInformation::transformation()const{demand(transform_.has_value(),"Known transformation has not received its original first refresh");return *transform_;}
simd::float3 AiKnownInformation::facing()const{return transformation().columns[2].xyz;}
float AiKnownInformation::security(float time)const{return securityAt(time);}
float AiKnownInformation::securityAt(double time)const{
    const float elapsed=float(time-double(observedTime_)),ratio=elapsed/degeneration_;
    return 1.f-originalAiSCurve(ratio);
}
float AiKnownInformation::security(const std::function<double()>& timer)const{
    demand(bool(timer),"Known security requires original AI timer");return securityAt(timer());
}
void AiKnownInformation::setTime(double time,const AiKnownInformationServices& p){
    demand(std::isfinite(time),"Native guard: nonfinite Known refresh time");
    // bge skips ordered equality; admitted times/intervals are finite.
    if(refreshTime_+allowedTimeDiff_<time){
        demand(p.objectSide&&p.primaryObject&&p.objectInformation&&p.addAndUpdateGrid,"Known Information requires original object/grid services");
        for(unsigned i=0;i<6;++i)if(flags_&(1u<<i))demand(bool(p.pluginUpdates[i]),"Known Information is missing its actual plugin update");
        if(flags_&8u)demand((flags_&1u)&&bool(p.physicalUnitPreliminary),"Known Unit requires actual Physical and preliminary calculation");
        const auto position=object_->worldPosition();position_={position.x,position.y,position.z};
        transform_=object_->worldTransform();observedSide_=p.objectSide();
        if(flags_&8u){p.pluginUpdates[0](time);p.physicalUnitPreliminary();}
        for(unsigned i=0;i<6;++i)if(flags_&(1u<<i))p.pluginUpdates[i](time);
        refreshTime_=float(time);
        if(p.primaryObject()){const uint32_t handle=p.objectInformation(observerSide_);p.addAndUpdateGrid(observerSide_,bool(flags_&8u),handle);}
    }
    observedTime_=float(time);
}
void AiKnownInformation::setTime(double time,float wanted,const AiKnownInformationServices& p,const std::function<double()>& timer){
    demand(std::isfinite(time)&&std::isfinite(wanted),"Native guard: nonfinite Known confidence input");
    if(wanted<0)wanted=0;if(wanted>1)wanted=1;
    if(security(timer)>=wanted)return;
    setTime(time,p);
    if(wanted==0){observedTime_=0;return;}
    const float product=wanted*degeneration_,reciprocal=1.f/product;
    refreshTime_=-1;setTime(float(time-double(reciprocal)),p);
}
}
