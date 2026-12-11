// SPDX-License-Identifier: GPL-3.0-or-later
#include "camera_shake.hpp"
#include "animation_script_syntax.hpp"
#include "vehicle_model.hpp"
#include "animation_state.hpp"
#include "collision_transform.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
CameraShakeDefinition selectedState(const std::function<std::string(const std::string&)>& read,const std::string& root,const std::string& name){
    CameraShakeDefinition out;out.name=name;std::string active;std::set<std::string> stack;
    bool created=false,enabled=false,initialized=false,priorCreation=false;
    std::function<void(const std::string&,const std::vector<std::string>&)> visit;
    visit=[&](const std::string& path,const std::vector<std::string>& args){
        demand(stack.size()<32&&stack.insert(path).second,"Recursive animation script");
        std::istringstream lines(read(path));std::string line;bool block=false;size_t lineNumber=0;
        while(std::getline(lines,line)){
            ++lineNumber;
            try{
                std::istringstream tokens(line);std::vector<std::string> w;std::string word;while(tokens>>word)w.push_back(word);
                if(w.empty())continue;auto key=canonical(w[0]);
                if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}
                // Share syntax classification with the complete ASM reader,
                // which retains WrongSyntax diagnostics for the source line.
                if(block||key=="rem"||animationScriptSeparator(w)!=AnimationScriptSeparator::None)continue;
                for(auto& token:w)if(token.rfind("v_arg",0)==0){auto n=token.substr(5);demand(n.size()==1&&n[0]>='1'&&n[0]<='9',"Unsupported animation argument");size_t i=size_t(n[0]-'1');if(i<args.size())token=args[i];}
                auto count=[&](size_t n){demand(w.size()==n,"Unsupported camera shake command arguments");};
                if(animationScriptArgumentCountError(key,w.size()))continue;
                if(key=="run"||key=="include"||key=="softinclude"||key=="softrun"){
                    demand(w.size()>=2,"Missing animation script path");auto child=std::filesystem::path(path).parent_path()/w[1];if(!child.has_extension())child+=".con";
                    const auto childPath=canonical(child.lexically_normal().generic_string());
                    if(key=="softinclude"||key=="softrun")try{(void)read(childPath);}catch(const std::exception&){continue;} // BFV: an optional mod hook
                    visit(childPath,{w.begin()+2,w.end()});continue;
                }
                if(key=="animationstatemachine.init"){count(1);demand(!initialized&&!created,"Repeated animation initialization");initialized=true;priorCreation=false;active.clear();continue;}
                if(key=="animationstatemachine.createstate"||key=="animationstatemachine.setactivestate"){
                    count(2);demand(w[1].rfind("v_arg",0)!=0,"Unresolved animation state selection");active=w[1];
                    if(active!=name){if(key=="animationstatemachine.createstate")priorCreation=true;continue;}
                    if(key=="animationstatemachine.createstate"){
                        demand(!created,"Duplicate camera shake state");
                        // Original ASM IDs start at zero. Both Fire and the
                        // camera oscillator reject state zero; prove positivity
                        // from the full traversal, never a projected catalog ID.
                        demand(priorCreation,"Camera shake original state ID is not proven positive");created=true;
                    }
                    else demand(created,"Camera shake state activated before creation");continue;
                }
                // These mutate their NAMED target, not the still-active state.
                if(key=="animationstatemachine.set3panimationspeed"||key=="animationstatemachine.set1panimationspeed"||key=="animationstatemachine.setanimationspeed"){
                    count(key=="animationstatemachine.setanimationspeed"?4:3);
                    if(w[1]!=name)continue;
                    throw std::runtime_error("Named clip speed mutation of camera shake state");
                }
                bool touches=active==name;
                if(key.find("copystate")!=std::string::npos||key.find("animationspeed")!=std::string::npos)
                    for(size_t i=1;i<w.size();++i)touches|=w[i]==name;
                if(!touches){demand(key.rfind("animationstatemachine.",0)==0,"Unsupported animation script control flow");continue;}
                demand(created,"Camera shake mutation before creation");
                if(key.rfind("animationstatemachine.setcamerashake",0)!=0)throw std::runtime_error("Camera shake state has unsupported animation dependencies: "+w[0]);
                demand(w.size()>=3&&w[1]=="0","Only timed single-stage camera shake is recovered");
                auto axis=[&](CameraShakeAxis& a){count(4);a={animationCameraShakeValue(w[2]),animationCameraShakeValue(w[3])};enabled=true;};
                if(key=="animationstatemachine.setcamerashakepitch")axis(out.pitch);
                else if(key=="animationstatemachine.setcamerashakeyaw")axis(out.yaw);
                else if(key=="animationstatemachine.setcamerashakeroll")axis(out.roll);
                else if(key=="animationstatemachine.setcamerashakeupdown")axis(out.upDown);
                else if(key=="animationstatemachine.setcamerashakeleftright")axis(out.leftRight);
                else if(key=="animationstatemachine.setcamerashakeinout")axis(out.inOut);
                else if(key=="animationstatemachine.setcamerashaketimetoshake"){count(3);out.duration=animationCameraShakeValue(w[2]);}
                else if(key=="animationstatemachine.setcamerashakefadein"){count(3);out.fadeIn=animationCameraShakeValue(w[2]);enabled=true;}
                else if(key=="animationstatemachine.setcamerashakefadeout"){count(3);out.fadeOut=animationCameraShakeValue(w[2]);enabled=true;}
                else if(key=="animationstatemachine.setcamerashakeminfactor"){count(3);out.minFactor=animationCameraShakeValue(w[2]);enabled=true;}
                else throw std::runtime_error("Unsupported camera shake property: "+w[0]);
            }catch(const std::exception& error){throw std::runtime_error(path+":"+std::to_string(lineNumber)+": "+error.what());}
        }
        demand(!block,"Unclosed animation comment");stack.erase(path);
    };
    visit(canonical(root),{});demand(created,"Missing camera shake state");demand(enabled&&out.duration>0,"Camera shake requires an enabled timed stage");out.enabled=enabled;return out;
}
float oscillation(float time,const CameraShakeAxis& axis,float strength){
    float phase=time*axis.frequency;
    float wave=float(std::sin(double(phase)));
    float amplitude=strength*axis.amplitude;
    return amplitude*wave;
}
}
const CameraShakeDefinition* CameraShakeDefinitions::find(const std::string& name) const{auto i=states.find(name);return i==states.end()?nullptr:&i->second;}
CameraShakeDefinitions CameraShakeDefinitions::load(const std::function<std::string(const std::string&)>& read,const std::string& root,const std::vector<std::string>& names){
    CameraShakeDefinitions out;std::set<std::string> unique(names.begin(),names.end());
    for(const auto& name:unique)try{auto d=selectedState(read,root,name);out.states.emplace(name,std::move(d));}
        catch(const std::exception& e){out.issues.push_back(name+": "+e.what());}
    return out;
}
CameraShakeDefinitions CameraShakeDefinitions::load(Vfs& v,const std::vector<std::string>& names){
    std::set<std::string> absent;
    auto out=load([&](const std::string& path){
        if(path!="animations/animationstates.con"&&!v.contains(path)){absent.insert(path);return std::string{};}
        return v.text(path);
    },"animations/animationstates.con",names);
    out.absentModHooks.assign(absent.begin(),absent.end());return out;
}
CameraShakeDefinitions CameraShakeDefinitions::forVehicles(Vfs& v,const VehicleModels& models){
    std::vector<std::string> names;
    auto requireModel=[&](const VehicleModel& vehicle){for(const auto& node:vehicle.nodes){auto i=node.properties.find("setfirecamerashakeanimationstate");if(i!=node.properties.end())names.push_back(i->second);}};
    for(const auto& vehicle:models.vehicles)requireModel(vehicle);
    for(const auto& [name,vehicle]:models.spawnTemplates){(void)name;requireModel(vehicle);}
    for(const auto& [name,vehicle]:models.weaponTargets){(void)name;requireModel(vehicle);}
    return load(v,names);
}
CameraShakeStage CameraShakeStage::fromProperties(const std::map<std::string,std::vector<float>>& properties){
    CameraShakeStage out;
    for(const auto& [key,values]:properties){
        for(float value:values)demand(std::isfinite(value),"Nonfinite authored camera shake");
        CameraShakeAxis* axis=nullptr;float* scalar=nullptr;
        if(key=="pitch")axis=&out.pitch;else if(key=="yaw")axis=&out.yaw;else if(key=="roll")axis=&out.roll;
        else if(key=="updown")axis=&out.upDown;else if(key=="leftright")axis=&out.leftRight;else if(key=="inout")axis=&out.inOut;
        else if(key=="fadein")scalar=&out.fadeIn;else if(key=="fadeout")scalar=&out.fadeOut;
        else if(key=="minfactor")scalar=&out.minFactor;else if(key=="timetoshake")scalar=&out.duration;
        demand(axis||scalar,"Unknown authored camera shake property");
        demand(values.size()==(axis?2u:1u),"Invalid authored camera shake arguments");
        if(axis)*axis={values[0],values[1]};else *scalar=values[0];
        // setTimeToShake alone does not set the original enabled byte.
        if(key!="timetoshake")out.enabled=true;
    }
    return out;
}
void CameraShakeClock::select(bool changed){
    timeLeft=-20;if(!changed)return;
    factor=0;fadingIn=true;stage=0; // A changed ASM state preserves elapsed time.
}
void CameraShakeClock::reset(){time=0;timeLeft=-1;factor=0;fadingIn=true;stage=0;}
CameraShakeClock::Result CameraShakeClock::advance(const CameraShakeStage& d,float dt,float scale,simd::float4x4& result){
    demand(std::isfinite(dt)&&dt>=0&&std::isfinite(scale),"Invalid camera shake clock/scale");
    result=matrix_identity_float4x4;
    if(stage<0)return Result::Disabled;
    if(!d.enabled){time=0;timeLeft=-20;stage=-1;return Result::Disabled;}
    if(d.duration>0&&timeLeft<-10)timeLeft=d.duration;
    time+=dt;timeLeft-=dt;if(d.duration>0&&timeLeft<=0)return Result::Expired;
    if(!fadingIn){if(d.fadeOut>0){factor=std::fma(-d.fadeOut,dt,factor);if(factor<.001f){factor=0;++stage;fadingIn=true;}}}
    else if(d.fadeIn<=0){factor=1;fadingIn=false;}
    else {factor=std::fma(d.fadeIn,dt,factor);if(factor>=1){factor=1;fadingIn=false;}}
    if(factor<d.minFactor)factor=d.minFactor;float strength=scale*factor;
    auto rotate=[&](const CameraShakeAxis& axis,unsigned which){
        if(axis.amplitude==0)return;
        float angle=0.01745329238474369f*oscillation(time,axis,strength);
        angle=std::clamp(angle,-1000.f,1000.f);
        float s=float(std::sin(double(angle))),c=float(std::cos(double(angle)));
        auto matrix=matrix_identity_float4x4;
        if(which==0){matrix.columns[1].y=c;matrix.columns[1].z=s;matrix.columns[2].y=-s;matrix.columns[2].z=c;}
        else if(which==1){matrix.columns[0].x=c;matrix.columns[0].z=-s;matrix.columns[2].x=s;matrix.columns[2].z=c;}
        else {matrix.columns[0].x=c;matrix.columns[0].y=-s;matrix.columns[1].x=s;matrix.columns[1].y=c;}
        result=originalMatrixMultiply(result,matrix);
    };
    rotate(d.pitch,0);rotate(d.yaw,1);rotate(d.roll,2);
    if(d.leftRight.amplitude!=0)result.columns[3].x+=oscillation(time,d.leftRight,strength);
    if(d.upDown.amplitude!=0)result.columns[3].y+=oscillation(time,d.upDown,strength);
    if(d.inOut.amplitude!=0)result.columns[3].z+=oscillation(time,d.inOut,strength);
    return Result::Applied;
}
void CameraShakeInstance::trigger(const CameraShakeDefinition& definition){
    demand(!definition.name.empty()&&std::isfinite(definition.duration)&&definition.duration>0,"Invalid timed camera shake definition");
    bool changed=!current||current->name!=definition.name;clock.select(changed);
    if(changed){current=definition;current->enabled=true;}
}
void CameraShakeInstance::reset(){current.reset();clock.reset();}
simd::float4x4 CameraShakeInstance::advance(float dt,float scale){
    demand(std::isfinite(dt)&&dt>=0&&std::isfinite(scale),"Invalid camera shake clock/scale");
    simd::float4x4 result=matrix_identity_float4x4;if(!current)return result;
    auto status=clock.advance(clock.stage==0?*current:CameraShakeStage{},dt,scale,result);
    if(status!=CameraShakeClock::Result::Applied)reset();
    return result;
}
simd::float4x4 soldierCameraShake(AnimationInstance* lower,CameraShakeInstance& explicitShake,
    AnimationInstance* upper,bool parented,float seconds,float lowerScale){
    if(parented)return explicitShake.advance(seconds);
    simd::float4x4 result=matrix_identity_float4x4;
    bool hasLower=lower&&lower->cameraShakeTransform(result,seconds,lowerScale);
    auto recoil=explicitShake.advance(seconds);
    if(!hasLower)result=recoil;
    else if(explicitShake.active())result=originalMatrixMultiply(result,recoil);
    simd::float4x4 upperShake;
    if(upper&&upper->cameraShakeTransform(upperShake,seconds,1))result=originalMatrixMultiply(result,upperShake);
    return result;
}
}
