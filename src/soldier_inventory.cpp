// SPDX-License-Identifier: GPL-3.0-or-later
#include "soldier_inventory.hpp"
#include "object_kit151.hpp"
#include "template_child_transform.hpp"
#include "soldier_kit_world.hpp"
#include "soldier_kit_geometry.hpp"
#include "level_object_scripts.hpp"
#include <algorithm>
#include <set>
#include <sstream>
#include <cmath>
namespace bf {
namespace {
void require(bool ok,const std::string& reason){if(!ok)throw std::runtime_error(reason);}
struct Template {
    struct Child {std::string name;V3 position={0,0,0},rotation={0,0,0};int variants=0;};
    std::string name,type,source;size_t sourceLine=0;
    std::map<std::string,std::string> properties;
    std::vector<Child> children;
    std::shared_ptr<ActiveKitProperties> activeKit;
    int activeChild=-1;
    std::vector<std::string> icons;
};

}
static SoldierInventoryCatalog loadAuthoredInventory(Vfs&,const std::vector<std::string>&);
SoldierInventoryCatalog SoldierInventoryCatalog::load(Vfs& assets,const std::vector<std::string>& names) {
    const std::string mark=lightKit;std::vector<std::string> authored,light;
    const auto add=[&](const std::string& name){
        if(std::none_of(authored.begin(),authored.end(),[&](const auto& o){return canonical(o)==canonical(name);}))authored.push_back(name);
    };
    for(const auto& name:names){
        if(name.size()<=mark.size()||name.compare(name.size()-mark.size(),mark.size(),mark)!=0){authored.push_back(name);continue;}
        light.push_back(name);
    }
    for(const auto& name:light)add(name.substr(0,name.size()-mark.size()));
    auto out=loadAuthoredInventory(assets,authored);
    // Not every kit's first weapon is a plain knife: some are thrown, and then gone, others are rifles with a bayonet.
    const auto plain=[&](const std::string& item){
        const auto i=out.items.find(canonical(item));if(i==out.items.end())return false;
        const auto rounds=i->second.properties.find("magsize");return rounds!=i->second.properties.end()&&rounds->second=="-1";
    };
    const auto knife=[&]{
        for(const auto& [name,kit]:out.kits){(void)name;if(const auto i=kit.items.find(1);i!=kit.items.end()&&plain(i->second))return i->second;}
        return std::string{};
    };
    std::string spare=light.empty()?std::string{}:knife();
    if(!light.empty()&&spare.empty())for(const char* known:{"US_Assault","German_Assault"})try{ // the first game's
        auto more=authored;more.push_back(known);auto with=loadAuthoredInventory(assets,more);out=std::move(with);spare=knife();if(!spare.empty())break;
    }catch(const std::exception&){}
    for(const auto& name:light){
        const auto found=out.kits.find(canonical(name.substr(0,name.size()-mark.size())));if(found==out.kits.end())continue;
        auto kit=found->second;kit.name=name;
        kit.priority.erase(std::remove_if(kit.priority.begin(),kit.priority.end(),[](int slot){return slot!=1;}),kit.priority.end());
        for(auto i=kit.items.begin();i!=kit.items.end();)i=i->first!=1?kit.items.erase(i):std::next(i);
        for(auto& part:kit.kitParts)part.precedingItems=std::min(part.precedingItems,kit.priority.size());
        if(kit.weaponIcons.size()>1)kit.weaponIcons.resize(1);
        if(const auto own=kit.items.find(1);own!=kit.items.end()&&!spare.empty()&&!plain(own->second))own->second=spare;
        if(!kit.priority.empty())out.kits.insert_or_assign(canonical(name),std::move(kit));
    }
    return out;
}
static SoldierInventoryCatalog loadAuthoredInventory(Vfs& assets,const std::vector<std::string>& names) {
    SoldierInventoryCatalog out;std::map<std::string,Template> templates;
    std::string active;std::map<std::string,std::string> kitArguments;
    auto warning=[&](const AiStartupSource& source,const std::string& message){
        out.consoleWarnings.push_back(source.file+":"+std::to_string(source.line)+": "+message);
    };
    AiStartupConsole console([&](const std::string& path)->std::optional<std::string>{
        if(!assets.contains(path))return {};return assets.text(path);
    },[&](const AiStartupCommand& command)->AiStartupCommandResult{
        const auto key=canonical(command.name);const auto& args=command.args;
        if(key=="objecttemplate.create") {
            require(args.size()==2,"ObjectTemplate.create requires class and name");
            const auto name=canonical(args[1]);
            // ObjectTemplateManager0x18e78c..18e7a4: duplicate create clears
            // active and preserves the first object, even across class names.
            if(auto previous=templates.find(name);previous!=templates.end()) {
                active.clear();warning(command.source,"ObjectTemplate already exists: "+args[1]+"; retaining "+
                    previous->second.source+":"+std::to_string(previous->second.sourceLine)+" and clearing active template");
            }else {
                Template value;value.name=args[1];value.type=canonical(args[0]);value.source=command.source.file;
                if(value.type=="activekitpart")value.activeKit=std::make_shared<ActiveKitProperties>();
                value.sourceLine=command.source.line;active=name;templates.emplace(name,std::move(value));
            }
        }else if(key=="objecttemplate.active") {
            require(args.size()==1,"ObjectTemplate.active requires a name");
            active=canonical(args[0]);if(!templates.count(active)){
                warning(command.source,"ObjectTemplate does not exist: "+args[0]+"; clearing active template");active.clear();
            }
        }else if(key.rfind("objecttemplate.",0)==0&&!active.empty()) {
            auto& t=templates.at(active);const auto property=key.substr(15);
            if(t.activeKit&&applyActiveKitProperty(*t.activeKit,property,args,kitArguments))return {AiStartupCommandStatus::Applied,{}};
            std::string value;for(const auto& arg:args){if(!value.empty())value+=' ';value+=arg;}
            if(property=="addtemplate") {
                // ConsoleClass::addTemplate at 0x182f90 rejects the command
                // before changing the active child when the arity is wrong.
                if(args.size()==1){t.children.push_back({canonical(args.front())});t.activeChild=int(t.children.size())-1;}
                else warning(command.source,"addTemplate requires exactly one name");
            }
            else if(property=="setactivetemplate") {require(args.size()==1,"Bundle child index requires one argument");t.activeChild=std::stoi(args[0]);}
            else if(property=="setrandomgeometries") {
                require(args.size()==1||args.size()==2,"Bundle variant count requires an optional child index");
                const int member=args.size()==2?std::stoi(args[1]):t.activeChild;
                if(member>=0&&size_t(member)<t.children.size())t.children[size_t(member)].variants=std::stoi(args[0]);
            }
            else if(property=="addweaponicon") {require(args.size()==1,"Kit icon requires a name");t.icons.push_back(value);}
            else {
                if((t.type=="kit"||t.type=="kitpart"||t.type=="activekitpart"||t.type=="simpleobject")&&
                    (property=="setposition"||property=="setrotation"))
                    applyTemplateChildTransform(property,value,t.activeChild,t.children);
                t.properties[property]=value;
            }
        }
        return {AiStartupCommandStatus::Applied,{}};
    });
    console.readProperty=[&assets](const std::string& name){return assets.levelScriptMode.readProperty(name);};
    console.relativePaths=true;console.constant=originalAiStartupConstant;
    console.projectCommand=[&](const std::string& key){
        if(key=="include"||key=="objecttemplate.create"||key=="objecttemplate.active")return true;
        if(key.rfind("objecttemplate.",0)!=0||active.empty())return false;
        if(key=="objecttemplate.addtemplate"||key=="objecttemplate.setactivetemplate"||key=="objecttemplate.setrandomgeometries")return true;
        const auto& type=templates.at(active).type;
        if(type=="simpleobject")return key=="objecttemplate.geometry"||key=="objecttemplate.setposition"||key=="objecttemplate.setrotation";
        return type=="kit"||type=="handfirearms"||type=="kitpart"||type=="activekitpart";
    };
    // Match the original global declaration stream, not an Objects.con-only
    // scan. Init object scripts precede loadAllConFiles0x54f528; that routine
    // sorts all .con-containing file names and skips /ai/ in Conquest mode.
    runLevelObjectScripts(assets,assets.levelPrefix(),console);
    std::vector<AiObjectConEntry> files;
    for(const auto& path:assets.names())if(path.rfind("objects/",0)==0)files.push_back({path,true});
    for(const auto& path:originalAiObjectConOrder("",files,false))
        require(console.run({path}),"Cannot read Kit object declarations in "+path);
    for(const auto& diagnostic:console.diagnostics)
        (diagnostic.originalError?out.consoleWarnings:out.issues).push_back(
            diagnostic.source.file+":"+std::to_string(diagnostic.source.line)+": "+diagnostic.message);
    std::map<std::string,int> startingRounds;
    const auto shellFile=assets.levelPrefix()+"/openbf42/loose-shells-v1";
    if(assets.contains(shellFile)){
        std::istringstream row(assets.text(shellFile));int count;std::string extra;
        demand(bool(row>>count)&&count>=0&&count<=50&&!(row>>extra),"Invalid imported shell grant");
        out.startingShells=unsigned(count);
    }
    const auto looseFile=assets.levelPrefix()+"/openbf42/loose-rounds-v1";
    if(assets.contains(looseFile)){
        std::istringstream rows(assets.text(looseFile));std::string row;
        while(std::getline(rows,row)){
            if(row.empty())continue;
            std::istringstream fields(row);std::string item,extra;int rounds;
            require(bool(fields>>item>>rounds)&&rounds>=0&&!(fields>>extra)&&
                startingRounds.emplace(canonical(item),rounds).second,"Invalid loose round grant in "+looseFile);
        }
    }
    const auto equipment=assets.levelPrefix()+"/openbf42/ce-inventory-v1";
    if(assets.contains(equipment)){
        auto& eagle=out.eagle.emplace();
        std::istringstream rows(assets.text(equipment));std::string line;
        while(std::getline(rows,line)){
            std::istringstream row(line);std::string kind,extra;unsigned a,b;
            require(bool(row>>kind>>a>>b)&&!(row>>extra),"Invalid imported inventory row");
            if(kind=="ammo"){
                require((a==1||a==4||a==5)&&b<=(a==1?200u:a==4?50u:100u),"Unknown imported resource");
                eagle.startingAmmo[a]=int(b);
            }else if(kind=="weapon"){
                require(a>=1&&a<=10&&(b==1||b==4||b==5)&&eagle.slotResource.emplace(int(a),b).second,"Invalid imported weapon");
            }else if(kind=="grant"){
                require(b==1&&eagle.slotResource.count(int(a)),"Unknown starting weapon");eagle.startingWeapons.insert(int(a));
            }else throw std::runtime_error("Unknown imported equipment instruction");
        }
        const std::string defaults="objects/handweapons/common/ce-equipment.cfg";
        if(assets.contains(defaults)){
            std::istringstream fields(assets.text(defaults));std::string kind;
            unsigned id,value;
            while(fields>>kind){
                require(bool(fields>>id>>value),"Incomplete imported player constructor");
                if(kind=="ammo"){
                    require(id<eagle.startingAmmo.size()&&value<=32767,"Invalid constructor resource");
                    eagle.startingAmmo[id]+=int(value);
                }else if(kind=="knife"){
                    require(id>=1&&id<=10&&value==0,"Invalid imported melee slot");
                    eagle.slotResource.emplace(int(id),0);eagle.startingWeapons.insert(int(id));
                }else if(kind=="cost"){
                    require(eagle.slotResource.count(int(id))&&value>=1&&value<=32767,"Invalid imported firing resource");
                    eagle.roundCost.emplace(int(id),value);
                }else if(kind=="remote"){
                    require(eagle.slotResource.count(int(id))&&value==1,"Invalid imported remote charge");
                    eagle.remoteChargeSlot=id;
                }else throw std::runtime_error("Unknown imported constructor instruction");
            }
        }
    }
    out.geometryDeclarations=SoldierKitGeometryCatalog::load(assets);
    for(const auto& name:names)try {
        const auto& source=templates.at(canonical(name));require(source.type=="kit","Not a Kit template "+name);
        SoldierKitDefinition kit;kit.name=source.name;kit.source=source.source;kit.weaponIcons=source.icons;
        if(auto i=source.properties.find("aitemplate");i!=source.properties.end())kit.aiTemplate=i->second;
        if(auto i=source.properties.find("settype");i!=source.properties.end())kit.type=i->second;
        if(auto i=source.properties.find("setkitteam");i!=source.properties.end())kit.team=unsigned(std::stoul(i->second));
        if(auto i=source.properties.find("setitemtype");i!=source.properties.end())kit.itemType=std::stoi(i->second);
        kit.worldGeometry=SoldierKitWorldGeometry::load(assets,source.source,source.properties,out.geometryDeclarations);
        for(const auto* key:{"timetoliveafterdeath","settimetoliveafterdeath"})
            if(auto i=source.properties.find(key);i!=source.properties.end()){
                size_t used=0;kit.timeToLiveAfterDeath=std::stof(i->second,&used);
                require(used==i->second.size()&&std::isfinite(kit.timeToLiveAfterDeath),"Invalid Kit lifetime "+name);
            }
        for(const auto& child:source.children) {
            const int count=std::max(0,child.variants);
            const auto firstName=count?child.name+"1":child.name;
            auto first=templates.find(firstName);require(first!=templates.end(),"Missing Kit child declaration: "+firstName);
            const auto& t=first->second;
            if(t.type=="handfirearms") {
                int slot=-1;
                for(int i=0;i<std::max(1,count);++i){
                    const auto name=count?child.name+std::to_string(i+1):child.name;
                    const auto entry=templates.find(name);
                    require(entry!=templates.end()&&entry->second.type=="handfirearms","Missing or unsupported Kit weapon "+name);
                    const auto& weapon=entry->second;
                    HandWeaponDefinition item;try {item=HandWeaponDefinition::fromProperties(weapon.name,weapon.source,weapon.properties);}
                    catch(const std::exception& e){throw std::runtime_error(weapon.name+" "+weapon.source+": "+e.what());}
                    item.zoom.eagleSniper=out.eagle.has_value()&&item.zoom.useScope;
                    if(const auto grant=startingRounds.find(name);grant!=startingRounds.end())item.startingLooseRounds=grant->second;
                    std::function<void(const std::string&,unsigned)> variants=[&](const std::string& name,unsigned depth){
                        require(depth<32,"Recursive item child declarations");const auto found=templates.find(name);if(found==templates.end())return;
                        for(size_t n=0;n<found->second.children.size();++n){const auto& child=found->second.children[n];
                            if(child.variants>0){
                                require(child.variants<256,"Item child variant count exceeds native projection");
                                item.childVariants.push_back({name+"/"+std::to_string(n),child.name,unsigned(child.variants)});
                                for(int v=1;v<=child.variants;++v){const auto alternative=templates.find(child.name+std::to_string(v));
                                    require(alternative!=templates.end()&&alternative->second.children.empty(),"Missing or non-leaf item child variant");}
                            }else variants(child.name,depth+1);
                        }
                    };variants(name,0);
                    require(item.itemIndex>0&&item.itemIndex<12,"Unsupported authored item index "+weapon.name);
                    require(slot<0||slot==item.itemIndex,"Alternate Kit weapons occupy different slots: "+child.name);
                    slot=item.itemIndex;out.items[name]=std::move(item);
                }
                require(!kit.items.count(slot),"Duplicate Kit item index "+t.name);
                kit.items[slot]=firstName;
                if(count)kit.weaponVariants.emplace(slot,SoldierKitDefinition::WeaponVariants{child.name,unsigned(count)});
                kit.itemRelative[slot]=placementTransform(child.position,child.rotation);
                kit.priority.push_back(slot);
            } else if(t.type=="kitpart"||t.type=="activekitpart") {
                kit.kitParts.push_back({child.name,unsigned(count),kit.priority.size()});
                for(int index=0;index<std::max(1,count);++index) {
                    const auto name=count?child.name+std::to_string(index+1):child.name;
                    const auto entry=templates.find(name);
                    require(entry!=templates.end()&&(entry->second.type=="kitpart"||entry->second.type=="activekitpart"),
                        "Missing or unsupported worn Kit alternative "+name);
                    const auto& partSource=entry->second;
                    SoldierKitPartDefinition part;part.type=partSource.type;part.source=partSource.source;part.sourceLine=partSource.sourceLine;
                    if(auto i=partSource.properties.find("setbonename");i!=partSource.properties.end()) {
                        part.bone=canonical(i->second);
                        std::replace(part.bone.begin(),part.bone.end(),'_',' ');
                    }
                    if(auto i=partSource.properties.find("geometry");i!=partSource.properties.end())part.geometry=canonical(i->second);
                    if(auto i=partSource.properties.find("setcopylinkscount");i!=partSource.properties.end())part.copyLinksCount=std::stoi(i->second);
                    part.active=partSource.activeKit;
                    if(auto it=partSource.properties.find("overrideairmovementinhibitations");it!=partSource.properties.end())
                        part.overrideAirMovementInhibitations=it->second=="1";
                    std::set<std::string> parents;
                    std::function<void(const Template&,M4)> children=[&](const Template& parent,M4 root){
                        require(parents.insert(parent.name).second,"Recursive worn object "+parent.name);
                        for(const auto& member:parent.children){
                            require(member.variants<=0,"Unsupported nested worn variants for "+member.name);
                            auto found=templates.find(member.name);require(found!=templates.end(),"Missing worn child "+member.name);
                            const auto& decl=found->second;const auto ref=decl.properties.find("geometry");
                            const auto matrix=originalMatrixMultiply(placementTransform(member.position,member.rotation),root);
                            part.children.push_back({member.name,decl.type,ref==decl.properties.end()?"":canonical(ref->second),matrix});
                            if(decl.type=="simpleobject")children(decl,matrix);
                        }
                        parents.erase(parent.name);
                    };
                    children(partSource,matrix_identity_float4x4);
                    kit.kitPartDefinitions.emplace(name,std::move(part));
                }
            }
            else out.issues.push_back(source.source+": unsupported Kit child "+t.name+" ("+t.type+")");
        }
        out.kits[canonical(name)]=std::move(kit);
    }catch(const std::exception& e){out.issues.push_back(name+": "+e.what());}
    return out;
}
VehicleModels SoldierInventoryCatalog::weaponProjection() const {
    VehicleModels out;
    for(const auto& [key,item]:items){VehicleModel model;model.name=key;VehicleNode node;node.name=key;node.type="handfirearms";node.source=item.source;node.properties=item.properties;model.nodes.push_back(std::move(node));out.vehicles.push_back(std::move(model));}
    return out;
}
SoldierInventory::SoldierInventory(const SoldierInventoryCatalog& d,const VehicleWeaponCatalog& w,unsigned* shared,ParticleRandom* random):definitions_(d),weapons_(w),sharedRandom_(random) {if(shared)bundleOrdinal_=shared;}
SoldierInventory::~SoldierInventory(){clearItems();}
void SoldierInventory::observeItems(std::function<void(HandWeaponState&)> created,std::function<void(HandWeaponState&)> removing){
    require(items_.empty()&&!kit_,"Item lifecycle hooks must precede original Kit construction");
    require(bool(created)==bool(removing),"Incomplete item lifecycle hooks");itemCreated_=std::move(created);itemRemoving_=std::move(removing);
}
void SoldierInventory::clearItems(){
    activeParts_.clear();
    // Native component removal is tied to the owned item, never deselection or
    // drop. The observer cannot retain a freed FireArms pointer after this call.
    if(itemRemoving_)for(auto& [slot,item]:items_){(void)slot;itemRemoving_(*item);}items_.clear();
    objectOwner_=nullptr;objectKit_=nullptr;wornPartNames_.clear();
}
void SoldierInventory::constructItemObjectPoses(ObjectNode& kit){
    require(kit_&&!objectKit_,"Kit object pose construction lacks a fresh inventory");
    require(kit.templateClass==kitTemplateClass,"Item object pose requires the actual Kit object");
    for(auto& [slot,item]:items_)item->objectPose().constructInKit(kit,kit_->itemRelative.at(slot));
    objectKit_=&kit;
}
void SoldierInventory::bindItemObjectOwner(ObjectNode& soldier){
    require(objectKit_&&soldier.templateClass==0x9493,"Item object owner requires actual Kit and BFSoldier");
    require(!objectOwner_||objectOwner_==&soldier,"Held item object owner changed before dropping its Kit");
    objectOwner_=&soldier;
}
void SoldierInventory::putItemObjectsInKit(ObjectNode& kit){
    require(objectKit_==&kit,"Item object drop does not match its persistent Kit");
    for(int slot:kit_->priority)if(auto found=items_.find(slot);found!=items_.end()){
        auto& item=*found->second;require(!item.enabled(),"Kit object drop preceded item disable");
        auto& pose=item.objectPose();pose.detach();pose.attach(kit,HandWeaponObjectPose::Attachment::Kit);
    }
    objectOwner_=nullptr;
}
void SoldierInventory::constructKitItems(const std::string& name) {
    shells_=definitions_.startingShells;
    if(definitions_.eagle){eagleAmmo_=definitions_.eagle->startingAmmo;eagleWeapons_=definitions_.eagle->startingWeapons;}
    const auto& next=definitions_.kits.at(canonical(name));clearItems();selected_=-1;kit_=&next;
    // Bundle constructs each child in authored order. Item subtree variants and
    // worn variants consume the same world ordinal. Retained pickup reuses both.
    size_t part=0;
    for(size_t i=0;i<=next.priority.size();++i){
        while(part<next.kitParts.size()&&next.kitParts[part].precedingItems==i){
            const auto& worn=next.kitParts[part++];
            wornPartNames_.push_back(originalBundleVariantName(worn.base,worn.variants,*bundleOrdinal_));
            const auto def=next.kitPartDefinitions.find(wornPartNames_.back());
            if(def!=next.kitPartDefinitions.end()&&def->second.active)
                activeParts_.push_back({&def->second,ActiveKitState(*def->second.active)});
        }
        if(i==next.priority.size())break;
        const int slot=next.priority[i];auto key=next.items.at(slot);
        if(auto variants=next.weaponVariants.find(slot);variants!=next.weaponVariants.end())
            key=originalBundleVariantName(variants->second.base,variants->second.count,*bundleOrdinal_);
        if(auto weapon=weapons_.weapons.find(key);weapon!=weapons_.weapons.end()){
            auto item=std::make_unique<HandWeaponState>(definitions_.items.at(key),weapon->second,sharedRandom_);
            if(definitions_.eagle){
                auto type=definitions_.eagle->slotResource.find(slot);
                if(type!=definitions_.eagle->slotResource.end()&&type->second){
                    const auto cost=definitions_.eagle->roundCost.find(slot);
                    item->firearms().bindLooseAmmo(eagleAmmo_.at(type->second),cost==definitions_.eagle->roundCost.end()?1:cost->second);
                }
            }
            item->constructChildVariants(*bundleOrdinal_);auto* actual=item.get();items_[slot]=std::move(item);
            if(itemCreated_)itemCreated_(*actual);
        }
    }
}
std::optional<float> SoldierInventory::wornPartHeat() const {
    for(const auto& part:activeParts_)
        if(auto heat=part.state.displayedHeat(*part.definition->active))return heat;
    return {};
}
V3 SoldierInventory::updateActiveParts(uint64_t actions,uint32_t flags,const std::function<bool()>& room,bool& overrideAirMovement){
    V3 acceleration{};
    for(auto& part:activeParts_){
        const auto value=part.state.advance(*part.definition->active,actions,flags,room);
        if(simd_length_squared(value)>1.f)acceleration+=value;
        overrideAirMovement|=part.definition->overrideAirMovementInhibitations;
    }
    return acceleration;
}
void SoldierInventory::pickup(const std::string& name,double time,const std::function<uint32_t()>& resetAnimationDefaults) {
    constructKitItems(name);pickupRetained(time,0,resetAnimationDefaults);
}
void SoldierInventory::pickupRetained(double time,uint32_t lowerFlags,const std::function<uint32_t()>& resetAnimationDefaults,
    const std::function<void()>& beforeEnable) {
    require(kit_!=nullptr,"Retained pickup lacks an original Kit");
    for(const auto& [slot,item]:items_){(void)slot;require(!item->enabled(),"Retained pickup requires detached, disabled items");}
    selected_=-1;
    if(objectKit_){
        require(objectOwner_,"Actual item pickup lacks its BFSoldier object owner");
        // pickupKit removes every child before addItem/AI update/selection.
        for(int slot:kit_->priority)if(auto i=items_.find(slot);i!=items_.end()){
            auto& pose=i->second->objectPose();require(pose.parent()==objectKit_,"Actual pickup item is absent from its Kit");pose.detach();
        }
    }
    if(beforeEnable)beforeEnable();
    // pickupKit0xdc538..dc574 enables2, selects best loaded, then enables3.
    // Unsupported items retain authored slots in kit(), never shift positions.
    select(2,lowerFlags,time);
    for(int slot:kit_->priority)if((!definitions_.eagle||eagleWeapons_.count(slot))&&items_.count(slot)&&items_.at(slot)->firearms().totalAmmo()!=0){select(slot,lowerFlags,time);break;}
    // BFSoldier::pickupKit0xdc55c resets both body instances and FaceLook
    // between best-loaded selection and the final slot3 enable.
    if(resetAnimationDefaults)lowerFlags=resetAnimationDefaults();
    if(!definitions_.eagle)select(3,lowerFlags,time);
    if(objectKit_){objectKit_->setPhysicsPosition({0,0,0});objectKit_->updateFlags(1);}
    // 0xdc5dc..0xdc608 walks every carried FireArms, including an unselected AI weapon.
    for(auto& [slot,item]:items_)item->firearms().setFakeFire(false);
}
bool SoldierInventory::select(int index,uint32_t flags,double time,unsigned recoil) {
    if(definitions_.eagle&&!eagleWeapons_.count(index))return false;
    if(index==selected_||(flags&2)||!items_.count(index))return false;
    if(auto* current=selectedItem();current&&!current->canChange(recoil))return false;
    auto* target=items_.at(index).get();int linked=target->definition().linkedItem;
    if(linked>0&&items_.count(linked)&&items_.at(linked)->firearms().ammo()>0){index=linked;target=items_.at(index).get();}
    if(!target->enable(time))return false;
    if(auto* current=selectedItem()){
        if(current->objectPose().initialized())current->objectPose().detach();
        current->disable(time);
    }
    selected_=index;
    eaglePlunger_=hasEagleDetonatorSelected()&&shells()<2;
    eagleChargeModeReady_=0;
    if(target->objectPose().initialized()){
        require(objectOwner_,"Selected item lacks actual soldier object owner");
        auto& pose=target->objectPose();
        require(!pose.parent(),"Selected item was not removed from its previous parent");
        pose.attach(*objectOwner_,HandWeaponObjectPose::Attachment::Soldier);
    }
    if(selectionObserver_)selectionObserver_(index);
    return true;
}
void SoldierInventory::selectNumbered(int slot,uint32_t flags,double time,unsigned recoil) {
    require(slot>=1&&slot<=(definitions_.eagle?10:8),"Invalid numbered soldier item");
    if((flags&2)||recoil)return;
    if(const auto* current=selectedItem();current&&!current->canChange(recoil))return;
    if(slot==selected_&&hasEagleDetonatorSelected()){
        if(eagleChargeModeReady(time)&&(!eaglePlunger_||shells()>=2))selectEaglePlunger(!eaglePlunger_,time);
        return;
    }
    if(slot==selected_)if(auto* item=selectedItem();item&&item->definition().zoom.eagleSniper){
        item->zoom().set(!item->zoom().zoomed());
        return;
    }
    select(slot,flags,time,recoil);
    if(!definitions_.eagle&&slot==4&&selectedItem()&&canonical(itemName())!="exppack")select(11,flags,time,recoil);
}
bool SoldierInventory::collectEagleEquipment(unsigned resource,unsigned amount,unsigned capacity){
    if(!definitions_.eagle){
        const auto pistol=items_.find(2);
        return resource==1&&pistol!=items_.end()&&pistol->second->firearms().giveLooseRounds(amount,capacity);
    }
    const bool gasCanister=resource==5;
    bool acquired=false;
    if(resource>=16){
        const int slot=int(resource-16);
        const auto it=definitions_.eagle->slotResource.find(slot);
        if(it==definitions_.eagle->slotResource.end()||!items_.count(slot))return false;
        resource=it->second;acquired=eagleWeapons_.insert(slot).second;
        if(resource==0)return acquired;
    }
    if(resource!=1&&resource!=4&&resource!=5)return false;
    auto& pool=eagleAmmo_[resource];
    // GasAmmo tests cap < current. The other HitItem scripts test equality,
    // then add and clamp. A soldier may return with an overfull vehicle pool.
    if(gasCanister?unsigned(pool)>capacity:unsigned(pool)==capacity)return acquired;
    pool=int(std::min(unsigned(pool)+amount,capacity));
    return true;
}
bool SoldierInventory::spendEagleBullet(){
    if(definitions_.eagle){
        if(eagleAmmo_[1]<=0)return false;
        --eagleAmmo_[1];return true;
    }
    // Early local imports stored bullets on the loose-ammunition sidearm.
    const auto item=std::find_if(items_.begin(),items_.end(),[](const auto& pair){
        return pair.second->definition().startingLooseRounds.has_value();
    });
    return item!=items_.end()&&item->second->firearms().spendLooseRound();
}
bool SoldierInventory::spendShells(unsigned count){
    if(count>shells())return false;
    if(definitions_.eagle)eagleAmmo_[4]-=int(count);else shells_-=count;
    return true;
}
int SoldierInventory::cycleEagleWeapon(bool forward) const {
    if(eagleWeapons_.empty())return 0;
    if(forward){
        auto it=eagleWeapons_.upper_bound(selected_);
        return it==eagleWeapons_.end()?*eagleWeapons_.begin():*it;
    }
    auto it=eagleWeapons_.lower_bound(selected_);
    return *(it==eagleWeapons_.begin()?eagleWeapons_.rbegin():std::make_reverse_iterator(it));
}
bool SoldierInventory::selectBestLoaded(uint32_t flags,double time,unsigned recoil) {
    if(!kit_||kit_->priority.empty()||(flags&2))return false;
    // BFSoldier0xd71e8..d72bc: original Kit priority order, with first-slot
    // fallback if every available item has zero total ammunition.
    int fallback=-1;
    for(int slot:kit_->priority){
        if(definitions_.eagle&&!eagleWeapons_.count(slot))continue;
        if(fallback==-1)fallback=slot;
        if(auto i=items_.find(slot);i!=items_.end()&&i->second->firearms().totalAmmo()!=0)
            return select(slot,flags,time,recoil);
    }
    return fallback!=-1&&select(fallback,flags,time,recoil);
}
void SoldierInventory::disable(double time){for(auto& [slot,item]:items_){(void)slot;item->disable(time);}}
HandWeaponState* SoldierInventory::selectedItem(){auto i=items_.find(selected_);return i==items_.end()?nullptr:i->second.get();}
const HandWeaponState* SoldierInventory::selectedItem() const {auto i=items_.find(selected_);return i==items_.end()?nullptr:i->second.get();}
V3 SoldierInventory::handOffsetTarget() const {auto* item=selectedItem();return item?item->definition().cameraPosition:V3{0,0,0};}
std::string SoldierInventory::itemName() const {auto* item=selectedItem();return item?item->definition().name:"";}
void SoldierInventory::update(float dt,float fps,const std::function<void()>& forwardEjectMessage,const VehicleWeaponUpdateCallbacks* callbacks) {for(auto& [slot,item]:items_){(void)slot;item->update(dt,fps,forwardEjectMessage,callbacks);}}
}
