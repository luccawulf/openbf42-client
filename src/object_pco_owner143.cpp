// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_pco_owner143.hpp"
#include "station_weapon_collection.hpp"
#include "object_template_registry.hpp"
#include "original_console_float.hpp"
#include "console_reused_float.hpp"
#include "console_vector.hpp"
#include "console_arguments.hpp"
#include "vehicle_console_enums.hpp"
#include <algorithm>
#include <deque>
#include <sstream>
#include <cmath>
namespace bf {
AiStartupCommandResult applyOriginalSeatTemplate150(ObjectTemplateDeclaration* d,const AiStartupCommand& c,
                                                  std::map<std::string,std::string>& strings){
    auto name=canonical(c.name);
    if(name.rfind("objecttemplate.",0)!=0)return {AiStartupCommandStatus::Unsupported,{}};
    name.erase(0,15);
    if(name.rfind("set",0)==0||name.rfind("get",0)==0)name.erase(0,3);
    struct AngleProperty {const char* name;float ObjectSeatTemplate150::*member;};
    static constexpr AngleProperty angles[]={
        {"leftanglemultiplier",&ObjectSeatTemplate150::leftAngleMultiplier},
        {"rightanglemultiplier",&ObjectSeatTemplate150::rightAngleMultiplier},
        {"headmaxanglemultiplier",&ObjectSeatTemplate150::headMaxAngleMultiplier},
        {"upanglemultiplier",&ObjectSeatTemplate150::upAngleMultiplier},
        {"downanglemultiplier",&ObjectSeatTemplate150::downAngleMultiplier}
    };
    const auto angle=std::find_if(std::begin(angles),std::end(angles),[&](const auto& p){return name==p.name;});
    if(angle==std::end(angles)&&name!="seatflags"&&name!="seatanimationlowerbody"&&name!="seatanimationupperbody")
        return {AiStartupCommandStatus::Unsupported,{}};
    if(!d||!d->seat)throw OriginalConsoleError("Method is not active!");
    if(c.args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
    if(c.args.empty())return {AiStartupCommandStatus::Applied,{}};
    const auto& argument=c.args.front();auto& seat=*d->seat;
    if(angle!=std::end(angles)){
        std::istringstream input(argument);float value;
        demand(readOriginalConsoleFloat(input,value)&&std::isfinite(value),"Seat angle multiplier requires a defined finite float");
        seat.*angle->member=value;
    }else if(name=="seatflags"){
        std::istringstream input(argument);int32_t flags;
        demand(bool(input>>flags),"Seat flags require a defined signed integer");seat.flags|=static_cast<uint32_t>(flags);
    }else (name=="seatanimationlowerbody"?seat.lowerAnimation:seat.upperAnimation)=originalRetainedConsoleWord(strings,name,argument);
    d->propertySources[name]=c.source;return {AiStartupCommandStatus::Applied,{}};
}
AiStartupCommandResult applyOriginalPcoTemplate143(ObjectTemplateDeclaration& d,const AiStartupCommand& c,
                                                 std::map<std::string,std::string>& strings,std::map<std::string,OriginalConsoleBoolArgument>& bools,int& cameraShakeArgument){
    auto name=canonical(c.name);if(name.rfind("objecttemplate.",0))return {AiStartupCommandStatus::Unsupported,{}};
    name.erase(0,15);
    auto attribute=name;
    if(attribute.rfind("set",0)==0||attribute.rfind("get",0)==0)attribute.erase(0,3);
    if(attribute=="vehiclecamerashake"){
        if(!d.pco)throw OriginalConsoleError("Method is not active!");
        if(c.args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
        if(!c.args.empty()){
            static constexpr const char* names[]={"cstnoshake","cstexplosion","cstmachinegun","csthitshake","cstdieshake"};
            std::string word;std::istringstream input(c.args.front());input>>word;
            const auto found=std::find(std::begin(names),std::end(names),canonical(word));
            if(found!=std::end(names))cameraShakeArgument=int(found-std::begin(names))-1;
            d.pco->vehicleCameraShake=cameraShakeArgument;
            d.propertySources[attribute]=c.source;
        }
        return {AiStartupCommandStatus::Applied,{}};
    }
    if(!d.pco)return {AiStartupCommandStatus::Unsupported,{}};
    struct EnumSetter {
        const char* name;
        int ObjectPcoTemplate143::*field;
        int (*decode)(const std::string&);
    };
    static constexpr EnumSetter enums[]={
        {"setsecondaryammobar",&ObjectPcoTemplate143::secondaryAmmoBar,originalAmmoBarValue},
        {"setprimaryammobar",&ObjectPcoTemplate143::primaryAmmoBar,originalAmmoBarValue},
        {"setcrosshairtype",&ObjectPcoTemplate143::crosshairType,originalCrosshairTypeValue},
        {"setvehiclecategory",&ObjectPcoTemplate143::vehicleCategory,originalVehicleCategoryValue},
        {"setvehicletype",&ObjectPcoTemplate143::vehicleType,originalVehicleTypeValue},
        {"settooltiptype",&ObjectPcoTemplate143::toolTipType,originalToolTipTypeValue}
    };
    const auto count=[&](size_t min,size_t max){
        if(c.args.size()<min)throw OriginalConsoleError("Too few arguments, the min no of arguments is "+std::to_string(min)+"!");
        if(c.args.size()>max)throw OriginalConsoleError("Too many arguments, the max no of arguments is "+std::to_string(max)+"!");
    };
    for(const auto& command:enums)if(name==command.name){
        count(1,1);
        (*d.pco).*command.field=command.decode(c.args.front());
        d.propertySources[name]=c.source;return {AiStartupCommandStatus::Applied,{}};
    }
    if(name=="addpcoposid"){
        count(1,1);
        int32_t position;std::istringstream input(c.args.front());
        demand(bool(input>>position),"PCO seat selection requires a signed position ID");
        d.pco->allowedPositionIds.push_back(position);
        d.propertySources[name]=c.source;return {AiStartupCommandStatus::Applied,{}};
    }
    if(name=="submarinedata"){
        count(7,7);
        std::array<float,7> settings;
        for(size_t i=0;i<settings.size();++i)
            settings[i]=originalConsoleReusedFloatComponents<1>(c.args[i],name)[0];
        d.pco->submarineData=settings;d.pco->maximumDepth=settings[5];
        d.propertySources[name]=c.source;return {AiStartupCommandStatus::Applied,{}};
    }
    if(name=="setsoldierexitlocation"){
        count(2,2);
        const auto position=originalConsoleVector3(c.args[0]);
        const auto rotation=originalConsoleVector3(c.args[1]);
        d.pco->exitPosition=position;d.pco->exitRotation=rotation;
        d.propertySources[name]=c.source;return {AiStartupCommandStatus::Applied,{}};
    }
    using Pco=ObjectPcoTemplate143;
    static const std::map<std::string,float Pco::*> scalars={
        {"forwardmod",&Pco::forwardMod},{"cameradelaytime",&Pco::cameraDelayTime},{"cameradelaydistance",&Pco::cameraDelayDistance},
        {"vehiclefov",&Pco::vehicleFov},{"dirbarxscale",&Pco::dirBarXScale},{"dirbaryscaleabove",&Pco::dirBarYScaleAbove},
        {"dirbaryscalebelow",&Pco::dirBarYScaleBelow},{"dirbarrotate",&Pco::dirBarRotate},
        {"dirbaryscalemin",&Pco::dirBarYScaleMin},{"dirbaryscalemax",&Pco::dirBarYScaleMax},
        {"submarinehuddepthmodifier",&Pco::submarineHudDepthModifier},{"submarinehuddirmodifier",&Pco::submarineHudDirModifier}
    };
    static const std::map<std::string,bool Pco::*> switches={
        {"destroyonexit",&Pco::destroyOnExit},
        {"artpos",&Pco::artilleryPosition},{"subpos",&Pco::submarinePosition},{"sonarpos",&Pco::sonarPosition},
        {"hasrestrictedexit",&Pco::hasRestrictedExit},{"dontclearteamonexit",&Pco::dontClearTeamOnExit},
        {"hasturreticon",&Pco::hasTurretIcon}
    };
    static const std::map<std::string,std::string Pco::*> pictures={
        {"crosshairicon",&Pco::crosshairIcon},{"primaryammoicon",&Pco::primaryAmmoIcon},{"secondaryammoicon",&Pco::secondaryAmmoIcon},{"minimapicon",&Pco::minimapIcon}
    };
    const auto scalar=scalars.find(attribute);const auto flag=switches.find(attribute);const auto picture=pictures.find(attribute);
    if(scalar!=scalars.end()||flag!=switches.end()||picture!=pictures.end()||attribute=="numberofweaponicons"||
       attribute=="minimapiconsize"||attribute=="nametagoffset"||attribute=="disablespawnpointsonenter"){
        count(0,1);
        if(c.args.empty())return {AiStartupCommandStatus::Applied,{}};
        const auto& argument=c.args.front();
        if(scalar!=scalars.end())(*d.pco).*(scalar->second)=originalConsoleReusedFloatComponents<1>(argument,attribute)[0];
        else if(flag!=switches.end())(*d.pco).*(flag->second)=bools[attribute].extract(argument);
        else if(picture!=pictures.end())(*d.pco).*(picture->second)=originalRetainedConsoleWord(strings,"pco."+attribute,argument);
        else if(attribute=="nametagoffset"){
            const auto v=originalConsoleReusedFloatComponents<3>(argument,attribute);
            d.pco->nameTagOffset={v[0],v[1],v[2]};
        }else if(attribute=="disablespawnpointsonenter"){
            d.pco->disableSpawnPointsOnEnter=originalConsoleReusedFloatComponents<1>(argument,attribute)[0]!=0;
        }else{
            int value;std::istringstream input(argument);demand(bool(input>>value),"Invalid PCO HUD integer");
            (attribute=="minimapiconsize"?d.pco->minimapIconSize:d.pco->weaponIcons)=value;
        }
        d.propertySources[attribute]=c.source;return {AiStartupCommandStatus::Applied,{}};
    }
    if(attribute=="guiindex"||attribute=="vehicleicon"||attribute=="vehicleiconpos"||attribute=="exitspeedmod"){
        count(0,1);
        if(c.args.empty())return {AiStartupCommandStatus::Applied,{}};
        const auto& argument=c.args.front();
        if(attribute=="guiindex"){
            std::istringstream input(argument);int value;
            demand(bool(input>>value),"PCO GUI index requires a defined integer");d.pco->guiIndex=value;
        }else if(attribute=="vehicleicon")d.pco->vehicleIcon=originalRetainedConsoleWord(strings,attribute,argument);
        else if(attribute=="vehicleiconpos"){
            const auto pos=originalConsoleReusedFloatComponents<2>(argument,"VehicleIconPos");
            d.pco->vehicleIconPosition={pos[0],pos[1]};
        }else{
            std::istringstream input(argument);float value;
            demand(readOriginalConsoleFloat(input,value)&&std::isfinite(value),"PCO exit speed modifier requires a defined finite float");
            d.pco->exitSpeedMod=value;
        }
        d.propertySources[attribute]=c.source;return {AiStartupCommandStatus::Applied,{}};
    }
    if(attribute=="altsoldierexitposition"){
        count(0,1);
        if(!c.args.empty()){
            const auto offset=originalConsoleReusedFloatComponents<3>(c.args.front(),"altSoldierExitPosition");
            d.pco->alternateExitPosition={offset[0],offset[1],offset[2]};
            d.propertySources[attribute]=c.source;
        }
        return {AiStartupCommandStatus::Applied,{}};
    }
    if(name.rfind("set",0)==0)name.erase(0,3);
    if(name!="pcoid"&&name!="pcoflags")return {AiStartupCommandStatus::Unsupported,{}};
    try{
        demand(c.args.size()==1,"PCO property requires its authored argument");
        std::istringstream input(c.args[0]);int32_t value;demand(bool(input>>value),"PCO property requires a defined signed integer");
        if(name=="pcoid")d.pco->id=value;else d.pco->flags|=uint32_t(value); // Original setter accumulates flags.
        d.propertySources[name]=c.source;return {AiStartupCommandStatus::Applied,{}};
    }catch(const std::exception& e){return {AiStartupCommandStatus::Rejected,e.what()};}
}
ObjectPcoConstruction143 originalConstructPco143(ObjectNode& object,const ObjectPcoTemplate143& definition){
    ObjectPcoConstruction143 state;state.id=definition.id;
    if(definition.maximumDepth>0)state.field198=1.f; // Otherwise original leaves it unwritten.
    object.updateFlags(0x1000);object.updateFlags(0x4000);
    state.alternateExitPosition=definition.alternateExitPosition;return state;
}
ObjectNode* ObjectPcoConstruction143::selectedCamera()const{
    if(cameras.size()==1)return cameras.front();
    if(cameraIndex<0||size_t(cameraIndex)>=cameras.size())return nullptr;
    return *std::next(cameras.begin(),cameraIndex);
}
void originalInitializePco143(ObjectNode& object,const ObjectIdentityEntry& identity,ObjectPcoConstruction143& state,const ObjectPcoServices143& s){
    demand(s.manager&&s.traversal&&s.pco&&s.definition,"PCO init requires actual shared manager and graph interfaces");
    // Class admission is explicit before traversals. No unknown camera, weapon,
    // input or spawn component is treated as an empty query result.
    const auto visit=[&](ObjectNode& root,const auto& action,bool skipNestedPcos=false){
        std::deque<ObjectNode*> queue{&root};size_t count=0;
        while(!queue.empty()){
            auto* node=queue.front();queue.pop_front();demand(++count<65536,"Native guard: cyclic PCO initialization graph");
            const auto d=s.definition(*node);demand(bool(d),"PCO child lacks its actual template");
            const bool admitted=d->spawner||d->spawnPoint||d->sonar||d->supplyDepot||d->landingGear||d->spring||d->firearms||d->templateClass==0x947d||d->templateClass==0x9477||d->templateClass==0xc4c6||d->templateClass==0x94a7||d->templateClass==0xc4c2||d->templateClass==0x947e||d->templateClass==0x9471||d->templateClass==0x9474||d->templateClass==0x9475||d->templateClass==0x9495||d->templateClass==0x949c||d->templateClass==0x9472||d->templateClass==0x9476||d->templateClass==0x9478||d->templateClass==0x9483;
            if(!admitted)throw std::runtime_error("PCO initialization requires the "+d->type+" child "+d->name+" component owner");
            if(skipNestedPcos&&node!=&root&&s.pco(*node))continue;
            action(*node);
            for(auto* child=node->child(*s.traversal);child;child=child->sibling)queue.push_back(child);
        }
    };
    if(!object.parent){
        std::map<int32_t,ObjectPcoConstruction143*> assigned;std::vector<ObjectPcoConstruction143*> pending;
        visit(object,[&](ObjectNode& node){if(auto* pco=s.pco(node)){if(pco->id==-1)pending.push_back(pco);else assigned.emplace(pco->id,pco);}});
        int64_t next=0;for(auto* pco:pending){while(assigned.count(int32_t(next))){++next;demand(next<=INT32_MAX,"Native guard: exhausted PCO IDs");}
            pco->id=int32_t(next);assigned.emplace(pco->id,pco);++next;}
        // postInitCameras iterates positions by assigned ID. findCameras
        // traverses nested positions as well, filtering each Camera by its
        // effective owner and retaining breadth-first order for equal IDs.
        std::map<int32_t,ObjectNode*> stations;
        visit(object,[&](ObjectNode& n){if(auto* pco=s.pco(n))stations.emplace(pco->id,&n);});
        for(const auto& entry:stations){
            const auto id=entry.first;auto* station=entry.second;
            auto& cameras=s.pco(*station)->cameras;
            visit(*station,[&](ObjectNode& n){
                if(n.templateClass!=0x9472)return;
                auto* camera=s.camera?s.camera(n):nullptr;
                demand(camera,"PCO camera list requires the constructed Camera");
                if(camera->pcoId==-1){
                    auto* ancestor=n.parent;while(ancestor&&!s.pco(*ancestor))ancestor=ancestor->parent;
                    camera->pcoId=ancestor?s.pco(*ancestor)->id:0;
                }
                if(camera->pcoId!=id)return;
                auto insert=std::find_if(cameras.begin(),cameras.end(),[&](auto* existing){return camera->definition->cameraId<s.camera(*existing)->definition->cameraId;});
                cameras.insert(insert,&n);
            });
        }
        visit(object,[&](ObjectNode& node){if(auto* pco=s.pco(node))state.pcos.emplace(pco->id,&node);});
        visit(object,[&](ObjectNode& n){if(n.templateClass==0x949d)state.spawnPoints.push_back(&n);});
    }
    state.weapons.clear();
    originalCollectStationWeapons(object,*s.traversal,[&](ObjectNode& child){
        if(child.templateClass==0x9494||child.templateClass==0x9497||child.templateClass==0x9499)
            return StationWeaponBranch::Weapon;
        return s.pco(child)?StationWeaponBranch::OtherStation:StationWeaponBranch::Children;
    },[&](ObjectNode& weapon){state.weapons.push_back(&weapon);});
    visit(object,[&](ObjectNode& n){
        switch(n.templateClass){
        case 0x9472:case 0x9483:case 0x9476:case 0x9478:case 0x947d:state.inputObjects.push_back(&n);break;
        default:break;
        }
    },true);
    for(auto* input:state.inputObjects){
        demand(bool(s.objectId),"PCO player input needs the child's registered object ID");
        state.inputObjectIds.insert(s.objectId(*input));
    }
    s.manager->add(identity);
}
}
