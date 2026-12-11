// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_template_registry.hpp"
#include "object_landing_gear153.hpp"
#include "collision_geometry.hpp"
#include "lens_flare.hpp"
#include "object_animated_template150.hpp"
#include "soldier_skeleton_collision.hpp"
#include "object_soldier151.hpp"
#include "object_kit151.hpp"
#include "object_firearms151.hpp"
#include "object_template_constructors140.hpp"
#include "object_template_classes132.hpp"
#include "objective161.hpp"
#include "object_spawn_point153.hpp"
#include "object_particle_template140.hpp"
#include "object_projectile_template143.hpp"
#include "object_spawner.hpp"
#include "supply_depot_definition.hpp"
#include "conquest.hpp"
#include "vehicle_sonar.hpp"
#include "object_rotational149.hpp"
#include "object_pco_owner143.hpp"
#include "vehicle_entry_radius.hpp"
#include "object_floater_template149.hpp"
#include "object_spring151.hpp"
#include "object_engine149.hpp"
#include "original_console_float.hpp"
#include "original_object_template_methods160.hpp"
#include "console_reused_float.hpp"
#include "console_arguments.hpp"
#include "console_vector.hpp"
#include "template_child_transform.hpp"
#include "scene.hpp"
#include "ambient_audio.hpp"
#include "object_construction_tail.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
namespace bf {namespace {
std::string key(std::string value){for(char& c:value)if(c>='A'&&c<='Z')c+=32;return value;}
int integer(const std::string& value){int result=0;std::istringstream in(value);demand(bool(in>>result),"Native admission requires a defined integer argument");return result;}
uint32_t unsignedInteger(const std::string& value){uint32_t result=0;std::istringstream in(value);demand(bool(in>>result),"Native admission requires a defined unsigned integer argument");return result;}
float number(const std::string& value){float result=0;std::istringstream in(value);demand(readOriginalConsoleFloat(in,result)&&std::isfinite(result),"Native admission requires a defined finite float argument");return result;}
bool boolean(const std::string& value){const int result=integer(value);demand(result==0||result==1,"Native admission currently supports original bool arguments0/1");return result!=0;}
uint32_t admittedClass(const std::string& value){
    const auto supplied=key(value);
    if(const auto* exact=originalObjectTemplateClass132(supplied))return exact->classId;
    uint32_t match=0;
    for(const auto& entry:originalObjectTemplateClasses132){
        if(key(entry.name).compare(0,supplied.size(),supplied)!=0)continue;
        if(!match||entry.classId<match)match=entry.classId;
    }
    return match;
}
bool simple(const ObjectTemplateDeclaration& value){if(originalTemplateHasBundleBase(value.templateClass)||value.templateClass==0x947e||value.objective)return true;
    const auto* ctor=originalTemplateConstructor140(value.templateClass);return ctor&&ctor->baseClassId==0x947e;}

}
ObjectTemplateDeclaration::ObjectTemplateDeclaration():sound(std::make_shared<ObjectConstructionSoundTemplate>()){}
uint32_t ObjectTemplateDeclaration::id()const{
    demand(assignedId.has_value(),"ObjectTemplate ID requires its actual manager publication");return *assignedId;
}
std::shared_ptr<const ObjectTemplateDeclaration> ObjectTemplateRegistry::find(uint32_t id)const{
    const auto i=ids_.find(id);return i==ids_.end()?nullptr:i->second;
}
ObjectTemplateFlags originalObjectTemplateFlagBinding(std::shared_ptr<const ObjectTemplateDeclaration> value){
    demand(bool(value),"Template flags require an actual retained declaration");return {[value]{return value->baseFlags;},[value](uint32_t set,uint32_t clear){value->baseFlags=(value->baseFlags|set)&~clear;}};
}
std::shared_ptr<const ObjectTemplateDeclaration> ObjectTemplateRegistry::find(const std::string& name)const{const auto i=objects_.find(key(name));return i==objects_.end()?nullptr:i->second;}
std::shared_ptr<const ObjectTemplateDeclaration> ObjectTemplateRegistry::active()const{demand(!unadmittedSelection_,"Native guard: ObjectTemplate selection crossed an unsupported class");return active_;}
void ObjectTemplateRegistry::select(std::shared_ptr<const ObjectTemplateDeclaration> value){
    if(value){const auto found=objects_.find(key(value->name));demand(found!=objects_.end()&&found->second==value,"Foreign template activation");active_=found->second;}
    else active_.reset();
    unadmittedSelection_=false;
}
std::vector<std::shared_ptr<const ObjectTemplateDeclaration>> ObjectTemplateRegistry::declarations()const{return {ordered_.begin(),ordered_.end()};}
std::shared_ptr<const LodSelectorDeclaration> ObjectTemplateRegistry::findLodSelector(const std::string& name)const{
    const auto i=selectors_.find(key(name));if(i!=selectors_.end())return i->second;
    demand(false,"Native guard: missing LodSelector lookup requires the original class registry and lazy factory");return {};
}
std::shared_ptr<const LodSelectorDeclaration> ObjectTemplateRegistry::activeLodSelector()const{demand(!unadmittedSelector_,"Native guard: LodSelector selection crossed an unsupported class/lookup");return activeSelector_;}
std::shared_ptr<const ObjectTemplateDeclaration> ObjectTemplateRegistry::createTemplate(
    const std::string& type,const std::string& name,AiStartupSource source){
    const auto cid=admittedClass(type);
    if(!cid){unadmittedSelection_=true;demand(false,"Unsupported original template class or class abbreviation");}
    unadmittedSelection_=false;
    if(objects_.count(key(name))){active_.reset();return {};}
    auto value=std::make_shared<ObjectTemplateDeclaration>();value->name=name;value->type=type;value->source=std::move(source);value->templateClass=cid;
    value->simplePhysicsFlags=0x10;
    if(cid==0x9474||cid==0x9475||cid==0x947b||cid==0x94a0)value->baseFlags|=0x40;
    if(const auto* ctor=originalTemplateConstructor140(cid))initializeOriginalTemplateDeclaration140(*value,*ctor);
    if(cid==0x94a2)value->flagBase=std::make_shared<FlagBaseTemplate>();
    if(cid==0x949a||cid==0x9492)value->itemFlag=std::make_shared<ItemFlagTemplate>();
    if(cid==0x94a0)value->spriteParameters=std::make_shared<ObjectParticleParameters>();
    if(cid==0x947b)value->particle=std::make_shared<ObjectParticleTemplate140>();
    for(auto* kind=originalTemplateConstructor140(cid);kind;kind=originalTemplateConstructor140(kind->baseClassId)){
        if(kind->classId==0x949c){value->animated=std::make_shared<ObjectAnimatedTemplate150>();break;}
    }
    if(cid==0x9494||cid==0x9497){
        value->firearms=std::make_shared<ObjectFireArmsTemplate151>();auto& f=*value->firearms;
        f.fire.name=canonical(name);f.fire.authoredName=name;f.hand.name=f.fire.name;
        f.hand.source=f.fire.source=value->source.file;f.fire.handheld=cid==0x9497;
        if(f.fire.handheld)f.fire.delayToUse=0.5f;
    }
    if(cid==0x9479){value->lensFlare=std::make_shared<LensFlareDefinition>();value->lensFlare->name=name;}
    if(cid==0x9493)value->soldierSkeleton=std::make_shared<ObjectSoldierSkeleton150>();
    if(cid==0x9496)value->kit=std::make_shared<ObjectKitTemplate151>();
    if(cid==0x94a3||cid==0x94bc)value->kitPart=std::make_shared<ObjectKitPartTemplate151>();
    if(cid==0x94bc)value->kitPart->active=std::make_shared<ObjectKitPartTemplate151::ActiveProperties>();
    if(cid==0x9472)value->stationCamera=std::make_shared<ObjectStationCameraTemplate150>();
    if(cid==0xc4c2)value->pco=std::make_shared<ObjectPcoTemplate143>();
    if(cid==0x9495)value->projectile=std::make_shared<ObjectProjectileTemplate143>();
    if(cid==0x94a1)value->spawner=std::make_shared<ObjectSpawnerDefinition>();
    if(isObjectiveTemplate161(cid))value->objective=std::make_shared<ObjectiveTemplate161>();
    if(cid==0xc4c9)value->sonar=std::make_shared<VehicleSonar>();
    if(cid==0x94a4)value->supplyDepot=std::make_shared<SupplyDepotDefinition>();
    if(cid==0x94a5){
        value->controlPoint=std::make_shared<ConquestControlPointDefinition>();
        value->controlPoint->name=name;
        value->controlPoint->source=value->source.file;
    }
    if(cid==0x94af)value->obstacleDamage=5.f;
    if(cid==0x94b3)value->area=std::make_shared<AreaSoundDefinition>();
    if(cid==0x9481)value->spring=std::make_shared<ObjectSpringTemplate151>();
    if(cid==0x9478)value->floater=std::make_shared<ObjectFloaterTemplate149>();
    if(cid==0x9476)value->engine=std::make_shared<ObjectEngineTemplate149>();
    if(cid==0x9477)value->entryRadius=originalEntryRadiusDefault;
    if(cid==0xc4c6)value->seat=std::make_shared<ObjectSeatTemplate150>();
    const auto* derived=originalTemplateConstructor140(cid);
    if(cid==0x947d||cid==0x9472||(derived&&derived->baseClassId==0x947d))
        value->rotational=std::make_shared<ObjectRotationalTemplate149>();
    if(cid==0x9483)value->wing=std::make_shared<PassiveVehicleWing>();
    if(cid==0x94ae)value->landingGear=std::make_shared<LandingGearThresholds153>();
    if(cid==0x949d)value->spawnPoint=std::make_shared<ObjectSpawnPointTemplate153>();
    if(cid==0x9474)value->effect=std::make_shared<ObjectEffectTemplate141>();
    if(cid==0x9475)value->emitter=std::make_shared<ObjectEmitterTemplate141>();
    value->assignedId=nextId_++; // Original writes ID before increment/map publication.
    ids_.emplace(value->id(),value);objects_.emplace(key(value->name),value);ordered_.push_back(value);active_=std::move(value);
    return active_;
}
AiStartupCommandResult ObjectTemplateRegistry::dispatch(const AiStartupCommand& c){
    auto result=dispatchImpl(c);
    const auto name=key(c.name);
    if(result.status!=AiStartupCommandStatus::Applied&&!unadmittedSelection_&&active_&&
       name.rfind("objecttemplate.",0)==0&&name!="objecttemplate.create"&&name!="objecttemplate.active")
        active_->unappliedCommands.push_back(c);
    if(result.status!=AiStartupCommandStatus::Applied&&!unadmittedSelector_&&activeSelector_&&
       name.rfind("lodselectortemplate.",0)==0&&name!="lodselectortemplate.create"&&name!="lodselectortemplate.active")
        activeSelector_->unappliedCommands.push_back(c);
    return result;
}
void ObjectTemplateRegistry::acknowledgeExternalCommand(const AiStartupCommand& c){
    if(unadmittedSelection_||!active_||active_->unappliedCommands.empty())return;
    const auto& last=active_->unappliedCommands.back();
    if(last.name==c.name&&last.args==c.args&&last.source.file==c.source.file&&last.source.line==c.source.line)
        active_->unappliedCommands.pop_back();
}
AiStartupCommandResult ObjectTemplateRegistry::dispatchImpl(const AiStartupCommand& c){
    const auto name=key(c.name);const bool selector=name.rfind("lodselectortemplate.",0)==0;
    if(!selector&&name.rfind("objecttemplate.",0)!=0)return {AiStartupCommandStatus::Unsupported,{}};
    const auto property=name.substr(selector?20:15);const auto& args=c.args;
    auto count=[&](size_t n){demand(args.size()==n,"Unsupported declaration argument count/getter form");};
    try{
        if(selector){
            if(property=="hasfirstpersonlod")throw OriginalConsoleError("Unknown object or method: "+c.name);
            if(property=="create"){
                count(2);const auto type=key(args[0]);
                if(!originalLodSelectorClass(type)){unadmittedSelector_=true;return {AiStartupCommandStatus::Unsupported,"Unsupported LodSelectorTemplate class: "+args[0]};}
                unadmittedSelector_=false;if(selectors_.count(key(args[1]))){activeSelector_.reset();return {AiStartupCommandStatus::Applied,{}};}
                auto value=std::make_shared<LodSelectorDeclaration>();value->name=args[1];value->type=args[0];value->source=c.source;
                selectors_.emplace(key(value->name),value);activeSelector_=std::move(value);return {AiStartupCommandStatus::Applied,{}};
            }
            if(property=="active"){
                count(1);try{const auto found=findLodSelector(args[0]);activeSelector_=found?selectors_.at(key(found->name)):nullptr;unadmittedSelector_=false;}
                catch(...){unadmittedSelector_=true;throw;}return {AiStartupCommandStatus::Applied,{}};
            }
            if(!unadmittedSelector_&&(property=="hasdestroyedlod"||property=="sethasdestroyedlod"||property=="gethasdestroyedlod")){
                if(!activeSelector_||key(activeSelector_->type)!="distcompareselector2")throw OriginalConsoleError("Method is not active!");
                if(args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
                if(!args.empty())activeSelector_->hasDestroyedLod=destroyedLodArgument_.extract(args.front());
                return {AiStartupCommandStatus::Applied,{}};
            }
            if(!unadmittedSelector_&&activeSelector_&&(key(activeSelector_->type)=="compareselector"||key(activeSelector_->type)=="distcompareselector"||key(activeSelector_->type)=="distcompareselector2")){
                if(property=="addlodcomparison"){
                    count(1);const auto value=number(args.front());
                    if(key(activeSelector_->type)!="distcompareselector2"){
                        auto& values=activeSelector_->comparisons;
                        values.insert(std::lower_bound(values.begin(),values.end(),value),value);
                    } // DistCompareSelectorTemplate2::addLodComparison is blr.
                    return {AiStartupCommandStatus::Applied,{}};
                }
                if(property=="setpath"){count(1);activeSelector_->path=args.front();return {AiStartupCommandStatus::Applied,{}};}
            }
            if(property!="addloddistance")return {AiStartupCommandStatus::Unsupported,"Unsupported LodSelectorTemplate command: "+c.name};
            demand(!unadmittedSelector_&&bool(activeSelector_),"LodSelectorTemplate setter needs an admitted active template");count(1);
            if(key(activeSelector_->type)=="compareselector")throw OriginalConsoleError("Method is not active!");
            const float distance=number(args[0]);
            if(key(activeSelector_->type)=="distcompareselector"){activeSelector_->comparisonDistance=distance;return {AiStartupCommandStatus::Applied,{}};}
            auto& values=activeSelector_->distances;const auto at=std::lower_bound(values.begin(),values.end(),distance)-values.begin();
            values.insert(values.begin()+at,distance);activeSelector_->distanceSources.insert(activeSelector_->distanceSources.begin()+at,c.source);return {AiStartupCommandStatus::Applied,{}};
        }
        if(property=="create"){
            count(2);const auto cid=admittedClass(args[0]);
            // The original iterates a std::map<unsigned, string> in CID order.
            if(!cid){unadmittedSelection_=true;return {AiStartupCommandStatus::Unsupported,"Unsupported ObjectTemplate class or class abbreviation: "+args[0]};}
            createTemplate(args[0],args[1],c.source);return {AiStartupCommandStatus::Applied,{}};
        }
        if(property=="active"){count(1);const auto found=find(args[0]);active_=found?objects_.at(key(found->name)):nullptr;unadmittedSelection_=false;return {AiStartupCommandStatus::Applied,{}};}
        // The shipped PT raft scripts request exitTimer. The registered name
        // is exitTime; exact and prefix lookup both report the missing method.
        // FloatingBundleTemplate::makeScript (0x56050) also emits a name
        // absent from the retail command registry. Its +0x204 field keeps
        // the constructor value when this line is read back.
        if(property=="exittimer"||property=="setexittimer"||property=="getexittimer"||
           property=="setsinkingspeedmod")
            throw OriginalConsoleError("Unknown object or method: "+c.name);
        // These spellings in authored CON files have no matching method in
        // either retail registration table. Adjacent explosionForce and
        // explosionDamage have separate setters and keep their own values.
        if(property=="explosionforcedamage"||property=="canberepaiedasdestroyed"||property=="deatheffectname"||property=="setinputid")
            throw OriginalConsoleError("Unknown object or method!");
        if(property=="setentryradius"){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            if(!active_||!active_->entryRadius)throw OriginalConsoleError("Method is not active!");
            if(args.empty())throw OriginalConsoleError("Too few arguments, the min no of arguments is 1!");
            if(args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
            active_->entryRadius=originalEntryRadiusArgument(args.front());
            active_->propertySources[property]=c.source;return {AiStartupCommandStatus::Applied,{}};
        }
        auto attribute=property;
        if(attribute.rfind("set",0)==0||attribute.rfind("get",0)==0)attribute.erase(0,3);
        if(attribute=="radius"&&!unadmittedSelection_){
            // All six retail radius registrations query a specific template
            // interface. EntryPoint has its own distinct setEntryRadius method.
            if(!active_||!(active_->controlPoint||active_->supplyDepot||active_->flagBase||active_->spawner||
                           active_->projectile||active_->templateClass==0x949a))
                throw OriginalConsoleError("Method is not active!");
        }
        if(attribute=="team"&&!unadmittedSelection_){
            // The six ObjectTemplate registrations query Objective, ControlPoint,
            // SupplyDepot, FlagBase, ObjectSpawner or Item (including Kit and Flag).
            if(!active_||!(active_->objective||active_->controlPoint||active_->supplyDepot||active_->flagBase||
                           active_->spawner||active_->kit||active_->templateClass==0x9492||active_->templateClass==0x949a))
                throw OriginalConsoleError("Method is not active!");
        }
        if(!unadmittedSelection_&&active_&&active_->objective){
            auto& objective=*active_->objective;
            const auto cls=active_->templateClass;
            if(property=="addobjectivespawnertocomposite"&&cls==0x94b8){
                originalConsoleArgumentCount(args.size(),1,1);
                objective.childSpawners.push_back(originalRetainedConsoleWord(stringArguments_,property,args.front()));
                active_->propertySources[property]=c.source;return {AiStartupCommandStatus::Applied,{}};
            }
            if(attribute=="team"||attribute=="objectivedelay"||attribute=="objectivename"||
               (attribute=="timelimit"&&cls==0x94bb)||(attribute=="targetname"&&cls==0x94b6)){
                originalConsoleArgumentCount(args.size(),0,1);
                if(!args.empty()){
                    if(attribute=="team")objective.team=integer(args.front());
                    else if(attribute=="objectivedelay")objective.delay=number(args.front());
                    else if(attribute=="timelimit")objective.timeLimit=number(args.front());
                    else (attribute=="targetname"?objective.target:objective.name)=
                        originalRetainedConsoleWord(stringArguments_,attribute,args.front());
                    active_->propertySources[attribute]=c.source;
                }
                return {AiStartupCommandStatus::Applied,{}};
            }
        }
        if(!unadmittedSelection_&&active_&&active_->obstacleDamage&&attribute=="damage"){
            originalConsoleArgumentCount(args.size(),0,1);
            if(!args.empty()){active_->obstacleDamage=number(args.front());active_->propertySources[property]=c.source;}
            return {AiStartupCommandStatus::Applied,{}};
        }
        // Both active-method checks ask for CID_AreaObjectTemplate before
        // conversion: addLinePoint at 0x147fe8, triggerRadius at 0x148260.
        if(!unadmittedSelection_&&(attribute=="triggerradius"||property=="addlinepoint")){
            if(!active_||!active_->area)throw OriginalConsoleError("Method is not active!");
            if(property=="addlinepoint"){
                originalConsoleArgumentCount(args.size(),1,1);
                std::istringstream input(args.front());float x=0,y=0;char separator;
                demand(readOriginalConsoleFloat(input,x)&&bool(input>>separator)&&readOriginalConsoleFloat(input,y),
                    "Native admission requires two defined area-point components");
                active_->area->addLinePoint({x,y});
            }else{
                originalConsoleArgumentCount(args.size(),0,1);
                if(args.empty())return {AiStartupCommandStatus::Applied,{}};
                active_->area->setTriggerRadius(number(args.front()));
            }
            active_->propertySources[property]=c.source;
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(!unadmittedSelection_&&(!active_||!active_->firearms)&&
           (attribute=="rotationalspeed"||attribute=="zoomfov"||attribute=="fireincameradof"))
            throw OriginalConsoleError("Method is not active!");
        if(!unadmittedSelection_&&(!active_||!active_->pco)&&property=="setprimaryammobar")
            throw OriginalConsoleError("Method is not active!");
        if(!unadmittedSelection_&&active_&&active_->firearms&&
           applyOriginalFireArmsProperty151(*active_,property,c,stringArguments_,firearmBoolArguments_,soldierAnimations))
            return {AiStartupCommandStatus::Applied,{}};
        if(!unadmittedSelection_&&(attribute=="detectionradius"||attribute=="scanforenemysonars"||attribute=="enableradarmode")){
            if(!active_||!active_->sonar)throw OriginalConsoleError("Method is not active!");
            originalConsoleArgumentCount(args.size(),0,1);
            if(!args.empty()){
                auto& sonar=*active_->sonar;
                if(attribute=="detectionradius")sonar.radius=number(args.front());
                else (attribute=="scanforenemysonars"?sonar.scanForEnemySonars:sonar.radarMode)=sonarBoolArguments_[attribute].extract(args.front());
                active_->propertySources[attribute]=c.source;
            }
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(!unadmittedSelection_&&active_&&active_->itemFlag){
            auto& item=*active_->itemFlag;
            if(attribute=="team"||attribute=="radius"||attribute=="timetorespawn"){
                originalConsoleArgumentCount(args.size(),0,1);
                if(!args.empty()){
                    if(attribute=="team")item.team=integer(args[0]);
                    else if(attribute=="radius")item.radius=number(args[0]);
                    else item.timeToRespawn=number(args[0]);
                    active_->propertySources[attribute]=c.source;
                }
                return {AiStartupCommandStatus::Applied,{}};
            }
        }
        if(!unadmittedSelection_&&active_&&active_->flagBase){
            auto& base=*active_->flagBase;
            if(property=="setflaglocation"){
                originalConsoleArgumentCount(args.size(),2,2);
                const auto position=originalConsoleVector3(args[0]),rotation=originalConsoleVector3(args[1]);
                base.flagPosition=position;base.flagRotation=rotation;
                active_->propertySources[property]=c.source;
                return {AiStartupCommandStatus::Applied,{}};
            }
            if(attribute=="team"||attribute=="radius"||attribute=="flagtemplate"){
                originalConsoleArgumentCount(args.size(),0,1);
                if(!args.empty()){
                    if(attribute=="team")base.team=integer(args[0]);
                    else if(attribute=="radius")base.radius=number(args[0]);
                    else base.flagTemplate=originalRetainedConsoleWord(stringArguments_,"flagbase.flagtemplate",args[0]);
                    active_->propertySources[attribute]=c.source;
                }
                return {AiStartupCommandStatus::Applied,{}};
            }
        }
        if(!unadmittedSelection_&&attribute=="controlpointname"){
            if(!active_||!active_->controlPoint)throw OriginalConsoleError("Method is not active!");
            active_->controlPoint->applyName(args,stringArguments_);
            if(!args.empty())active_->propertySources[attribute]=c.source;
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(!unadmittedSelection_&&active_&&active_->controlPoint){
            auto& point=*active_->controlPoint;
            if(property=="setteamgeometry"){
                originalConsoleArgumentCount(args.size(),2,2);
                point.teamGeometry.emplace(integer(args[0]),args[1]);
                active_->propertySources[property]=c.source;return {AiStartupCommandStatus::Applied,{}};
            }
            if(args.size()==1&&point.command(property,args[0])){
                active_->propertySources[property]=c.source;return {AiStartupCommandStatus::Applied,{}};
            }
        }
        if(!unadmittedSelection_&&active_&&active_->supplyDepot){
            auto& d=*active_->supplyDepot;
            if(property=="radius"||property=="team"||property=="workonsoldiers"||property=="workonvehicles"){
                originalConsoleArgumentCount(args.size(),0,1);
                if(args.empty())return {AiStartupCommandStatus::Applied,{}};
                if(property=="radius")d.radius=number(args[0]);
                else if(property=="team")d.team=integer(args[0]);
                else (property=="workonsoldiers"?d.workOnSoldiers:d.workOnVehicles)=supplyBoolArguments_[property].extract(args[0]);
                active_->propertySources[property]=c.source;return {AiStartupCommandStatus::Applied,{}};
            }
            if(property=="addammotype"||property=="addvehicletype"||property=="sethealth"){
                const size_t size=property=="sethealth"?3:4;
                originalConsoleArgumentCount(args.size(),size,size);
                if(property=="sethealth"){
                    const auto stock=integer(args[0]);const auto rate=number(args[1]),recharge=number(args[2]);
                    d.healthStock=stock;d.healthRate=rate;d.healthRecharge=recharge;
                }else if(property=="addammotype")d.ammunition.push_back({integer(args[0]),integer(args[1]),number(args[2]),number(args[3])});
                else d.repairs.push_back({originalRetainedConsoleWord(stringArguments_,property,args[0]),integer(args[1]),number(args[2]),number(args[3])});
                active_->propertySources[property]=c.source;return {AiStartupCommandStatus::Applied,{}};
            }
        }
        if(!unadmittedSelection_&&active_&&(active_->kit||active_->kitPart)&&
            applyOriginalKitProperty151(*active_,property,c,stringArguments_,firearmBoolArguments_[active_->kit?"item.teamchange":"activekitpart.overrideairmovementinhibitations"]))return {AiStartupCommandStatus::Applied,{}};
        if(!unadmittedSelection_&&active_&&active_->soldierSkeleton&&
           applyOriginalSoldierProperty151(*active_,property,c,stringArguments_,soldierAnimations))
            return {AiStartupCommandStatus::Applied,{}};
        if(property=="setradiolanguage"){
            if(unadmittedSelection_)return {};
            if(!active_||active_->templateClass!=0x9493)throw OriginalConsoleError("Method is not active!");
            count(1);active_->radioLanguage=args.front();active_->propertySources[property]=c.source;
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(!unadmittedSelection_&&active_&&active_->spawnPoint){
            auto& point=*active_->spawnPoint;
            if(property=="getspawnid"||property=="getgroup"){
                if(!args.empty())throw OriginalConsoleError("Too many arguments, the max no of arguments is 0!");
                return {AiStartupCommandStatus::Applied,{}};
            }
            if(property=="setspawnrotation"||property=="setspawnpositionoffset"||property=="setspawnpreventiondelay"||
               property=="setspawnid"||property=="setgroup"||property=="setenteronspawn"||property=="setaienteronspawn"||
               property=="setspawnasparatroper"||property=="setminspawnheight"){
                if(args.empty())throw OriginalConsoleError("Too few arguments, the min no of arguments is 1!");
                if(args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
                const auto& arg=args.front();
                if(property=="setspawnrotation"||property=="setspawnpositionoffset"){
                    const auto v=originalConsoleReusedFloatComponents<3>(arg,property);
                    auto& target=property=="setspawnrotation"?point.rotation:point.offset;target={v[0],v[1],v[2]};
                }else if(property=="setspawnid")point.id=integer(arg);
                else if(property=="setgroup")point.group=integer(arg);
                else if(property=="setspawnpreventiondelay")point.preventionDelay=number(arg);
                else if(property=="setminspawnheight")point.minimumHeight=number(arg);
                else if(property=="setenteronspawn")point.enterOnSpawn=spawnBoolArguments_[property].extract(arg);
                else if(property=="setaienteronspawn")point.aiEnterOnSpawn=spawnBoolArguments_[property].extract(arg);
                else point.paratrooper=spawnBoolArguments_[property].extract(arg);
                active_->propertySources[property]=c.source;
                return {AiStartupCommandStatus::Applied,{}};
            }
        }
        if(!unadmittedSelection_&&active_&&(applyOriginalLandingGearProperty153(*active_,property,c)||
           applyOriginalRotationalProperty149(*active_,property,c,templateBoolArguments_)))
            return {AiStartupCommandStatus::Applied,{}};
        if(property=="name"){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            if(!active_)throw OriginalConsoleError("Method is not active!");
            if(!args.empty())throw OriginalConsoleError("Too many arguments, the max no of arguments is 0!");
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(property=="setskeletoncollisionbone"||(property=="createskeleton"&&active_&&active_->soldierSkeleton)){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            if(!active_||!active_->soldierSkeleton)throw OriginalConsoleError("Method is not active!");
            if(!loadSkeleton)return {AiStartupCommandStatus::Unsupported,{}};
            const bool create=property=="createskeleton";
            const size_t expected=create?1:4;
            if(args.size()<expected)throw OriginalConsoleError("Too few arguments, the min no of arguments is "+std::to_string(expected)+"!");
            if(args.size()>expected)throw OriginalConsoleError("Too many arguments, the max no of arguments is "+std::to_string(expected)+"!");
            auto& target=*active_->soldierSkeleton;
            auto name=originalRetainedConsoleWord(stringArguments_,"bfsoldier."+property,args[0]);
            if(create){
                target.skeleton=loadSkeleton(name);
                target.collision={};
                if(target.skeleton)target.collision.bones.resize(target.skeleton->bones.size());
            }else{
                auto extract=[](const std::string& token,float& value){
                    std::istringstream input(token);input>>std::ws;
                    if(!input.eof())demand(readOriginalConsoleFloat(input,value),"Invalid soldier collision bone argument");
                };
                extract(args[1],collisionBoneThreshold_);extract(args[2],collisionBoneShift_);
                if(args[3].find_first_not_of(" \t\r\n")!=std::string::npos)collisionBoneMaterial_=integer(args[3]);
                std::replace(name.begin(),name.end(),'_',' ');
                if(target.skeleton)target.collision.set(*target.skeleton,
                    {name,collisionBoneThreshold_,collisionBoneShift_,uint32_t(collisionBoneMaterial_)});
            }
            active_->propertySources[property]=c.source;return {AiStartupCommandStatus::Applied,{}};
        }
        if(!unadmittedSelection_&&active_&&active_->animated&&
            (property=="useasbone"||property=="setboneoriginoffset"||property=="setanimatedtexturespeed")){
            if(args.empty())throw OriginalConsoleError("Too few arguments, the min no of arguments is 1!");
            if(args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
            auto& animated=*active_->animated;
            if(property=="setanimatedtexturespeed"){
                const auto v=originalConsoleReusedFloatComponents<2>(args[0],property);
                animated.textureSpeed={v[0],v[1]};
            }else{
                const auto v=originalConsoleReusedFloatComponents<3>(args[0],property);
                const V3 offset={v[0],v[1],v[2]};
                if(property=="useasbone")
                    animated.childBones.push_back({int(active_->children.size())-1,-1,offset});
                else if(!animated.childBones.empty())animated.childBones.back().originOffset=offset;
            }
            active_->propertySources[property]=c.source;return {AiStartupCommandStatus::Applied,{}};
        }
        if(property=="createskeleton"||property=="addskeletonik"||property=="useskeletonpartasmain"||property=="bindtoskeletonpart"||property=="setanimationstate"){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            if(!active_||!active_->animated)throw OriginalConsoleError("Method is not active!");
            const size_t count=property=="addskeletonik"?3:1;
            if(args.size()<count)throw OriginalConsoleError("Too few arguments, the min no of arguments is "+std::to_string(count)+"!");
            if(args.size()>count)throw OriginalConsoleError("Too many arguments, the max no of arguments is "+std::to_string(count)+"!");
            auto& animated=*active_->animated;
            const auto binding=(active_->templateClass==0x94a5?"controlpoint.":"animatedbundle.")+property;
            const auto& word=originalRetainedConsoleWord(stringArguments_,binding,args[0]);
            if(property=="setanimationstate")animated.initialAnimation=word;
            else if(property=="createskeleton"){
                demand(bool(loadSkeleton),"AnimatedBundleTemplate.createSkeleton requires its original file reader");
                animated.skeleton=loadSkeleton(word);animated.skeletonFile=word;
                if(active_->firearms)active_->firearms->hand.skeleton=word;
            }else if(property=="useskeletonpartasmain"){
                animated.useSkeletonPartAsMain=true;
            }else if(property=="bindtoskeletonpart"){
                if(animated.skeleton){
                    auto bone=word;std::replace(bone.begin(),bone.end(),'_',' ');
                    const int index=animated.skeleton->find(bone);
                    if(index>=0)animated.bindings.push_back({int(active_->children.size())-1,index});
                }
            }else{
                auto bone=word;std::replace(bone.begin(),bone.end(),'_',' ');
                auto vec=[&](const std::string& argument){
                    const auto axes=originalConsoleReusedFloatComponents<3>(argument,"addSkeletonIK");
                    return simd::float3{axes[0],axes[1],axes[2]};
                };
                auto existing=std::find_if(animated.skeletonIK.begin(),animated.skeletonIK.end(),
                    [&](const auto& grip){return canonical(grip.bone)==canonical(bone);});
                if(existing==animated.skeletonIK.end())
                    animated.skeletonIK.push_back({bone,vec(args[1]),vec(args[2]),int(active_->children.size())-1,{},c.source.file,c.source.line});
                else{existing->position=vec(args[1]);existing->rotation=vec(args[2]);}
            }
            active_->propertySources[property]=c.source;
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(!unadmittedSelection_&&active_&&active_->lensFlare){
            auto result=applyLensFlareProperty(*active_->lensFlare,c,loadFlareTexture);
            if(result.status!=AiStartupCommandStatus::Unsupported)return result;
        }
        if(property=="addworkonmaterial"){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            if(!active_||!active_->effect)throw OriginalConsoleError("Method is not active!");
            if(args.size()!=1)throw OriginalConsoleError(args.empty()?"Too few arguments, the min no of arguments is 1!":"Too many arguments, the max no of arguments is 1!");
            active_->effect->workOnMaterials.push_back(unsignedInteger(args.front()));
            active_->propertySources[property]=c.source;
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(attribute=="size"&&!unadmittedSelection_&&active_&&active_->emitter)
            throw OriginalConsoleError("Method is not active!");
        if(attribute=="loddistance"&&!unadmittedSelection_&&active_&&active_->effect)
            throw OriginalConsoleError("Method is not active!");
        using Emitter=ObjectEmitterTemplate141;
        struct EmitterSwitch {const char* name; bool Emitter::*member;};
        static constexpr EmitterSwitch emitterSwitches[]={
            {"usecameraorientation",&Emitter::useCameraOrientation},{"hasoverdamage",&Emitter::hasOverDamage},
            {"nophysics",&Emitter::noPhysics},{"addchild",&Emitter::addChild},
            {"showinfirstperson",&Emitter::showInFirstPerson},{"showinthirdperson",&Emitter::showInThirdPerson},
            {"isspawneffect",&Emitter::serverOnly}
        };
        for(const auto& setting:emitterSwitches)if(attribute==setting.name){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            if(!active_||!active_->emitter)throw OriginalConsoleError("Method is not active!");
            if(args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
            if(!args.empty()){
                active_->emitter.get()->*setting.member=emitterBoolArguments_[attribute].extract(args.front());
                active_->propertySources[attribute]=c.source;
            }
            return {AiStartupCommandStatus::Applied,{}};
        }
        using Camera=ObjectStationCameraTemplate150;
        struct CameraSwitch {const char* name;bool Camera::*member;};
        static constexpr CameraSwitch cameraSwitches[]={
            {"cvmchase",&Camera::chase},{"cvmexterntrace",&Camera::externTrace},
            {"cvmflyby",&Camera::flyBy},{"cvmfrontchase",&Camera::frontChase},
            {"cvminside",&Camera::inside},{"cvmtrace",&Camera::trace},{"togglemouselook",&Camera::toggleMouseLook}
        };
        const auto cameraSwitch=std::find_if(std::begin(cameraSwitches),std::end(cameraSwitches),
            [&](const CameraSwitch& entry){return attribute==entry.name;});
        const bool setTarget=property=="sethastarget";
        if(cameraSwitch!=std::end(cameraSwitches)||setTarget||attribute=="outsidehudoffset"||
           attribute=="cameraid"||(active_&&active_->stationCamera&&attribute=="pcoid")){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            if(!active_||!active_->stationCamera)throw OriginalConsoleError("Method is not active!");
            if(setTarget&&args.empty())throw OriginalConsoleError("Too few arguments, the min no of arguments is 1!");
            if(args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
            if(args.empty())return {AiStartupCommandStatus::Applied,{}};
            auto& camera=*active_->stationCamera;
            const auto& arg=args.front();
            if(setTarget)camera.hasTarget=cameraBoolArguments_[property].extract(arg);
            else if(cameraSwitch!=std::end(cameraSwitches))
                camera.*cameraSwitch->member=cameraBoolArguments_[attribute].extract(arg);
            else if(attribute=="outsidehudoffset"){
                const auto xyz=originalConsoleReusedFloatComponents<3>(arg,"outsideHudOffset");
                camera.outsideHudOffset={xyz[0],xyz[1],xyz[2]};
            }else (attribute=="cameraid"?camera.cameraId:camera.pcoId)=integer(arg);
            active_->propertySources[setTarget?property:attribute]=c.source;
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(attribute=="cullradiusscale"||attribute=="ammotype"||attribute=="projectileposition"){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            const bool needsFirearm=attribute!="cullradiusscale";
            if(!active_||(needsFirearm&&active_->templateClass!=0x9494&&active_->templateClass!=0x9497))
                throw OriginalConsoleError("Method is not active!");
            if(args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
            if(!args.empty()){
                if(attribute=="ammotype")active_->firearms->fire.ammoType=active_->firearmAmmoType=integer(args[0]);
                else if(attribute=="cullradiusscale")active_->cullRadiusScale=number(args[0]);
                else{
                    const auto v=originalConsoleReusedFloatComponents<3>(args[0],"projectilePosition");
                    active_->firearms->fire.projectilePosition=active_->firearmProjectilePosition={v[0],v[1],v[2]};
                }
                active_->propertySources[attribute]=c.source;
            }
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(!unadmittedSelection_&&active_&&active_->spawner){
            if(attribute=="teamonvehicle"||attribute=="holdobject"||attribute=="spawndelayatstart"){
                originalConsoleArgumentCount(args.size(),0,1);
                if(!args.empty()){
                    const bool value=spawnBoolArguments_[attribute].extract(args.front());
                    active_->spawner->command(attribute,value?"1":"0");
                    active_->propertySources[attribute]=c.source;
                }
                return {AiStartupCommandStatus::Applied,{}};
            }
            std::string arguments;
            for(const auto& arg:args){
                if(!arguments.empty())arguments+=" ";
                if(arg.find_first_of(" \t")!=std::string::npos)arguments+='"'+arg+'"';
                else arguments+=arg;
            }
            if(active_->spawner->command(property,arguments)){
                active_->propertySources[property]=c.source;return {AiStartupCommandStatus::Applied,{}};
            }
        }
        if(property=="setpositionalfixation"||property=="setaxisfixation"||
           property=="strength"||property=="setstrength"||property=="getstrength"||
           property=="damping"||property=="setdamping"||property=="getdamping"){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            if(!active_||!active_->spring)throw OriginalConsoleError("Method is not active!");
            if(args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
            auto& spring=*active_->spring;
            if(property=="setpositionalfixation"||property=="setaxisfixation"){
                if(args.empty())throw OriginalConsoleError("Too few arguments, the min no of arguments is 1!");
                auto& target=property=="setpositionalfixation"?spring.positionalFixation:spring.axisFixation;
                const auto xyz=originalConsoleReusedFloatComponents<3>(args.front(),property);
                target={xyz[0],xyz[1],xyz[2]};
            }else if(!args.empty()){
                auto& target=property.find("strength")!=std::string::npos?spring.strength:spring.damping;
                target=number(args.front());
            }
            active_->propertySources[property]=c.source;
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(property=="setwaterheight"||property=="setdragmodifier"||property=="sethullheight"||
           property=="setfloatmaxlift"||property=="setfloatminlift"){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            if(!active_||!active_->floater)throw OriginalConsoleError("Method is not active!");
            if(args.empty())throw OriginalConsoleError("Too few arguments, the min no of arguments is 1!");
            if(args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
            const float value=number(args.front());
            auto& floater=*active_->floater;
            if(property=="setwaterheight")floater.waterHeight=value;
            else if(property=="setdragmodifier")floater.dragModifier=value;
            else if(property=="sethullheight")floater.hullHeight=value;
            else if(property=="setfloatmaxlift")floater.maximumLift=value;
            else floater.minimumLift=value;
            active_->propertySources[property]=c.source;
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(attribute=="createinvisible"||attribute=="createnotingrid"||attribute=="removeatrestart"){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            if(!active_)throw OriginalConsoleError("Method is not active!");
            originalConsoleArgumentCount(args.size(),0,1);
            if(!args.empty()){
                const uint32_t bit=attribute=="removeatrestart"?0x80u:(attribute=="createinvisible"?4u:2u);
                const bool enabled=templateBoolArguments_[attribute].extract(args.front());
                active_->baseFlags=(active_->baseFlags&~bit)|(enabled?bit:0u);
                active_->propertySources[attribute]=c.source;
            }
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(property=="material"||property=="setmaterial"){
            demand(!unadmittedSelection_&&active_,"Object property requires an active template");count(1);
            if(!simple(*active_))throw OriginalConsoleError("Method is not active!");
            active_->material=uint32_t(integer(args[0]));
            active_->propertySources[property]=c.source;return {AiStartupCommandStatus::Applied,{}};
        }
        if(property=="texture"||property=="settexture"||property=="usemipmaps"||property=="setusemipmaps"||property=="template"||property=="settemplate"){
            demand(!unadmittedSelection_&&bool(active_),"Effect property requires an admitted active template");
            auto& value=*active_;count(1);
            if(property=="template"||property=="settemplate"){
                demand(value.templateClass==0x9475,"Emitter template property requires Emitter");value.emittedTemplateName=args[0];
            }else{
                demand(value.templateClass==0x94a0,"Sprite property requires SpriteParticle");
                if(property=="usemipmaps"||property=="setusemipmaps")value.spriteUseMipMaps=boolean(args[0]);
                else{demand(bool(spriteTexture),"Sprite texture setter requires the original texture-manager owner");spriteTexture(value,args[0]);}
            }
            value.propertySources[property]=c.source;return {AiStartupCommandStatus::Applied,{}};
        }
        if(!unadmittedSelection_&&active_){auto applied=applyOriginalParticleTemplate140(*active_,c);if(applied.status!=AiStartupCommandStatus::Unsupported)return applied;}
        if(!unadmittedSelection_){
            const auto seat=applyOriginalSeatTemplate150(active_.get(),c,stringArguments_);
            if(seat.status!=AiStartupCommandStatus::Unsupported)return seat;
        }
        if(!unadmittedSelection_&&active_){auto applied=applyOriginalPcoTemplate143(*active_,c,stringArguments_,templateBoolArguments_,vehicleCameraShakeArgument_);if(applied.status==AiStartupCommandStatus::Unsupported)applied=applyOriginalProjectileTemplate143(*active_,c);if(applied.status!=AiStartupCommandStatus::Unsupported)return applied;}
        if(!unadmittedSelection_&&active_&&(active_->templateClass==0x947e||active_->templateClass==0x9471||active_->templateClass==0xc4c2)&&
           (property=="timetolive"||property=="settimetolive"))
            // Registered lifetime overloads target effect/particle/gameplay
            // subclass IDs that SimpleObject, Bundle and PlayerControlObject do not expose.
            throw OriginalConsoleError("Method is not active!");
        // All three water properties register as type 1. OldConsole retries
        // the unprefixed name for get/set, then dispatches by argument count.
        const auto baseProperty=property.rfind("get",0)==0||property.rfind("set",0)==0?property.substr(3):property;
        if(baseProperty=="mindistanceunderwatersurface"||baseProperty=="maxdistanceunderwatersurface"||
           baseProperty=="movetowatersurface"){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            const bool surface=baseProperty=="movetowatersurface";
            if(!active_||(surface?!active_->emitter:!active_->effect))throw OriginalConsoleError("Method is not active!");
            if(args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
            if(!args.empty()){
                if(surface)active_->emitter->moveToWaterSurface=boolean(args[0]);
                else if(baseProperty=="mindistanceunderwatersurface")active_->effect->minimumDepth=number(args[0]);
                else active_->effect->maximumDepth=number(args[0]);
                active_->propertySources[baseProperty]=c.source;
            }
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(!unadmittedSelection_&&active_){auto applied=applyOriginalEffectTemplate141(*active_,c);if(applied.status!=AiStartupCommandStatus::Unsupported)return applied;}
        if(!unadmittedSelection_){
            auto* simpleTemplate=active_&&simple(*active_)?active_.get():nullptr;
            if(baseProperty=="resetwhenremoved"||baseProperty=="canberepairedanddestroyed"){
                if(!simpleTemplate)throw OriginalConsoleError("Method is not active!");
                if(args.size()>1)throw OriginalConsoleError("Too many arguments, the max no of arguments is 1!");
                if(!args.empty()){
                    const bool enabled=templateBoolArguments_[baseProperty].extract(args.front());
                    auto& armor=simpleTemplate->armor.parameters;
                    if(baseProperty=="resetwhenremoved"){
                        armor.respawnOnDeath=enabled;
                        // The reset setter enables repair on true. Clearing reset
                        // leaves the separate repair property alone (Win 0x514a2b).
                        if(enabled)armor.canBeRepairedAndDestroyed=true;
                    }else armor.canBeRepairedAndDestroyed=enabled;
                    simpleTemplate->propertySources[baseProperty]=c.source;
                }
                return {AiStartupCommandStatus::Applied,{}};
            }
            if(property=="addarmoreffect"){
                if(!simpleTemplate)throw OriginalConsoleError("Method is not active!");
                if(args.size()<3)throw OriginalConsoleError("Too few arguments, the min no of arguments is 3!");
                if(args.size()>3)throw OriginalConsoleError("Too many arguments, the max no of arguments is 3!");
                simpleTemplate->armor.effectDeclarations.push_back({integer(args[0]),args[1],originalConsoleVector3(args[2])});
                return {AiStartupCommandStatus::Applied,{}};
            }
            auto applied=applyOriginalArmorTemplate141(simpleTemplate,c,templateBoolArguments_);if(applied.status!=AiStartupCommandStatus::Unsupported)return applied;
        }
        if(property=="startoneffects"||property=="setstartoneffects"){
            demand(!unadmittedSelection_&&active_,"Effect child mask requires an active declaration");
            // OldConsole0x83e43ae checks isActive before execute; this command
            // asks getActiveTemplate for EffectBundle, not plain Bundle.
            if(active_->templateClass!=0x9474)throw OriginalConsoleError("Method is not active!");
            demand(args.size()==1||args.size()==2,"Effect child mask accepts a value and optional child index");
            const auto mask=unsignedInteger(args[0]);const int index=args.size()==2?integer(args[1]):activeMember_;
            if(index>=0&&size_t(index)<active_->children.size()){
                auto& target=active_->children[size_t(index)];target.startOnEffects=mask;target.propertySources["startoneffects"]=c.source;
            }
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(baseProperty=="nocollisionasdestroyed"||property=="setexplodepartatdestroy"){
            if(unadmittedSelection_)return {AiStartupCommandStatus::Unsupported,{}};
            const bool collision=baseProperty=="nocollisionasdestroyed";
            if(!active_||!(collision?simple(*active_):originalTemplateHasBundleBase(active_->templateClass)))
                throw OriginalConsoleError("Method is not active!");
            originalConsoleArgumentCount(args.size(),collision?0:1,1);
            if(!args.empty()){
                const bool value=templateBoolArguments_[baseProperty].extract(args.front());
                if(collision)active_->noCollisionAsDestroyed=value;
                else active_->explodePartAtDestroy=value;
                active_->propertySources[baseProperty]=c.source;
            }
            return {AiStartupCommandStatus::Applied,{}};
        }
        std::string setter=property;
        // OldConsole setter spelling for registered dynamic properties.
        for(const auto* p:{"geometry","aitemplate","lodselector","hascollisionphysics","hasmobilephysics","haspointphysics","hasresponsephysics","hasarmor","grip","destroyed","isportalpassing","portalpassingposition","attachtolistener","hasdecalemitter","hasdynamicshadow","networkableinfo","saveinseparatefile","drag","dragoffset","mass","centerofmassoffset","inertiamodifier"})
            if(setter==std::string("set")+p){setter=p;break;}
        const bool child=setter=="addtemplate"||setter=="setactivetemplate"||setter=="setposition"||setter=="setrotation"||setter=="setrandomgeometries";
        if(child&&!unadmittedSelection_){
            // Each of the five console methods queries CID_BundleTemplate.
            // OldConsole checks the active interface and arity before execution.
            if(!active_||!originalTemplateHasBundleBase(active_->templateClass))
                throw OriginalConsoleError("Method is not active!");
            const bool single=setter=="addtemplate"||setter=="setactivetemplate";
            originalConsoleArgumentCount(args.size(),1,single?1:2);
        }
        if(!child&&setter!="geometry"&&setter!="aitemplate"&&setter!="lodselector"&&setter!="hascollisionphysics"&&setter!="hasmobilephysics"&&setter!="haspointphysics"&&setter!="hasresponsephysics"&&setter!="hasarmor"&&setter!="grip"&&setter!="addtocollisiongroup"&&setter!="destroyed"&&setter!="isportalpassing"&&setter!="portalpassingposition"&&setter!="attachtolistener"&&setter!="hasdecalemitter"&&setter!="hasdynamicshadow"&&setter!="loadsoundscript"&&setter!="networkableinfo"&&setter!="saveinseparatefile"&&setter!="drag"&&setter!="dragoffset"&&setter!="mass"&&setter!="centerofmassoffset"&&setter!="inertiamodifier")
        {
            if(!unadmittedSelection_&&!originalObjectTemplateMethod(property))
                throw OriginalConsoleError("Unknown object or method!");
            return {AiStartupCommandStatus::Unsupported,"Unsupported ObjectTemplate command: "+c.name};
        }
        demand(!unadmittedSelection_&&bool(active_),"ObjectTemplate setter needs an admitted active template");auto& value=*active_;
        if(setter=="drag"||setter=="dragoffset"||setter=="mass"||setter=="centerofmassoffset"||setter=="inertiamodifier"){
            demand(simple(value),"Physics property requires original SimpleObjectTemplate implementation");count(1);
            if(setter=="drag")value.simplePhysics.drag=number(args[0]);
            else if(setter=="mass")value.simplePhysics.mass=number(args[0]);
            else if(setter=="dragoffset")value.simplePhysics.dragOffset=originalConsoleVector3(args[0]);
            else if(setter=="centerofmassoffset")value.simplePhysics.centerOfMassOffset=originalConsoleVector3(args[0]);
            else value.simplePhysics.inertiaModifier=originalConsoleVector3(args[0]);
        }
        else if(setter=="loadsoundscript"){
            count(1);demand(bool(value.sound),"Missing actual sound-template owner");
            value.soundScriptCommands.push_back(c.source);
            value.sound->load(args[0],soundScripts);
        }
        else if(child){
            if(setter=="addtemplate"){
                ObjectTemplateChild added;added.name=args[0];added.source=c.source;value.children.push_back(std::move(added));activeMember_=int(value.children.size()-1);
            }else if(setter=="setactivetemplate"){
                const int index=integer(args[0]);if(index>=0&&size_t(index)<value.children.size())activeMember_=index;
            }else if(setter=="setposition"||setter=="setrotation"){
                if(auto member=originalTemplateChildTransformValue(args,activeMember_,value.children.size())){
                    auto& child=value.children[member->first];
                    if(setter=="setposition")child.relative.columns[3].xyz=member->second;
                    else child.relative=placementTransform(child.relative.columns[3].xyz,member->second);
                    child.propertySources[setter]=c.source;
                }
            }else{
                const int index=args.size()==2?integer(args[1]):activeMember_;
                const int variants=integer(args[0]);
                if(index>=0&&size_t(index)<value.children.size()){
                    auto& target=value.children[size_t(index)];
                    target.variantCount=variants;
                    target.propertySources[setter]=c.source;
                }
            }
        }else if(setter=="networkableinfo"){count(1);value.networkableInfo=args[0];}
        else if(setter=="geometry"){
            count(1);value.geometryName=args[0];
            if(value.projectile){demand(bool(projectileGeometryLookup),"Projectile geometry requires actual template lookup");projectileGeometryLookup(args[0]);}
        }
        else if(setter=="aitemplate"){count(1);value.aiTemplateName=args[0];}
        else if(setter=="lodselector"){count(1);demand(value.templateClass==0x94a7,"Original LodObjectTemplate setter requires LodObject implementation");value.lodSelectorName=args[0];}
        else if(setter=="grip"){count(1);value.permanentGrip=static_cast<uint8_t>(integer(args[0]));}
        else if(setter=="addtocollisiongroup"){count(1);value.collisionGroups|=unsignedInteger(args[0]);}
        else if(setter=="saveinseparatefile"){count(1);value.baseFlags=(value.baseFlags&~1u)|(boolean(args[0])?1u:0u);}
        else if(setter=="destroyed"){count(1);value.destroyed=boolean(args[0]);}
        else if(setter=="isportalpassing"){count(1);value.portalPassing.enabled=boolean(args[0]);}
        else if(setter=="portalpassingposition"){count(1);value.portalPassing.coordinate=originalConsoleVector3(args[0]);}
        else if(setter=="attachtolistener"){count(1);demand(bool(value.sound),"Missing actual sound-template owner");value.sound->attachToListener=boolean(args[0]);}
        else{count(1);const bool enabled=boolean(args[0]);if(setter=="hasarmor")value.hasArmor=enabled;
            else{const uint32_t bit=setter=="hasmobilephysics"?1u:setter=="hascollisionphysics"?2u:setter=="hasresponsephysics"?4u:setter=="haspointphysics"?8u:setter=="hasdynamicshadow"?0x20u:0x40u;
                value.simplePhysicsFlags=(value.simplePhysicsFlags&~bit)|(enabled?bit:0);}}
        value.propertySources[setter]=c.source;return {AiStartupCommandStatus::Applied,{}};
    }catch(const OriginalConsoleError&){throw;}
    catch(const OriginalConsoleRejectedCommand& error){throw OriginalConsoleError(error.what());}
    catch(const std::exception& error){return {AiStartupCommandStatus::Rejected,error.what()};}
}
}
