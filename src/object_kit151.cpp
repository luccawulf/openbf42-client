// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_kit151.hpp"
#include "ai_spawn_selection.hpp"
#include "ai_template_registry.hpp"
#include "console_reused_float.hpp"
namespace bf {
bool applyActiveKitProperty(ObjectKitPartTemplate151::ActiveProperties& part,const std::string& name,
                        const std::vector<std::string>& args,std::map<std::string,std::string>& arguments){
    using Part=ObjectKitPartTemplate151::ActiveProperties;
    const auto key="activekitpart."+name;
    if(name=="setactiveacceleration"||name=="setpassiveacceleration"){
        originalConsoleArgumentCount(args.size(),1,1);
        const auto v=originalConsoleReusedFloatComponents<3>(args.front(),name);
        (name=="setactiveacceleration"?part.activeAcceleration:part.passiveAcceleration)={v[0],v[1],v[2]};
        return true;
    }
    if(name=="settrigger"||name=="setactivater"){
        originalConsoleArgumentCount(args.size(),1,1);
        std::string token;std::istringstream(args.front())>>token;
        (name=="settrigger"?part.trigger:part.activater)=originalAiInputMap(token);
        return true;
    }
    if(name=="addtonegativemask"||name=="addtopossitivemask"){
        originalConsoleArgumentCount(args.size(),1,1);
        static const std::map<std::string,uint32_t> bits{{"HideWeapon",2},{"1",2},{"LockFreeLook",4},{"2",4},
            {"IsSwimming",8},{"Swimming",8},{"3",8},{"IsClimbing",16},{"Climbing",16},{"4",16},
            {"IsCrouching",32},{"Crouching",32},{"5",32},{"IsLying",64},{"Lying",64},{"6",64},
            {"IsJumping",128},{"Jumping",128},{"7",128}};
        std::string token;std::istringstream(args.front())>>token;
        auto& last=arguments[key];if(bits.count(token))last=token;
        if(!last.empty())(name=="addtonegativemask"?part.negativeMask:part.positiveMask)|=bits.at(last);
        return true;
    }
    static const std::map<std::string,Part::Animations Part::*> animations{
        {"setdefaultanims",&Part::standing},{"setdefaultfallbackanimoverride",&Part::standing},
        {"setinairanims",&Part::airborne},{"setinairfallbackanimoverride",&Part::airborne},
        {"setcrouchinganims",&Part::crouching},{"setcrouchingfallbackanimoverride",&Part::crouching},
        {"setlyinganims",&Part::lying},{"setlyingfallbackanimoverride",&Part::lying}};
    if(auto binding=animations.find(name);binding!=animations.end()){
        const bool pair=name.find("fallback")==std::string::npos;
        originalConsoleArgumentCount(args.size(),pair?2:1,pair?2:1);
        auto& animation=part.*binding->second;
        const auto word=[&](size_t index){return originalRetainedConsoleWord(arguments,key+std::to_string(index),args[index]);};
        if(pair){
            const auto normalize=[](std::string s){return s=="Empty"||s=="empty"?std::string{}:s;};
            animation.lower=normalize(word(0));animation.upper=normalize(word(1));
        }else animation.fallback=word(0);
        return true;
    }
    auto attribute=name;
    if(name.rfind("set",0)==0||name.rfind("get",0)==0)attribute.erase(0,3);
    if(attribute=="defaulteffecttemplate"){
        originalConsoleArgumentCount(args.size(),0,1);
        if(!args.empty())part.defaultEffect=originalRetainedConsoleWord(arguments,"activekitpart."+attribute,args.front());
        return true;
    }
    if(attribute!="activeheatincrement"&&attribute!="passiveheatincrement"&&attribute!="coolingfactor"&&
       attribute!="activeeffectpersistance"&&attribute!="damping"&&attribute!="bursttime"&&attribute!="burstfrequency")return false;
    originalConsoleArgumentCount(args.size(),0,1);if(args.empty())return true;
    // Each registered numeric property has its own static float extraction slot.
    auto& last=arguments["activekitpart."+attribute];
    std::istringstream input(args.front());float value=0;
    if(readOriginalConsoleFloat(input,value))last=args.front();
    else if(!last.empty()){std::istringstream previous(last);readOriginalConsoleFloat(previous,value);}
    if(attribute=="activeheatincrement")part.activeHeatPerTick=value/30.f;
    else if(attribute=="passiveheatincrement")part.passiveHeatPerTick=value/30.f;
    else if(attribute=="coolingfactor")part.coolingPerTick=value/30.f;
    else if(attribute=="activeeffectpersistance")part.effectPersistenceFrames=value*30.f;
    else if(attribute=="damping")part.damping=value;
    else if(attribute=="bursttime")part.burstTime=value;
    else part.burstInterval=1.f/value;
    return true;
}
bool applyOriginalKitProperty151(ObjectTemplateDeclaration& definition,const std::string& prop,
    const AiStartupCommand& command,std::map<std::string,std::string>& retained,OriginalConsoleBoolArgument& teamChange){
    const auto& args=command.args;
    auto count=[&](size_t n){
        if(args.size()!=n)throw OriginalConsoleError(args.size()<n?"Too few arguments, the min no of arguments is "+std::to_string(n)+"!":
                                                               "Too many arguments, the max no of arguments is "+std::to_string(n)+"!");
    };
    auto integer=[&](size_t i){int v;std::istringstream input(args.at(i));demand(bool(input>>v),"Unestablished Kit integer argument");return v;};
    auto word=[&](size_t i){return originalRetainedConsoleWord(retained,prop,args.at(i));};
    if(definition.kit||definition.flag){
        ObjectItemTemplate151& item=definition.kit?static_cast<ObjectItemTemplate151&>(*definition.kit):*definition.flag;
        if(prop=="team"||prop=="setteam"||prop=="getteam"){
            if(args.empty())return true;
            count(1);item.itemTeam=integer(0);
        }else if(prop=="teamchange"||prop=="setteamchange"||prop=="getteamchange"){
            if(args.empty())return true;
            count(1);item.teamChange=teamChange.extract(args.front());
        }else if(prop=="setitemtype"){count(1);item.itemType=integer(0);}
        else if(prop=="setitemindex"){count(1);item.itemIndex=integer(0);}
        else if(!definition.kit)return false;
        else if(prop=="settype"){count(1);definition.kit->type=originalAiKitType(word(0));}
        else if(prop=="setkitteam"){count(1);definition.kit->kitTeam=integer(0);}
        else if(prop=="settimetoliveafterdeath"){count(1);definition.kit->timeToLiveAfterDeath=originalConsoleReusedFloatComponents<1>(args[0],prop)[0];}
        else if(prop=="sethealthbaricon"||prop=="sethealthbarfullicon"){
            auto& kit=*definition.kit;
            count(1);(prop=="sethealthbaricon"?kit.healthBarIcon:kit.healthBarFullIcon)=word(0);
        }else if(prop=="addweaponicon"){count(1);definition.kit->weaponIcons.push_back(word(0));}
        else if(prop=="setkiticon"||prop=="setkitname"||prop=="setkitactivename"){
            auto& kit=*definition.kit;
            count(2);auto& entries=prop=="setkiticon"?kit.icons:prop=="setkitname"?kit.names:kit.activeNames;
            entries.emplace(integer(0),word(1));
        }else return false;
    }else if(definition.kitPart){
        auto& part=*definition.kitPart;
        if(definition.templateClass==0x94bc&&(prop=="overrideairmovementinhibitations"||
            prop=="setoverrideairmovementinhibitations"||prop=="getoverrideairmovementinhibitations")){
            if(args.empty())return true;
            count(1);part.overrideAirMovementInhibitations=teamChange.extract(args.front());
        }
        else if(prop=="setbonename"){count(1);part.bone=word(0);}
        else if(prop=="setcopylinkscount"){count(1);part.copyLinksCount=integer(0);}
        else if(prop=="setteamgeometry"){count(2);part.teamGeometry.emplace(integer(0),word(1));}
        else if(!part.active||!applyActiveKitProperty(*part.active,prop,args,retained))return false;
    }else return false;
    definition.propertySources[prop]=command.source;return true;
}
void originalConstructKit151(ObjectNode& object,const ObjectKitTemplate151& definition,ObjectKitItem151& item,
    const std::function<std::optional<int>(ObjectNode&)>& index,const std::function<void(const std::string&)>& report){
    item.type=definition.itemType;item.index=definition.itemIndex;item.team=definition.itemTeam;
    if(!object.firstChild&&report)report("No objects in Kit!");
    const bool defaultPriority=definition.priority.empty();
    if(defaultPriority)definition.priority.reserve(8);
    for(auto* child=object.firstChild;child;child=child->sibling){
        child->updateFlags(1);
        demand(bool(index),"Kit needs its child's item interface query");
        const auto slot=index(*child);if(!slot)continue;
        // Kit::checkIfPartExists scans other siblings in their actual graph
        // order and disables each inspected object before its interface query.
        for(auto* other=object.firstChild;other;other=other->sibling){
            if(other==child)continue;
            other->updateFlags(1);
            if(index(*other)==slot){
                if(report)report("Kit has multiple items using index "+std::to_string(*slot));
                break;
            }
        }
        if(defaultPriority)definition.priority.push_back(*slot);
    }
}
}
