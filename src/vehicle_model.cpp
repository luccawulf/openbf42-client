// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_template_classes132.hpp"
#include "vehicle_entry_radius.hpp"
#include "object_spring151.hpp"
#include "vehicle_model.hpp"
#include "bundle_child_variant.hpp"
#include "conquest.hpp"
#include "template_mask_console.hpp"
#include "console_vector.hpp"
#include "console_reused_float.hpp"
#include "geometry_scale.hpp"
#include "template_child_transform.hpp"
#include "console_arguments.hpp"
#include "level_textures.hpp"
#include "standard_mesh_material.hpp"
#include "sound_script_path.hpp"
#include "level_object_scripts.hpp"
#include "collision_transform.hpp"
#include "collision_geometry.hpp"
#include <algorithm>
#include <functional>
#include <iostream>
#include <regex>
#include <set>
#include <sstream>
namespace bf {
bool vehicleDistanceInteriorLeaf(const VehicleDistanceRender& visual,size_t selected){
    return selected==0&&visual.levels.size()>1&&!visual.levels.front().mesh.empty()&&
        std::all_of(visual.levels.begin()+1,visual.levels.end(),[](const auto& node){return node.mesh.empty();});
}
namespace {
void demand(bool ok,const std::string& reason){if(!ok)throw std::runtime_error(reason);}
using Commands=std::vector<std::pair<std::string,std::string>>;
bool objectTemplateProperty(std::string_view key,std::string_view property){
    if(key.rfind("objecttemplate.",0)!=0)return false;
    key.remove_prefix(15);
    if(key.rfind("set",0)==0||key.rfind("get",0)==0)key.remove_prefix(3);
    return key==property;
}
Commands commands(const std::string& text,std::vector<size_t>* sourceLines=nullptr) {
    Commands out;std::istringstream in(text);std::string line;bool block=false;size_t lineNumber=0;
    while(std::getline(in,line)) {
        ++lineNumber;
        std::istringstream ls(line);std::string key,args;ls>>key;key=canonical(key);
        if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}
        if(block||key.empty()||key=="rem")continue;
        std::getline(ls,args);auto first=args.find_first_not_of(" \t\r");
        if(first==std::string::npos){if(key!="objecttemplate.setsoldierexitlocation")continue;args.clear();}
        else args=args.substr(first,args.find_last_not_of(" \t\r")-first+1);
        if(key=="objecttemplate.addtemplate"){
            auto words=originalConsoleArguments(args);if(words.size()!=1)continue;
            args=std::move(words.front());
        }else if(key!="objecttemplate.setposition"&&key!="objecttemplate.setsoldierexitlocation"&&
            !objectTemplateProperty(key,"crosshairicon")&&!objectTemplateProperty(key,"altsoldierexitposition")&&
            args.size()>1&&args.front()=='"'&&args.back()=='"')args=args.substr(1,args.size()-2);
        out.emplace_back(key,args);
        if(sourceLines)sourceLines->push_back(lineNumber);
    }return out;
}
V3 vec(std::string text) {
    std::replace(text.begin(),text.end(),'/',' ');std::istringstream in(text);float x,y,z;std::string rest;
    demand(bool(in>>x>>y>>z)&&!(in>>rest)&&std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z),"Invalid vehicle vector: "+text);return {x,y,z};
}
bool isRotationalTemplate(const std::string& type) {
    return type=="rotationalbundle"||type=="landinggear"||type=="engine"||type=="wing"||type=="floatingbundle";
}
std::optional<V3> rotationMaximum(const std::string& argument) {
    // ConsoleClass187::setArgFromString0x185228 reuses one float. A failed
    // FIRST read leaves it unwritten; the original nevertheless sets all axes.
    // Explicit compatibility repair: ignore that assignment as a whole, keeping
    // the preceding maximum (or RotationalBundleTemplate's zero default).
    std::istringstream input(argument);input.imbue(std::locale::classic());float first;
    if(!(input>>first))return {};
    const auto axes=originalConsoleReusedFloatComponents<3>(argument,"maxRotation");
    return V3{axes[0],axes[1],axes[2]};
}
struct Object {std::map<int,std::string> teamGeometry;std::string type,geometry,source,authoredName;std::vector<Placement> children;std::vector<std::string> muzzlePositions;std::map<size_t,int> childVariants;std::map<std::string,std::string> properties;std::map<size_t,std::string> invalidChildren;std::vector<std::string> soundScripts;std::vector<size_t> animationBoneChildren;std::vector<int> pcoPositionIds;uint32_t collisionGroups=0,seatFlags=0;std::optional<SupplyDepotDefinition> supply;std::optional<ObjectSpawnerDefinition> spawner;std::vector<SkeletonIKDeclaration> skeletonIK;size_t sourceLine=0;};
struct Geometry {std::string type,file;V3 scale={1,1,1};std::string skin,authoredFile;};
struct Catalog {
    int activeMember=-1;
    std::vector<std::string> consoleWarnings;
    std::set<std::string> armorEffectResources;
    std::map<std::string,OriginalConsoleBoolArgument> templateBoolArguments;
    std::map<std::string,std::string> templateStringArguments;
    TemplateMaskConsole symbols;
    explicit Catalog(Vfs& assets):symbols(assets){}
    std::map<std::string,Object> objects;std::map<std::string,Geometry> geometries;
    std::map<std::string,std::string> invalid;
    std::map<std::string,uint32_t> selectors;
    std::map<std::string,size_t> selectorDistances;
    std::map<std::string,std::vector<float>> selectorDistanceValues;
    std::map<std::string,std::string> selectorPaths;
    std::map<std::string,std::vector<float>> selectorComparisons;
    std::set<std::string> destroyedSelectors;
    struct Active {std::string object,geometry,selector;};
    void read(const std::string& source,const std::string& text) {
        TemplateMaskConsole::Scope scope(symbols);
        Active active;std::vector<size_t> lines;
        const auto parsed=commands(text,&lines);
        apply(source,active,parsed,lines);
    }
    void apply(const std::string& source,Active& active,const Commands& parsed,const std::vector<size_t>& lines) {
        auto& [object,geometry,selector]=active;
        size_t commandIndex=0;
        for(const auto& [key,sourceArgs]:parsed) {
            auto args=sourceArgs;
            const auto sourceLine=lines[commandIndex++];
            try {
            if(key=="const"||key=="objecttemplate.seatflags"||key=="objecttemplate.addtocollisiongroup"){
                auto mask=symbols.execute({source,sourceLine},key,args,!object.empty(),consoleWarnings);
                if(!mask)continue;
                auto& current=objects[object];
                if(key=="objecttemplate.seatflags")current.seatFlags|=mask->bits;
                else current.collisionGroups|=mask->bits;
                current.properties[key.substr(15)]=mask->text;
                continue;
            }
            if(key=="lodselectortemplate.create") {
                std::istringstream in(args);std::string type,name;in>>type>>name;type=canonical(type);
                selector=canonical(name);selectors[selector]=originalLodSelectorClass(type);
                selectorDistances[selector]=0;selectorDistanceValues[selector].clear();selectorPaths[selector].clear();selectorComparisons[selector].clear();destroyedSelectors.erase(selector);
            }else if(key=="lodselectortemplate.addloddistance"&&!selector.empty()) {
                ++selectorDistances[selector];auto& distances=selectorDistanceValues[selector];float d=std::stof(args);
                demand(std::isfinite(d),"Nonfinite authored LOD distance");distances.insert(std::upper_bound(distances.begin(),distances.end(),d),d);
            }else if((key=="lodselectortemplate.setpath"||key=="lodselectortemplate.path")&&!selector.empty())selectorPaths[selector]=args;
            else if(key=="lodselectortemplate.addlodcomparison"&&!selector.empty())selectorComparisons[selector].push_back(std::stof(args));
            else if(key=="lodselectortemplate.hasdestroyedlod"&&!selector.empty()) {
                if(args=="1")destroyedSelectors.insert(selector);else destroyedSelectors.erase(selector);
            }else if(key=="objecttemplate.create") {
                std::istringstream in(args);std::string type;in>>type>>object;const auto authoredName=object;object=canonical(object);
                // ObjectTemplateManager::create0x18ec80 clears active on a
                // duplicate; it never replaces the existing name/class.
                if(objects.count(object)){
                    consoleWarnings.push_back(source+":"+std::to_string(sourceLine)+": duplicate object template "+object+"; retaining original declaration");
                    object.clear();continue;
                }
                Object declaration;declaration.authoredName=authoredName;declaration.type=canonical(type);declaration.source=source;declaration.sourceLine=sourceLine;
                objects[object]=std::move(declaration);
                if(canonical(type)=="supplydepot")objects[object].supply.emplace();
                if(canonical(type)=="objectspawner")objects[object].spawner.emplace();
            }else if(key=="objecttemplate.active"){
                object=canonical(args);if(!objects.count(object))object.clear();
            }
            else if(key=="geometrytemplate.create") {
                std::istringstream in(args);std::string type;in>>type>>geometry;geometry=canonical(geometry);
                if(geometries.count(geometry)){geometry.clear();continue;}
                geometries[geometry]={canonical(type),"",{1,1,1},"",""};
            }else if(key=="geometrytemplate.active"){
                geometry=canonical(args);if(!geometries.count(geometry))geometry.clear();
            }
            else if(key=="geometrytemplate.file"&&!geometry.empty()&&!args.empty()){
                geometries[geometry].authoredFile=args;geometries[geometry].file=canonical(args);
            }
            else if(key=="geometrytemplate.scale"&&!geometry.empty())geometries[geometry].scale=originalGeometryTemplateScale(args);
            else if(key=="geometrytemplate.setskin"&&!geometry.empty())geometries[geometry].skin=canonical(args);
            else if(key.rfind("objecttemplate.",0)==0&&!object.empty()) {
                auto& o=objects[object];auto property=key.substr(15);
                if(property=="setmaterial")property="material";
                if(o.type=="spring"&&(property=="strength"||property=="setstrength"||property=="getstrength"||
                    property=="damping"||property=="setdamping"||property=="getdamping")){
                    // These retail console names all address two SpringTemplate
                    // fields. Preserve write order if a mod mixes spellings.
                    const auto words=originalConsoleArguments(args);
                    originalConsoleArgumentCount(words.size(),0,1);
                    if(!words.empty())o.properties[property.find("strength")!=std::string::npos?"setstrength":"setdamping"]=words.front();
                    continue;
                }
                // Module_World registration0x170e08/0x170e0c requires one
                // argument. An empty setter reports an arity error and leaves
                // the prior/default ID intact, rather than storing empty text.
                if(o.type=="spawnpoint"&&property=="setspawnid")
                    originalConsoleArgumentCount(originalConsoleArguments(args).size(),1,1);
                if(property=="addarmoreffect"){
                    const auto words=originalConsoleArguments(args);
                    if(words.size()>=2&&canonical(words[1])!="none")armorEffectResources.insert(canonical(words[1]));
                }
                if(property=="createinvisible"){
                    if(!args.empty())o.properties[property]=templateBoolArguments[property].extract(args)?"1":"0";
                    continue;
                }
                if(o.supply)o.supply->command(property,args);
                if(o.spawner){
                    if(property=="spawndelayatstart"||property=="holdobject"||property=="teamonvehicle")
                        args=templateBoolArguments[property].extract(args)?"1":"0";
                    o.spawner->command(property,args);
                    if(property=="objecttemplate"||property=="setobjecttemplate")continue;
                }
                // Both console spellings occur in the supplied vehicle data.
                // Preserve execution order when a template writes either form.
                if(property=="sethascollisionphysics"||property=="sethasresponsephysics"||
                        property=="sethasmobilephysics"||property=="sethaspointphysics")property=property.substr(3);
                if(o.type=="firearms"&&property=="addfirearmsposition"){
                    const auto words=originalConsoleArguments(args);
                    originalConsoleArgumentCount(words.size(),2,2);
                    o.muzzlePositions.push_back(words[0]);continue;
                }
                if(o.type=="firearms"&&(property=="visibledummyprojectiletemplate"||property=="setvisibledummyprojectiletemplate")){
                    const auto words=originalConsoleArguments(args);
                    originalConsoleArgumentCount(words.size(),0,1);
                    if(!words.empty())o.properties["visibledummyprojectiletemplate"]=canonical(words[0]);
                    continue;
                }
                // Retail setter ignores its argument and restores the ordinary
                // 10-second lifetime / 8-second fade start (0x19c45c).
                if(property=="sinkintolandafterdeathspeed"){o.properties["timetoliveafterdeath"]="10";o.properties["timetostartfadeafterdeath"]="8";o.properties["fadeattimetoliveafterdeath"]="1";}
                if(o.type=="playercontrolobject"&&(property=="vehiclefov"||property=="setvehiclefov"||property=="getvehiclefov")){
                    auto words=originalConsoleArguments(args);
                    originalConsoleArgumentCount(words.size(),0,1);
                    if(!words.empty())o.properties["vehiclefov"]=words.front();
                    continue;
                }
                if(o.type=="playercontrolobject"&&objectTemplateProperty(key,"crosshairicon")){
                    const auto words=originalConsoleArguments(args);
                    originalConsoleArgumentCount(words.size(),0,1);
                    if(!words.empty())o.properties["setcrosshairicon"]=originalRetainedConsoleWord(templateStringArguments,"pco.crosshairicon",words.front());
                    continue;
                }
                if(property=="setpcoid"||property=="setcameraid"||property=="setsaveinseparatefile")property=property.substr(3);
                if((property=="lesseryawatspeed"||property=="setlesseryawatspeed")&&
                        (isRotationalTemplate(o.type)||o.type=="camera")){
                    // RotationalBundleTemplate::setLesserYawAtSpeed0x199b24
                    // writes the threshold and enabled byte ONLY for >0.
                    // A later zero/negative assignment retains the prior value.
                    size_t used=0;const float value=std::stof(args,&used);
                    demand(used==args.size()&&std::isfinite(value),"Invalid lesserYawAtSpeed argument");
                    if(value<=0)continue;
                    property="setlesseryawatspeed";
                }
                if(property=="setmaxrotation"&&isRotationalTemplate(o.type)&&!rotationMaximum(args)){
                    consoleWarnings.push_back(source+":"+std::to_string(sourceLine)+": "+object+".maxRotation: malformed first component; retaining prior/default maximum instead of original unwritten value");
                    continue;
                }
                if(property=="setsoldierexitlocation"&&o.type=="playercontrolobject"){
                    // ConsoleClass4800x104b64 requires exactly two arguments;
                    // invocation0x139654 has no one-argument/default-rotation path.
                    // Reject the whole assignment, preserving prior/default exit.
                    const auto words=originalConsoleArguments(args);
                    originalConsoleArgumentCount(words.size(),2,2);
                    o.properties[property]=words[0]+" "+words[1];continue;
                }
                if(o.type=="playercontrolobject"&&objectTemplateProperty(key,"altsoldierexitposition")){
                    const auto words=originalConsoleArguments(args);
                    originalConsoleArgumentCount(words.size(),0,1);
                    if(!words.empty())o.properties["altsoldierexitposition"]=words.front();
                    continue;
                }
                if(property=="loadsoundscript")o.soundScripts.push_back(originalSoundScriptPath(source,args));
                if(property=="addpcoposid"){size_t end;int id=std::stoi(args,&end);demand(end==args.size(),"Invalid PCO position ID");o.pcoPositionIds.push_back(id);}
                else if(property=="setteamgeometry") {std::istringstream in(args);int team;std::string geometry;demand(bool(in>>team>>geometry),"Invalid control-point team geometry");o.teamGeometry[team]=canonical(geometry);}
                else if(property=="geometry"||property=="setgeometry") {
                    // ConsoleObjects::getConsoleObject0x3917b8 strips the set
                    // prefix for writable properties. Both spellings call
                    // SimpleObjectTemplate::setGeometry0x8073a0 in script order.
                    const auto words=originalConsoleArguments(args);
                    originalConsoleArgumentCount(words.size(),0,1);
                    if(!words.empty())o.geometry=canonical(words.front());
                }
                else if(property=="addtemplate"){o.children.push_back({canonical(args)});activeMember=int(o.children.size())-1;}
                else if(property=="setactivetemplate"||property=="setrandomgeometries") {
                    const auto words=originalConsoleArguments(args);
                    originalConsoleArgumentCount(words.size(),1,property=="setactivetemplate"?1:2);
                    const auto integer=[](const std::string& text){int value;std::istringstream in(text);in.imbue(std::locale::classic());demand(bool(in>>value),"Unresolved child variant/member integer: "+text);return value;};
                    const int value=integer(words[0]);
                    const int member=property=="setactivetemplate"?value:words.size()==2?integer(words[1]):activeMember;
                    if(member>=0&&size_t(member)<o.children.size()) {
                        if(property=="setactivetemplate")activeMember=member;
                        else o.childVariants[size_t(member)]=value;
                    }
                }
                else if(property=="addskeletonik") {
                    // The validator at 0x121690 calls getActiveTemplate's
                    // queryImplementation(CID_AnimatedBundleTemplate). These
                    // four registered classes expose that implementation.
                    if(o.type!="animatedbundle"&&o.type!="controlpoint"&&o.type!="firearms"&&o.type!="handfirearms"){
                        if(originalObjectTemplateClass132(o.type))
                            throw OriginalConsoleRejectedCommand("Active template does not support AnimatedBundle skeleton IK");
                        throw std::runtime_error("Unrecovered IK template class: "+o.type);
                    }
                    std::istringstream values(args);std::string bone,position,rotation,extra;
                    demand(bool(values>>bone>>position>>rotation)&&!(values>>extra),"Invalid skeleton IK declaration");
                    std::replace(bone.begin(),bone.end(),'_',' ');
                    o.skeletonIK.push_back({bone,vec(position),vec(rotation),int(o.children.size())-1,{},source,sourceLine});
                }
                else if(property=="useasbone"){demand(!o.children.empty(),"Bone marker has no child");o.animationBoneChildren.push_back(o.children.size()-1);}
                else if(property=="setposition"||property=="setrotation"){
                    applyTemplateChildTransform(property,args,activeMember,o.children);
                }
                else if(property!="setobjecttemplate")o.properties[property]=args;
            }
            }catch(const OriginalConsoleRejectedCommand& e){
                consoleWarnings.push_back(source+":"+std::to_string(sourceLine)+": "+key+": "+e.what());
            }catch(const std::exception& e){
                auto reason=source+":"+std::to_string(sourceLine)+": "+e.what();
                if((key=="objecttemplate.setposition"||key=="objecttemplate.setrotation")&&!objects[object].children.empty())objects[object].invalidChildren[objects[object].children.size()-1]=reason;
                else invalid[object.empty()?geometry:object]=reason;
            }
        }
    }
};
void readLevelObjects(Catalog& catalog,Vfs& assets,const std::string& prefix){
    Catalog::Active active;
    AiStartupConsole console([&](const std::string& path)->std::optional<std::string>{
        if(!assets.contains(path))return {};
        return assets.text(path);
    },[&](const AiStartupCommand& command){
        const auto key=canonical(command.name);
        const auto args=levelCommandArguments(command.args);
        // Use the same argument convention as catalog.read on global files.
        const auto parsed=commands(key+" "+args);
        if(!parsed.empty())catalog.apply(originalArchivePath(command.source.file),active,parsed,{command.source.line});
        return AiStartupCommandResult{AiStartupCommandStatus::Applied,{}};
    });
    console.relativePaths=true;console.constant=originalAiStartupConstant;
    console.retainExternalConstantNames=true;
    console.readProperty=[&](const std::string& key){return assets.levelScriptMode.readProperty(key);};
    console.projectCommand=[](const std::string& key){
        return key.rfind("objecttemplate.",0)==0||key.rfind("geometrytemplate.",0)==0||key.rfind("lodselectortemplate.",0)==0;
    };
    runLevelObjectScripts(assets,prefix,console);
    for(const auto& diagnostic:console.diagnostics){
        const auto message=diagnostic.source.file+":"+std::to_string(diagnostic.source.line)+": "+diagnostic.message;
        if(!diagnostic.originalError)throw std::runtime_error(message);
        catalog.consoleWarnings.push_back(message);
    }
}
std::string vehicleMeshPath(Vfs& v,const std::string& prefix,std::string file){
    if(file.rfind("standardmesh/",0)!=0)file="standardmesh/"+file;
    if(std::filesystem::path(file).extension()!=".sm")file+=".sm";
    return resolveLevelFile(v,prefix,file);
}
Mesh mesh(Vfs& v,const std::string& path,bool partial,const LevelTexturePaths& levelTextures={}) {
    // StandardMesh copies authored UV words verbatim, including unused NaNs
    // in retail vehicle consoles. Position, normal and index validation still
    // belongs to the shared decoder; the explicit partial projection may omit faces.
    const auto geometry=resolveLevelFile(v,v.levelPrefix(),path);
    auto result=decodeStandardMesh(v.read(geometry),partial,NonfiniteMeshUv::PreserveOriginal);
    const auto rs=standardMeshMaterialPath(v,v.levelPrefix(),
        resolveLevelFile(v,v.levelPrefix(),path.substr(0,path.size()-3)+".rs"));
    demand(v.contains(rs),"Vehicle material script missing: "+rs);
    applyStandardMeshMaterialScript(result,v,levelTextures,v.text(rs));
    return result;
}
}
VehicleModel materializeVehicleVariants(const VehicleModel& declaration,unsigned& ordinal) {
    if(declaration.variantTrees) {
        const auto& outcomes=declaration.variantTrees->outcomes;
        demand(!outcomes.empty(),"Empty vehicle child tree alternatives");
        originalBundleVariantName("",unsigned(outcomes.size()),ordinal);
        const auto& selected=outcomes.at(ordinal-1);
        ordinal=selected.finalOrdinal;
        auto model=selected.model;
        model.world=declaration.world;model.team=declaration.team;
        model.spawner=declaration.spawner;model.spawnPlacement=declaration.spawnPlacement;
        return model;
    }
    VehicleModel model=declaration;
    for(const auto& variants:declaration.leafVariants) {
        demand(!variants.alternatives.empty(),"Empty vehicle child variant declaration");
        const auto name=originalBundleVariantName(variants.baseName,unsigned(variants.alternatives.size()),ordinal);
        const auto& selected=variants.alternatives.at(ordinal-1);
        demand(selected.name==name,"Vehicle child variant ordinal/name mismatch");
        auto& slot=model.nodes.at(variants.node);const auto previous=slot;slot=selected;
        slot.parent=previous.parent;slot.relative=previous.relative;slot.model=previous.model;slot.authoredChildIndex=previous.authoredChildIndex;
        slot.seatedUntilExit=previous.seatedUntilExit;
        slot.seatedMesh=previous.seatedMesh;slot.seatedAlternative=previous.seatedAlternative;slot.seatedRelative=previous.seatedRelative;slot.seatedScale=previous.seatedScale;
    }
    return model;
}
VehicleModelIndex::VehicleModelIndex(const VehicleModel& model):entries(model.nodes.size()) {
    std::vector<std::vector<size_t>> children(entries.size());
    for(size_t i=0;i<entries.size();++i) {
        const auto& node=model.nodes[i];auto& entry=entries[i];
        demand(i==0?node.parent==-1:node.parent>=0&&size_t(node.parent)<i,"Vehicle model index requires one parent-first tree");
        if(node.parent>=0) {
            const auto parent=size_t(node.parent);children[parent].push_back(i);
            entry.owner=entries[parent].owner;
            entry.seatedUntilExitAncestor=entries[parent].seatedUntilExitAncestor||model.nodes[parent].seatedUntilExit;
            entry.seatedAncestor=entries[parent].seatedAncestor||model.nodes[parent].seatedAlternative||!model.nodes[parent].seatedMesh.empty();
        }
        if(node.type=="playercontrolobject")entry.owner=i;
    }
    // DFS intervals support interleaved parent-first input, not just contiguous
    // subtrees. The stack avoids a depth limit and never reorders runtime nodes.
    std::vector<std::pair<size_t,bool>> pending;if(!entries.empty())pending.push_back({0,false});size_t clock=0;
    while(!pending.empty()) {
        auto [i,leaving]=pending.back();pending.pop_back();
        if(leaving){entries[i].end=clock;continue;}
        entries[i].begin=clock++;pending.push_back({i,true});
        for(auto child=children[i].rbegin();child!=children[i].rend();++child)pending.push_back({*child,false});
    }
}
float VehicleNode::scalar(const std::string& key) const {
    if(type=="spring"&&(key=="setstrength"||key=="setdamping")&&!properties.count(key)){
        const ObjectSpringTemplate151 defaults;
        return key=="setstrength"?defaults.strength:defaults.damping;
    }
    if(type=="entrypoint"&&key=="setentryradius"){
        const auto authored=properties.find(key);
        return authored==properties.end()?originalEntryRadiusDefault:originalEntryRadiusArgument(authored->second);
    }
    const auto authored=properties.find(key);
    if(authored==properties.end())
        throw std::runtime_error(source+":"+std::to_string(sourceLine)+": "+name+" requires "+key);
    const auto& value=authored->second;size_t used;float result=std::stof(value,&used);
    demand(used==value.size()&&std::isfinite(result),"Invalid vehicle scalar: "+key);return result;
}
Mesh loadVehicleMesh(Vfs& assets,const std::string& path,bool partial){return mesh(assets,path,partial,LevelTexturePaths(assets,assets.levelPrefix()));}
V3 defaultShaderSolidColor(const std::string& script) {
    V3 out={0,0,0}; // ShaderManager constructor230d80..8c.
    for(const auto& [key,value]:commands(script))if(key=="shadermanager.setdefaultshadersolidcolor") {
        const auto raw=vec(value);
        for(unsigned axis=0;axis<3;++axis) {
            demand(raw[axis]>=0&&raw[axis]<=1,"Unrecovered out-of-range default shader color");
            out[axis]=float(uint8_t(int(double(raw[axis])*255.0)))/255.0f;
        }
    }
    return out;
}
V3 VehicleNode::vector(const std::string& key) const {
    try{
        if(key=="setmaxrotation"&&isRotationalTemplate(type)){
            if(!properties.count(key))return {0,0,0}; // Constructor0x198d2c..34.
            const auto value=rotationMaximum(properties.at(key));
            demand(bool(value),"Unwritten original maxRotation input outside catalog repair");return *value;
        }
        if(isRotationalTemplate(type)&&(key=="setminrotation"||key=="setpivotposition"||
            key=="setmaxspeed"||key=="setacceleration"||key=="setcontinousrotationspeed")){
            // Rotational template converters 0x184d80/1856d0/185b78/186020/
            // 1864c8 reuse one float, just like maxRotation. A shortened
            // value retains the last component; this is not zero padding.
            const auto axes=originalConsoleReusedFloatComponents<3>(properties.at(key),key);
            return {axes[0],axes[1],axes[2]};
        }
        return vec(properties.at(key));
    }
    catch(const std::exception& error){throw std::runtime_error(source+":"+std::to_string(sourceLine)+": "+name+"."+key+": "+error.what());}
}
size_t VehicleModel::find(const std::string& name) const {
    for(size_t i=0;i<nodes.size();++i)if(nodes[i].name==canonical(name))return i;
    throw std::runtime_error("Vehicle child not found: "+name);
}
void VehicleModel::updateTransforms() {
    for(size_t i=0;i<nodes.size();++i){auto& n=nodes[i];demand(n.parent<int(i),"Vehicle hierarchy is not parent-first");n.model=n.parent<0?n.relative:originalMatrixMultiply(n.relative,nodes[n.parent].model);}
    for(auto& alternative:destroyedRender)for(size_t i=0;i<alternative.nodes.size();++i) {
        auto& n=alternative.nodes[i];demand(n.parent<int(i),"Destroyed vehicle hierarchy is not parent-first");
        n.model=originalMatrixMultiply(n.relative,n.parent<0?nodes.at(alternative.lodNode).model:alternative.nodes.at(n.parent).model);
    }
}
VehicleModels VehicleModels::load(Vfs& assets,const std::string& prefix) {
    return load(assets,prefix,"conquest");
}
VehicleModels VehicleModels::load(Vfs& assets,const std::string& prefix,const std::string& modeDirectory) {
    return load(assets,prefix,modeDirectory,ConquestCatalog{});
}
VehicleModels VehicleModels::load(Vfs& assets,const std::string& prefix,const std::string& modeDirectory,const ConquestCatalog& initialMode,bool hosting) {
    Catalog catalog(assets);
    readLevelObjects(catalog,assets,prefix);
    const LevelTexturePaths levelTextures(assets,prefix);
    for(const auto& name:assets.names()) {
        if(name.rfind("objects/",0)!=0||name.find("/ai/")!=std::string::npos)continue;
        auto file=name.substr(name.find_last_of('/')+1);
        // Retain effect declarations through the same catalogue interpreter so
        // an engine LOD can identify its EffectBundle leaf. Runtime particle
        // definitions remain owned by ParticleEffects.
        if(file=="objects.con"||file=="physics.con"||file=="weapons.con"||file=="geometries.con"||file=="effects.con")catalog.read(name,assets.text(name));
    }
    const auto directory=(std::filesystem::path(prefix)/modeDirectory).generic_string();
    auto spawners=directory+"/objectspawntemplates.con",spawns=directory+"/objectspawns.con";
    demand(!hosting||(assets.contains(spawners)&&assets.contains(spawns)),"Vehicle models require original spawn data in "+directory);
    if(hosting)catalog.read(spawners,assets.text(spawners));
    const auto controlTemplates=directory+"/controlpointtemplates.con";
    if(hosting&&assets.contains(controlTemplates))catalog.read(controlTemplates,assets.text(controlTemplates));
    struct Spawn {Placement pose;unsigned team=0;int groupId=-1;};std::vector<Spawn> placements;
    // The original mode script's host branch creates these placements. A
    // remote client waits for server CreateObject events instead.
    for(const auto& [key,args]:commands(hosting?assets.text(spawns):std::string{})) {
        if(key=="object.create")placements.push_back({{canonical(args)},0});
        else if(!placements.empty()) {
            if(key=="object.absoluteposition")placements.back().pose.position=originalConsoleVector3(args);
            else if(key=="object.rotation")placements.back().pose.rotation=originalConsoleVector3(args);
            else if(key=="object.setteam")placements.back().team=unsigned(std::stoul(args));
            else if(key=="object.setosid")placements.back().groupId=std::stoi(args);
        }
    }
    VehicleModels out;out.consoleWarnings=catalog.consoleWarnings;
    const auto hullFile=prefix+"/openbf42/cehulls.con";
    if(assets.contains(hullFile)){
        out.eagleWaterMarks=assets.contains("texture/ce/ceripple.dds");
        std::istringstream rows(assets.text(hullFile));std::string line;
        while(std::getline(rows,line)){
            std::istringstream row(line);VehicleModels::ImportedHull h{};std::string name,extra;
            demand(bool(row>>name>>h.percent[0]>>h.percent[1]>>h.percent[2]>>h.surviveBullet>>h.breakApart)&&!(row>>extra)&&
                std::all_of(h.percent.begin(),h.percent.end(),[](int n){return n>=0&&n<=10000;})&&
                out.importedHulls.emplace(canonical(name),h).second,"Invalid CE hull damage table");
        }
    }
    const auto emissionsFile=prefix+"/openbf42/cehullemissions.con";
    if(assets.contains(emissionsFile)){
        std::istringstream rows(assets.text(emissionsFile));
        for(std::string line;std::getline(rows,line);){
            std::istringstream row(line);VehicleModels::ImportedHullOutlet outlet{};std::string name,extra;
            float x,y,z;
            demand(bool(row>>name>>x>>y>>z>>outlet.life>>outlet.radius>>outlet.growth>>outlet.large)&&
                   !(row>>extra)&&out.importedHulls.count(canonical(name))&&outlet.life>0&&outlet.life<=255&&
                   outlet.radius>0&&outlet.growth>=1&&std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z),
                   "Invalid CE vehicle smoke outlet");
            outlet.offset={x,y,z};
            out.importedHulls.at(canonical(name)).outlets.push_back(outlet);
        }
    }
    const auto waterDamageFile=prefix+"/openbf42/ce-water-damage";
    if(assets.contains(waterDamageFile)){
        std::istringstream in(assets.text(waterDamageFile));std::string name;
        while(in>>name){
            float depth=0;auto found=out.importedHulls.find(canonical(name));
            demand(bool(in>>depth)&&std::isfinite(depth)&&found!=out.importedHulls.end()&&
                !found->second.waterDamageDepth,"Invalid CE hull water depth");
            found->second.waterDamageDepth=depth;
        }
    }
    const auto fighterFile=prefix+"/openbf42/cefighters.con";
    if(hosting&&assets.contains(fighterFile)){
        // The original sound-bank entry schedules both the motor and its
        // looping recording. Headless vehicle simulation needs the same delay.
        std::istringstream audio(assets.text(prefix+"/openbf42/cevehicleaudio.con"));
        std::map<std::string,unsigned> delays;
        for(std::string row;std::getline(audio,row);){
            std::istringstream fields(row);std::string kind,name;unsigned delay;
            if(fields>>kind&&kind=="controller"){
                demand(bool(fields>>name>>delay)&&delay<=65535,"Invalid imported ignition delay");
                demand(delays.emplace(canonical(name),delay).second,"Duplicate imported ignition delay");
            }
        }
        std::istringstream lines(assets.text(fighterFile));
        for(std::string row;std::getline(lines,row);){
            std::istringstream fields(row);
            std::string name,extra;
            if(!(fields>>name))continue;
            std::array<std::string,7> parts;
            for(auto& part:parts){
                demand(bool(fields>>part),"Incomplete imported aircraft rig");
                part=canonical(part);
            }
            std::set<std::string> unique(parts.begin(),parts.end());
            demand(unique.size()==parts.size(),"Duplicate imported aircraft rig member");
            std::string secondPropeller;
            if(fields>>extra){
                demand(extra=="bomber"&&bool(fields>>secondPropeller)&&!(fields>>extra),"Invalid imported bomber rig");
                secondPropeller=canonical(secondPropeller);
                demand(unique.insert(secondPropeller).second,"Duplicate imported bomber propeller");
            }
            const auto key=canonical(name);
            const auto found=delays.find(key);
            demand(found!=delays.end(),"Missing imported fighter ignition bank");
            demand(out.importedFighterParts.emplace(key,VehicleModels::ImportedFighterRig{parts,found->second,secondPropeller}).second,
                   "Duplicate imported aircraft rig");
        }
    }
    const auto helicopterFile=prefix+"/openbf42/cehelicopter.con";
    if(const auto file=prefix+"/openbf42/ceairships.con";hosting&&assets.contains(file)){
        std::istringstream names(assets.text(file));
        for(std::string name;names>>name;)demand(out.importedAirships.insert(canonical(name)).second,"Duplicate airship controller");
    }
    if(hosting&&assets.contains(helicopterFile)){
        std::istringstream rows(assets.text(helicopterFile));
        for(std::string line;std::getline(rows,line);){
            std::istringstream fields(line);
            std::string name,extra;
            if(!(fields>>name))continue;
            VehicleModels::ImportedHelicopterRig rig{};
            demand(bool(fields>>rig.delay)&&rig.delay<=65535,"Invalid helicopter ignition delay");
            for(auto& part:rig.parts){demand(bool(fields>>part),"Incomplete helicopter assembly");part=canonical(part);}
            demand(!(fields>>extra)&&std::set<std::string>(rig.parts.begin(),rig.parts.end()).size()==rig.parts.size(),
                   "Invalid helicopter assembly");
            demand(out.importedHelicopters.emplace(canonical(name),std::move(rig)).second,"Duplicate helicopter assembly");
        }
    }
    const auto truckFile=prefix+"/openbf42/cetrucks.con";
    if(hosting&&assets.contains(truckFile)){
        std::istringstream lines(assets.text(truckFile));
        for(std::string line;std::getline(lines,line);){
            std::istringstream fields(line);std::string name,extra;std::vector<std::string> wheels(4);
            if(!(fields>>name))continue;
            for(auto& wheel:wheels){demand(bool(fields>>wheel),"Incomplete map truck wheel list");wheel=canonical(wheel);}
            ce::WheelSettings settings;
            if(fields>>extra){
                demand(extra=="v2"&&bool(fields>>settings.thrustFactor>>settings.steeringNumerator>>settings.ignitionTicks)&&
                       std::isfinite(settings.thrustFactor)&&settings.thrustFactor>0&&std::isfinite(settings.steeringNumerator)&&
                       settings.steeringNumerator>0&&settings.ignitionTicks<=65535,"Invalid imported wheel controller settings");
                for(size_t i=0;i<wheels.size();++i){
                    auto& spring=settings.springs[i];
                    demand(bool(fields>>spring.flags>>spring.stiffness>>spring.damping)&&(spring.flags==6||spring.flags==14)&&
                           std::isfinite(spring.stiffness)&&spring.stiffness>0&&std::isfinite(spring.damping)&&spring.damping>=0,
                           "Invalid imported wheel suspension");
                }
                if(fields>>extra){
                    if(extra=="independentSteering")settings.independentSteering=true;
                    else if(extra=="driveLimits"){
                        demand(bool(fields>>settings.steeringLimit>>settings.reverseLimit>>extra)&&
                               settings.steeringLimit>0&&settings.steeringLimit<=1&&
                               settings.reverseLimit<0&&settings.reverseLimit>=-1&&extra=="fuelBeforeInput",
                               "Invalid imported wheel drive limits");
                        settings.fuelBeforeInput=true;
                    }else demand(false,"Unknown imported wheel steering mode");
                    demand(!(fields>>extra),"Unexpected imported wheel setting");
                }
            }
            demand(std::set<std::string>(wheels.begin(),wheels.end()).size()==4,"Invalid map truck wheels");
            out.importedWheelSettings.emplace(canonical(name),settings);
            demand(out.importedTruckWheels.emplace(canonical(name),wheels).second,"Duplicate map truck controller");
        }
    }
    const auto trackFile=prefix+"/openbf42/cetracks.con";
    std::set<std::string> passengerStations;
    const auto passengerFile=prefix+"/openbf42/cepassengerseats.con";
    if(hosting&&assets.contains(passengerFile)){
        std::istringstream stations(assets.text(passengerFile));
        for(std::string station;stations>>station;)passengerStations.insert(canonical(station));
    }
    const auto steeringFile=prefix+"/openbf42/cesteering.con";
    if(hosting&&assets.contains(steeringFile)){
        std::istringstream rows(assets.text(steeringFile));
        for(std::string row;std::getline(rows,row);){
            std::istringstream fields(row);std::string name,node,extra;unsigned count=0;
            if(!(fields>>name))continue;
            auto& settings=out.importedWheelSettings.at(canonical(name));
            demand(settings.steeringFrames.empty()&&bool(fields>>node>>count)&&count>=2&&count<=256,
                   "Invalid CE steering animation");
            settings.steeringNode=canonical(node);
            settings.steeringFrames.resize(count);
            for(auto& frame:settings.steeringFrames)for(float& v:frame)
                demand(bool(fields>>v)&&std::isfinite(v),"Invalid CE steering animation sample");
            demand(!(fields>>extra),"Unexpected CE steering animation data");
        }
    }
    if(hosting&&assets.contains(trackFile)){
        std::istringstream rows(assets.text(trackFile));
        for(std::string row;std::getline(rows,row);){
            std::string name,left,right,extra;
            std::istringstream fields(row);
            if(!(fields>>name))continue;
            ce::WheelSettings s;
            auto& track=s.tracks.emplace();
            demand(bool(fields>>left>>right>>s.thrustFactor>>track.axialDrag>>track.lateralDrag>>track.ratio>>s.ignitionTicks)&&
                   canonical(left)!=canonical(right)&&s.thrustFactor>0&&track.axialDrag>0&&track.lateralDrag>0&&
                   track.ratio>0&&std::isfinite(track.ratio)&&std::isfinite(track.axialDrag)&&std::isfinite(track.lateralDrag)&&
                   std::isfinite(s.thrustFactor)&&s.ignitionTicks<=65535,"Invalid CE tracked vehicle definition");
            if(fields>>extra)demand(extra=="beltDirection"&&bool(fields>>track.textureDirection)&&
                std::abs(track.textureDirection)==1&&!(fields>>extra),"Invalid CE belt direction");
            name=canonical(name);
            demand(out.importedTruckWheels.emplace(name,std::vector<std::string>{canonical(left),canonical(right)}).second,
                   "Duplicate imported tracked chassis");
            out.importedWheelSettings.emplace(name,s);
        }
    }
    const auto actorRouteFile=prefix+"/openbf42/ceactorroutes.con";
    if(hosting&&assets.contains(actorRouteFile)){
        std::istringstream rows(assets.text(actorRouteFile));
        for(std::string row;std::getline(rows,row);){
            std::istringstream fields(row);std::string name,extra;
            if(!(fields>>name))continue;
            ce::CampaignRoute route;unsigned count=0;
            demand(bool(fields>>route.mode>>route.segmentSeconds>>count)&&count>=2&&count<=row.size()/5&&
                   (route.mode=='g'||route.mode=='p'||route.mode=='f'||route.mode=='s')&&
                   std::isfinite(route.segmentSeconds)&&route.segmentSeconds>=0,"Invalid CE campaign route");
            for(unsigned i=0;i<count;++i){
                float x=0,y=0,z=0;
                demand(bool(fields>>x>>y>>z)&&std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z),
                       "Invalid CE campaign waypoint");
                route.points.push_back(simd::float3{x,y,z});
            }
            demand(!(fields>>extra),"Unexpected CE campaign waypoint data");
            out.importedActorRoutes[canonical(name)].push_back(std::move(route));
        }
    }
    const auto boatFile=prefix+"/openbf42/ceboats.con";
    if(hosting&&assets.contains(boatFile)){
        std::istringstream rows(assets.text(boatFile));
        for(std::string row;std::getline(rows,row);){
            std::istringstream fields(row);std::string name,extra;
            if(!(fields>>name))continue;
            ce::WheelSettings s;
            auto& b=s.boat.emplace();
            demand(bool(fields>>b.count>>s.thrustFactor>>b.axialDrag>>b.ratio>>b.inertia>>b.waterHull>>s.ignitionTicks)&&
                   (b.count==3||b.count==6)&&s.thrustFactor>0&&b.axialDrag>0&&b.ratio>0&&b.inertia>0&&s.ignitionTicks<=65535&&
                   std::isfinite(s.thrustFactor)&&std::isfinite(b.axialDrag)&&std::isfinite(b.ratio)&&std::isfinite(b.inertia),
                   "Invalid imported boat drive");
            s.reverseLimit=-.25f;s.fuelBeforeInput=true;
            b.clearanceLimit=b.count==3?10:12;b.clearanceReset=b.count==3?8:10;
            s.steeringLimit=b.count==3?.01f:.005f;
            std::vector<std::string> floats(b.count);
            for(size_t i=0;i<floats.size();++i){
                auto& joint=s.springs[i];
                demand(bool(fields>>floats[i]>>joint.flags>>joint.stiffness>>joint.damping)&&
                       (joint.flags==6||joint.flags==10||joint.flags==14)&&joint.stiffness>0&&joint.damping>=0&&
                       std::isfinite(joint.stiffness)&&std::isfinite(joint.damping),"Invalid imported boat float");
                floats[i]=canonical(floats[i]);
            }
            if(fields>>extra){
                demand(extra=="surface"&&bool(fields>>b.clearanceLimit>>b.clearanceReset>>b.initialLift>>b.burnsFuel)&&
                       b.clearanceLimit>=b.clearanceReset&&b.clearanceReset>=0&&b.initialLift>=0&&
                       std::isfinite(b.clearanceLimit)&&std::isfinite(b.clearanceReset)&&std::isfinite(b.initialLift),
                       "Invalid imported boat surface settings");
                if(fields>>extra){
                    demand(extra=="waterDrag"&&bool(fields>>b.lateralDrag>>b.floatDrag)&&
                           std::isfinite(b.lateralDrag)&&std::isfinite(b.floatDrag)&&b.lateralDrag>0&&b.floatDrag>0,
                           "Invalid imported boat water drag");
                    if(fields>>extra){
                        demand(extra=="subControls"&&bool(fields>>b.propeller>>b.divePlane),"Missing CE submarine controls");
                        b.propeller=canonical(b.propeller);b.divePlane=canonical(b.divePlane);
                        s.steeringLimit=.003f;s.reverseLimit=-.5f;
                    }
                }
            }
            name=canonical(name);
            demand(!(fields>>extra)&&std::set<std::string>(floats.begin(),floats.end()).size()==floats.size()&&
                   out.importedTruckWheels.emplace(name,floats).second,"Invalid imported boat assembly");
            out.importedWheelSettings.emplace(name,s);
        }
    }
    out.spawnerEffectResources=initialMode.spawnerEffectResources;
    // On a remote client the server chooses vehicle templates after load.
    // Retain visual dependencies without running any host spawner scripts.
    if(!hosting){
        out.vehicleEffectResources=std::move(catalog.armorEffectResources);
        // Match startWeaponEffects' traversal even for a station that the
        // server first creates after the client has finished loading the map.
        std::set<std::string> visitedWeaponChildren;
        auto collectWeaponChild=[&](auto&& visit,const std::string& name)->void{
            if(!visitedWeaponChildren.insert(name).second)return;
            const auto child=catalog.objects.find(name);
            if(child==catalog.objects.end())return;
            const auto& object=child->second;
            if(object.type=="effectbundle"||object.type=="emitter"){
                out.vehicleEffectResources.insert(name);return;
            }
            if(object.type=="playercontrolobject"||object.type=="firearms"||object.type=="handfirearms")return;
            for(const auto& next:object.children)visit(visit,next.name);
        };
        for(const auto& [name,gun]:catalog.objects)if(gun.type=="firearms"){
            const auto barrel=gun.properties.find("visiblebarreltemplate");
            if(barrel!=gun.properties.end())collectWeaponChild(collectWeaponChild,canonical(barrel->second));
            for(const auto& placement:gun.children)collectWeaponChild(collectWeaponChild,placement.name);
        }
        for(const auto& entry:catalog.objects)for(const auto& child:entry.second.children){
            const auto effect=catalog.objects.find(child.name);
            if(effect!=catalog.objects.end()&&effect->second.type=="effectbundle"&&
                (entry.second.type=="spring"||effect->second.properties.count("mindistanceunderwatersurface")))
                out.vehicleEffectResources.insert(child.name);
        }
    }
    for(const auto& entry:catalog.objects){
        const auto& spawner=entry.second.spawner;
        if(spawner&&!spawner->effectOnSpawn.empty())out.spawnerEffectResources.insert(spawner->effectOnSpawn);
    }
    std::set<std::string> pendingSpawnTemplates,visitedSpawnTemplates,pendingWeaponTargets;
    auto placementFor=[&](const std::string& spawner,unsigned team,
        std::shared_ptr<const VehicleSpawnerPlacement> parentSpawn,size_t parentNode,M4 relative,int groupId) {
        const auto& s=catalog.objects.at(spawner);
        demand(s.type=="objectspawner","Expected an ObjectSpawner: "+spawner);
        if(catalog.invalid.count(spawner))throw std::runtime_error(catalog.invalid.at(spawner));
        if(s.properties.count("team"))team=unsigned(std::stoul(s.properties.at("team")));
        auto placement=std::make_shared<VehicleSpawnerPlacement>();
        placement->name=spawner;placement->source=s.source;placement->parent=std::move(parentSpawn);
        placement->parentNode=parentNode;placement->relative=relative;
        demand(s.spawner.has_value(),"Missing ObjectSpawner definition: "+spawner);
        placement->definition=*s.spawner;placement->team=int(team);placement->groupId=groupId;
        // ControlPoint::init -> control -> CPEnable sets matching spawners'
        // teams before their first frame creates anything (0xe294c/0xe3098).
        // Retain authored point order and neutral points' no-op behavior.
        if(!placement->parent&&groupId!=-1)for(const auto& point:initialMode.points)
            if(point.team!=0&&point.objectSpawnerGroup==groupId){placement->team=point.team;placement->active=true;}
        if(s.properties.count("spawnoffset"))placement->spawnOffset=vec(s.properties.at("spawnoffset"));
        if(s.properties.count("holdobject"))placement->holdObject=std::stof(s.properties.at("holdobject"))!=0;
        if(s.properties.count("teamonvehicle"))placement->teamOnVehicle=std::stof(s.properties.at("teamonvehicle"))!=0;
        if(s.properties.count("nrofobjecttospawn"))placement->remaining=std::stoi(s.properties.at("nrofobjecttospawn"));
        if(placement->remaining>0)--placement->remaining;
        return std::shared_ptr<const VehicleSpawnerPlacement>(placement);
    };
    std::map<std::string,bool> modelHasVariantTrees;
    std::map<std::string,std::shared_ptr<const VehicleVariantTrees>> sharedVariantTrees;
    auto hasVariantTrees=[&](const std::string& root) {
        if(auto found=modelHasVariantTrees.find(root);found!=modelHasVariantTrees.end())return found->second;
        std::set<std::string> visited;
        std::function<bool(const std::string&)> visit=[&](const std::string& name) {
            auto obj=catalog.objects.find(name);
            if(obj==catalog.objects.end()||!visited.insert(name).second)return false;
            const auto& o=obj->second;
            if(o.type=="objectspawner"||o.type=="effectbundle"||o.type=="emitter")return false;
            for(size_t index=0;index<o.children.size();++index) {
                const auto& child=o.children[index];auto variants=o.childVariants.find(index);
                if(variants!=o.childVariants.end()&&variants->second>0) {
                    for(unsigned i=1;i<=unsigned(variants->second);++i) {
                        auto alternative=catalog.objects.find(child.name+std::to_string(i));
                        if(alternative==catalog.objects.end()||alternative->second.type!="simpleobject"||!alternative->second.children.empty())return true;
                    }
                }else if(visit(child.name))return true;
            }
            return false;
        };
        return modelHasVariantTrees[root]=visit(root);
    };
    std::function<void(std::shared_ptr<const VehicleSpawnerPlacement>,M4,unsigned,std::optional<std::string>,std::string,unsigned)> spawn;
    spawn=[&](std::shared_ptr<const VehicleSpawnerPlacement> placement,M4 world,unsigned depth,std::optional<std::string> templateOnly,std::string directTarget,unsigned directTeam) {
        demand(depth<16,"Vehicle spawner recursion");
        const unsigned team=placement?unsigned(placement->team):directTeam;const std::string spawner=placement?placement->name:std::string{};
        if(!templateOnly&&placement&&!placement->definition.templates.count(team)){
            out.unspawnedPlacements.push_back(std::move(placement));
            return;
        }
        if(!templateOnly&&placement)world=originalSpawnerVehiclePose(world,placement->spawnOffset);
        auto vehicleName=!directTarget.empty()?directTarget:templateOnly?*templateOnly:placement->definition.templates.at(team);
        VehicleModel model;
        if(placement&&!catalog.objects.count(vehicleName)){
            // ObjectSpawner constructor0x150940 skips unresolved template
            // pointers; the ObjectSpawner and its empty slot remain alive.
            if(out.absentSpawnTemplates.insert(vehicleName).second){
                const auto& declaration=catalog.objects.at(spawner);
                out.consoleWarnings.push_back(declaration.source+":"+std::to_string(declaration.sourceLine)+": "+spawner+
                    " references absent spawn template "+vehicleName+"; retaining empty spawner");
            }
            if(!templateOnly)out.unspawnedPlacements.push_back(std::move(placement));
            return;
        }
        struct Nested {std::string name;M4 pose;size_t parent;M4 relative;};std::vector<Nested> nested;
        const bool wholeTree=hasVariantTrees(vehicleName);
        auto buildTree=[&](unsigned& ordinal,unsigned& firstVariantCount) {
        model=VehicleModel{};model.name=vehicleName;model.spawner=spawner;model.team=team;model.world=world;
        if(!templateOnly)model.spawnPlacement=placement;
        nested.clear();
        std::function<bool(const std::string&,std::set<std::string>&)> omittedVariant;
        omittedVariant=[&](const std::string& name,std::set<std::string>& visiting) {
            const auto found=catalog.objects.find(name);if(found==catalog.objects.end()||!visiting.insert(name).second)return false;
            const auto& source=found->second;
            for(const auto& [child,count]:source.childVariants){(void)child;if(count>0)return true;}
            for(const auto& child:source.children)if(omittedVariant(child.name,visiting))return true;
            return false;
        };
        std::function<void(const std::string&,int,M4,unsigned)> add;
        add=[&](const std::string& name,int parent,M4 relative,unsigned level) {
            demand(level<48,"Vehicle template recursion");auto it=catalog.objects.find(name);
            if(it==catalog.objects.end()){++out.omitted["missing template: "+name];return;}
            const auto& o=it->second;
            if(catalog.invalid.count(name))throw std::runtime_error(catalog.invalid.at(name));
            // Emitters, particle effects, audio and soldier respawn controllers
            // have no static vehicle model and are not simulated by this loader.
            const bool dynamicLeaf=o.type=="effectbundle"||o.type=="emitter"||o.type=="spriteparticle"||o.type=="soldierspawn"||o.type=="sound";
            if(dynamicLeaf){
                if(parent>=0&&model.nodes[parent].type=="lodobject"){
                    // getChild0x7db00 indexes the authored array directly.
                    // Particle/audio consumers own these live components, but
                    // their LOD slots still exist when they have no mesh.
                    VehicleNode leaf;leaf.authoredName=o.authoredName;leaf.name=name;leaf.type=o.type;leaf.source=o.source;leaf.sourceLine=o.sourceLine;
                    leaf.parent=parent;leaf.relative=relative;leaf.model=originalMatrixMultiply(relative,model.nodes[parent].model);
                    leaf.properties=o.properties;model.nodes.push_back(std::move(leaf));
                }
                return;
            }
            auto nodeModel=parent<0?relative:originalMatrixMultiply(relative,model.nodes[parent].model);
            if(o.type=="objectspawner"){
                demand(parent>=0,"Nested ObjectSpawner has no parent");
                nested.push_back({name,originalMatrixMultiply(nodeModel,world),size_t(parent),relative});return;
            }
            VehicleNode node;node.authoredName=o.authoredName;node.name=name;node.type=o.type;node.source=o.source;node.sourceLine=o.sourceLine;node.parent=parent;node.relative=relative;node.model=nodeModel;node.properties=o.properties;node.soundScripts=o.soundScripts;node.pcoPositionIds=o.pcoPositionIds;node.collisionGroups=o.collisionGroups;node.seatFlags=o.seatFlags;node.supply=o.supply;node.skeletonIKDeclarations=o.skeletonIK;
            if(o.type=="winch"&&o.properties.count("wirelinktemplatename")){
                const auto link=catalog.objects.find(canonical(o.properties.at("wirelinktemplatename")));
                if(link!=catalog.objects.end()&&link->second.type=="wirelink"){
                    const auto& source=link->second;
                    const auto geometry=catalog.geometries.find(source.geometry);
                    if(geometry!=catalog.geometries.end()&&!geometry->second.file.empty()){
                        const auto path=vehicleMeshPath(assets,prefix,geometry->second.file);
                        if(!out.meshes.count(path))out.meshes.emplace(path,mesh(assets,path,false,levelTextures));
                        node.winchLink=VehicleWinchLink{path,geometry->second.scale,
                            std::stof(source.properties.at("length")),std::stof(source.properties.at("stiffness")),
                            std::stof(source.properties.at("dampingconstant"))};
                    }
                }
            }
            node.usesSoldierWeapons=o.type=="playercontrolobject"&&passengerStations.count(name);
            if(o.properties.count("lodselector")){
                const auto selector=canonical(o.properties.at("lodselector"));
                demand(catalog.selectors.count(selector),o.source+":"+std::to_string(o.sourceLine)+": vehicle "+vehicleName+" node "+name+" references missing LOD selector "+selector);
                node.lodSelectorClass=catalog.selectors.at(selector);
            }
            if(!o.geometry.empty()&&!catalog.geometries.count(o.geometry)){
                // GeometryTemplateManager::getTemplate 0x303a14 returns null
                // for an unknown plain name. A colon instead requests the
                // distinct createTemplate/IStringInit path, still unported.
                demand(o.geometry.find(':')==std::string::npos,o.source+":"+std::to_string(o.sourceLine)+": unrecovered dynamic geometry template "+o.geometry);
                ++out.omitted[o.source+":"+std::to_string(o.sourceLine)+": vehicle "+vehicleName+" node "+name+" references missing geometry "+o.geometry];
            }
            // setGeometry 0x1bbff4 returns false without binding a component if
            // the named template is absent. SimpleObject construction ignores
            // that result (0x193a4c) and retains the object and its children.
            if(!o.geometry.empty()&&catalog.geometries.count(o.geometry)) {
                const auto& g=catalog.geometries.at(o.geometry);
                if((g.type=="standardmesh"||g.type=="animatedmesh")&&!g.file.empty()) {
                    if(g.type=="animatedmesh")node.animatedSkin=g.skin;
                    const auto path=vehicleMeshPath(assets,prefix,g.file);
                    if(!out.meshes.count(path))try{
                        auto loaded=mesh(assets,path,vehicleName!="willy",levelTextures);
                        if(loaded.omittedInvalidUvTriangles)out.omitted["triangles with nonfinite UV: "+path]=loaded.omittedInvalidUvTriangles;
                        out.meshes.emplace(path,std::move(loaded));
                    }catch(const std::exception& e){
                        if(vehicleName=="willy")throw std::runtime_error(path+": "+e.what());
                        ++out.omitted[path+": "+e.what()];
                    }
                    if(out.meshes.count(path)){
                        node.mesh=path;if(g.type=="standardmesh")node.standardGeometryFile=g.authoredFile;
                    }
                    node.meshScale=g.scale;
                }else if(g.type!="standardmesh"&&g.type!="animatedmesh")++out.omitted["geometry type: "+g.type];
                // An authored template with no file retains an empty geometry
                // slot, just like the established empty internal cockpit path.
                // It does not name the manufactured asset "standardmesh/.sm".
            }
            int index=int(model.nodes.size());model.nodes.push_back(std::move(node));
            size_t count=o.type=="lodobject"?std::min<size_t>(1,o.children.size()):o.children.size();
            for(size_t i=count;i<o.children.size();++i) {
                const auto variant=o.childVariants.find(i);std::set<std::string> visiting;
                demand((variant==o.childVariants.end()||variant->second<=0)&&!omittedVariant(o.children[i].name,visiting),
                    o.source+":"+std::to_string(o.sourceLine)+": variant construction in an unprojected LOD subtree requires full child construction: "+o.children[i].name);
            }
            for(size_t i=0;i<count;++i){
                if(o.invalidChildren.count(i)) {
                    if(vehicleName=="willy")throw std::runtime_error(o.invalidChildren.at(i));
                    ++out.omitted[o.invalidChildren.at(i)];continue;
                }
                const auto& child=o.children[i];size_t childNode=model.nodes.size();
                const M4 childRelative=placementTransform(child.position,child.rotation,child.scale);
                const auto variants=o.childVariants.find(i);
                if(wholeTree&&variants!=o.childVariants.end()&&variants->second>0) {
                    const unsigned count=unsigned(variants->second);
                    if(!firstVariantCount)firstVariantCount=count;
                    const auto selected=originalBundleVariantName(child.name,count,ordinal);
                    demand(catalog.objects.count(selected),o.source+":"+std::to_string(o.sourceLine)+": missing authored child variant "+selected);
                    add(selected,index,childRelative,level+1);
                } else if(variants!=o.childVariants.end()&&variants->second>0) {
                    VehicleModel::LeafVariants pending;pending.node=childNode;pending.baseName=child.name;
                    for(int choice=1;choice<=variants->second;++choice) {
                        const auto name=child.name+std::to_string(choice);const auto selected=catalog.objects.find(name);
                        demand(selected!=catalog.objects.end(),o.source+":"+std::to_string(o.sourceLine)+": missing authored child variant "+name);
                        const auto& leaf=selected->second;
                        demand(leaf.type=="simpleobject"&&leaf.children.empty()&&leaf.skeletonIK.empty()&&!leaf.supply&&!leaf.spawner,
                            o.source+":"+std::to_string(o.sourceLine)+": unsupported non-leaf child variant "+name);
                        add(name,index,childRelative,level+1);
                        demand(model.nodes.size()==childNode+1,"Child variant changed retained topology: "+name);
                        pending.alternatives.push_back(std::move(model.nodes.back()));model.nodes.pop_back();
                        const auto& first=pending.alternatives.front();const auto& current=pending.alternatives.back();
                        demand(current.type==first.type&&current.properties==first.properties&&current.soundScripts==first.soundScripts&&
                            current.collisionGroups==first.collisionGroups&&current.seatFlags==first.seatFlags&&current.pcoPositionIds==first.pcoPositionIds,
                            "Child variants change component metadata: "+child.name);
                    }
                    // Common component metadata is safe to retain, but no
                    // variant geometry or identity is selected by preloading.
                    auto placeholder=pending.alternatives.front();placeholder.name=child.name;placeholder.mesh.clear();placeholder.standardGeometryFile.reset();
                    placeholder.animatedSkin.clear();placeholder.meshScale={1,1,1};
                    model.nodes.push_back(std::move(placeholder));model.leafVariants.push_back(std::move(pending));
                } else add(child.name,index,childRelative,level+1);
                if(model.nodes.size()>childNode&&model.nodes[childNode].parent==index)
                    model.nodes[childNode].authoredChildIndex=int(i);
                if(std::find(o.animationBoneChildren.begin(),o.animationBoneChildren.end(),i)!=o.animationBoneChildren.end()) {
                    demand(model.nodes.size()>childNode&&model.nodes[childNode].parent==index,"Animated bone child was omitted: "+child.name);
                    model.nodes[index].animationBoneNodes.push_back(childNode);
                }
            }
            // FireArms::createAllDummyProjectiles appends the children after
            // the authored hierarchy, using muzzle translation alone. A static
            // collision dummy must participate in ordinary world intersection.
            if(o.type!="firearms")return;
            const auto property=o.properties.find("visibledummyprojectiletemplate");
            if(property==o.properties.end())return;
            const auto dummy=catalog.objects.find(property->second);
            if(dummy==catalog.objects.end()||dummy->second.type!="simpleobject"||!dummy->second.children.empty())return;
            const auto& properties=dummy->second.properties;
            auto enabled=[&](const char* key){
                const auto it=properties.find(key);
                if(it==properties.end())return false;
                size_t used=0;const float value=std::stof(it->second,&used);
                demand(used==it->second.size()&&std::isfinite(value),"Invalid firearm dummy physics flag");
                return value==1;
            };
            if(!enabled("hascollisionphysics")||enabled("hasmobilephysics")||
                    enabled("hasresponsephysics")||enabled("haspointphysics"))return;
            for(size_t n=0;n<std::max<size_t>(1,o.muzzlePositions.size());++n){
                M4 muzzle=matrix_identity_float4x4;
                if(!o.muzzlePositions.empty())muzzle.columns[3].xyz=originalConsoleVector3(o.muzzlePositions[n]);
                add(dummy->first,index,muzzle,level+1);
            }
        };
        add(vehicleName,-1,matrix_identity_float4x4,0);
        if(model.nodes.empty())throw std::runtime_error((placement?placement->source:catalog.objects.at(vehicleName).source)+": "+spawner+
            " could not instantiate a vehicle or object root for "+vehicleName);
        // PhysicsEngine::updatePhysics 0x4d418 examines only the first Engine
        // child. Retain its authored comparison alternatives for rendering;
        // the pre-existing highest-detail collision projection stays intact.
        for(size_t engine=0;engine<model.nodes.size();++engine) {
            const auto& component=model.nodes[engine];if(component.type!="engine")continue;
            auto type=component.properties.find("setenginetype");
            if(type==component.properties.end())continue;
            const auto engineType=canonical(type->second);
            // PhysicsEngine tests engineType bit1 (0x4d140), shared by the
            // recovered plane1/ship9/rocket17/torpedo25 enum values.
            if(engineType!="c_etplane"&&engineType!="c_etship"&&engineType!="c_etrocket"&&engineType!="c_ettorpedo")continue;
            size_t lod=engine+1;
            if(lod>=model.nodes.size()||model.nodes[lod].parent!=int(engine)||model.nodes[lod].type!="lodobject"||model.nodes[lod].lodSelectorClass!=compareLodSelectorClass)continue;
            const auto& originalChildren=catalog.objects.at(component.name).children;
            if(originalChildren.empty()||originalChildren.front().name!=model.nodes[lod].name)continue;
            const auto& object=catalog.objects.at(model.nodes[lod].name);
            const auto selector=canonical(object.properties.at("lodselector"));
            VehicleEngineRender render;render.engineNode=engine;render.lodNode=lod;render.comparisons=catalog.selectorComparisons.at(selector);
            demand(std::is_sorted(render.comparisons.begin(),render.comparisons.end()),"Unsorted engine comparison selector");
            demand(object.children.size()==render.comparisons.size()+1,"Engine comparison child count mismatch");
            std::function<void(const Placement&,std::vector<VehicleNode>&,int,unsigned)> addVisual;
            addVisual=[&](const Placement& placement,std::vector<VehicleNode>& nodes,int parent,unsigned depth) {
                demand(depth<48,"Engine visual template recursion");const auto& source=catalog.objects.at(placement.name);
                if(source.type=="emitter"||source.type=="spriteparticle"||source.type=="sound")return;
                VehicleNode n;n.authoredName=source.authoredName;n.name=placement.name;n.type=source.type;n.source=source.source;n.sourceLine=source.sourceLine;n.parent=parent;n.properties=source.properties;
                n.skeletonIKDeclarations=source.skeletonIK;
                n.relative=placementTransform(placement.position,placement.rotation,placement.scale);
                if(!source.geometry.empty()) {
                    const auto& g=catalog.geometries.at(source.geometry);demand(g.type=="standardmesh","Unsupported engine visual geometry: "+g.type);
                    const auto path=vehicleMeshPath(assets,prefix,g.file);
                    if(!out.meshes.count(path))out.meshes.emplace(path,mesh(assets,path,vehicleName!="willy",levelTextures));
                    n.mesh=path;n.meshScale=g.scale;if(g.type=="standardmesh")n.standardGeometryFile=g.authoredFile;
                }
                int at=int(nodes.size());nodes.push_back(std::move(n));
                // ParticleEffects owns the effect subtree; retain its attachment
                // and selected LOD here instead of dropping the whole branch.
                if(source.type=="effectbundle")return;
                auto count=source.type=="lodobject"?std::min<size_t>(1,source.children.size()):source.children.size();
                for(size_t child=0;child<count;++child)addVisual(source.children[child],nodes,at,depth+1);
            };
            try {
                for(const auto& placement:object.children){render.levels.emplace_back();addVisual(placement,render.levels.back(),-1,0);demand(!render.levels.back().empty(),"Empty engine visual level");}
                model.engineRender.push_back(std::move(render));
            }catch(const std::exception& e){++out.omitted["engine render: "+std::string(e.what())];}
        }
        // DistLodSelector7cd7c consumes the actual camera/FOV at draw time.
        // Retain the full bounded leaf shape instead of drawing child0 forever.
        for(size_t lod=0;lod<model.nodes.size();++lod) {
            const auto& node=model.nodes[lod];if(node.type!="lodobject"||node.lodSelectorClass!=distanceLodSelectorClass)continue;
            const auto& object=catalog.objects.at(node.name);const auto selector=canonical(object.properties.at("lodselector"));
            bool leaves=catalog.selectorPaths.at(selector).empty()&&!catalog.destroyedSelectors.count(selector)&&
                object.children.size()==catalog.selectorDistanceValues.at(selector).size()+1&&object.invalidChildren.empty();
            for(const auto& child:object.children){const auto c=catalog.objects.find(child.name);
                leaves=leaves&&c!=catalog.objects.end()&&c->second.children.empty()&&
                    (c->second.type=="simpleobject"||c->second.type=="bundle")&&!catalog.invalid.count(child.name);}
            if(!leaves){++out.omitted["distance LOD visual subtree requires full construction: "+node.name];continue;}
            try { VehicleDistanceRender render;render.lodNode=lod;
            for(float distance:catalog.selectorDistanceValues.at(selector))render.squaredDistances.push_back(distance*distance);
            for(const auto& child:object.children){const auto& source=catalog.objects.at(child.name);
                VehicleNode n;n.name=child.name;n.authoredName=source.authoredName;n.type=source.type;n.source=source.source;n.sourceLine=source.sourceLine;
                n.relative=placementTransform(child.position,child.rotation,child.scale);n.properties=source.properties;
                if(!source.geometry.empty()&&catalog.geometries.count(source.geometry)&&!catalog.geometries.at(source.geometry).file.empty()){
                    const auto& g=catalog.geometries.at(source.geometry);demand(g.type=="standardmesh","Unrecovered distance LOD visual geometry");
                    n.mesh=vehicleMeshPath(assets,prefix,g.file);n.meshScale=g.scale;n.standardGeometryFile=g.authoredFile;
                    if(!out.meshes.count(n.mesh))out.meshes.emplace(n.mesh,mesh(assets,n.mesh,vehicleName!="willy",levelTextures));
                }
                render.levels.push_back(std::move(n));
            }
            model.distanceRender.push_back(std::move(render));
            }catch(const std::exception& e){++out.omitted["distance LOD render: "+node.name+": "+e.what()];}
        }
        // findFirstChildOfCID (0x828efc) searches a node, its siblings, then
        // its children; encountering a PCO terminates that recursive branch.
        // Armor::status then checks that first LOD's selector class.
        // getLodLevelRelative selects distance-count+1 only for rendering;
        // physical collision selection remains the original intact tree.
        std::vector<int> firstChild(model.nodes.size(),-1),nextSibling(model.nodes.size(),-1),lastChild(model.nodes.size(),-1);
        for(size_t i=0;i<model.nodes.size();++i)if(int parent=model.nodes[i].parent;parent>=0) {
            if(firstChild[parent]<0)firstChild[parent]=int(i);else nextSibling[lastChild[parent]]=int(i);
            lastChild[parent]=int(i);
        }
        std::function<int(int)> firstLod=[&](int node)->int {
            if(node<0||model.nodes[node].type=="playercontrolobject")return -1;
            if(model.nodes[node].type=="lodobject")return node;
            int sibling=firstLod(nextSibling[node]);return sibling>=0?sibling:firstLod(firstChild[node]);
        };
        // PlayerControlObject::enter (0x154c94) matches the selector class
        // during a child-first search. A preceding distance LOD can therefore
        // make the camera and the occupied station select different objects.
        std::function<int(int)> occupiedLod=[&](int node)->int {
            if(node<0||model.nodes[node].type=="playercontrolobject")return -1;
            if(model.nodes[node].lodSelectorClass==distanceCompareLodSelectorClass)return node;
            const int child=occupiedLod(firstChild[node]);
            return child>=0?child:occupiedLod(nextSibling[node]);
        };
        auto loadSeatedAlternative=[&](int lod,bool untilExit) {
            try {
                const auto& source=catalog.objects.at(model.nodes[lod].name);
                auto selector=canonical(source.properties.at("lodselector"));
                demand(catalog.selectorComparisons.count(selector),"Missing occupied cockpit comparison: "+selector);
                demand(catalog.selectorComparisons.at(selector)==std::vector<float>{.5f}&&source.children.size()==2,
                       "Unsupported occupied cockpit selector: "+model.nodes[lod].name);
                demand(source.invalidChildren.empty(),"Invalid occupied cockpit placement: "+model.nodes[lod].name);
                const auto& placement=source.children[1];
                demand(catalog.objects.count(placement.name),"Missing occupied cockpit template: "+placement.name);
                const auto& internal=catalog.objects.at(placement.name);
                demand(!catalog.invalid.count(placement.name)&&internal.children.empty(),
                       "Unsupported occupied cockpit subtree: "+placement.name);
                int external=firstChild[lod];
                // The selector switches whole children. Exterior geometry or
                // successful exterior material loading is not a prerequisite.
                demand(external>=0&&model.nodes[external].name==source.children[0].name,
                       "Missing occupied cockpit external child: "+model.nodes[lod].name);
                std::string path;V3 scale={1,1,1};
                if(!internal.geometry.empty()){
                    if(auto g=catalog.geometries.find(internal.geometry);g!=catalog.geometries.end()){
                        demand(g->second.type=="standardmesh","Unsupported occupied cockpit geometry: "+g->second.type);scale=g->second.scale;
                        if(!g->second.file.empty()){
                            path=vehicleMeshPath(assets,prefix,g->second.file);
                            if(!out.meshes.count(path))out.meshes.emplace(path,mesh(assets,path,false,levelTextures));
                        }
                    }else ++out.omitted[internal.source+":"+std::to_string(internal.sourceLine)+": cockpit "+placement.name+" references missing geometry "+internal.geometry];
                }
                auto& node=model.nodes[external];node.seatedAlternative=true;node.seatedMesh=path;node.seatedScale=scale;
                node.seatedUntilExit=untilExit;
                node.seatedRelative=placementTransform(placement.position,placement.rotation,placement.scale);
            }catch(const std::exception& e){if(vehicleName=="willy")throw;++out.omitted["cockpit render: "+vehicleName+"/"+model.nodes[lod].name+": "+e.what()];}
        };
        // Camera::setViewMode 0x1671f4..0x167288 repeatedly descends through
        // the first LOD until it finds DistCompareSelector, stopping at PCOs.
        // Mode 3 sets compare=1; other views/reset set 0. The one-.5 fast
        // path at 0x7b620..0x7b658 selects child 1/0 regardless of distance.
        // Retain only the established single-mesh alternative shape here;
        // its nearest PCO already controls selection in the renderer.
        for(size_t owner=0;owner<model.nodes.size();++owner) {
            if(model.nodes[owner].type!="playercontrolobject")continue;
            int lod=firstLod(firstChild[owner]);
            while(lod>=0&&model.nodes[lod].lodSelectorClass!=distanceCompareLodSelectorClass)
                lod=firstLod(firstChild[lod]);
            if(lod>=0)loadSeatedAlternative(lod,false);
            const int entryLod=occupiedLod(firstChild[owner]);
            if(entryLod>=0&&entryLod!=lod)loadSeatedAlternative(entryLod,true);
        }
        for(size_t owner=0;owner<model.nodes.size();++owner) {
            if(!model.nodes[owner].properties.count("hasarmor")||model.nodes[owner].scalar("hasarmor")==0)continue;
            int selectedLod=firstLod(firstChild[owner]);if(selectedLod>=0) {
                size_t node=size_t(selectedLod);
                const auto& obj=catalog.objects.at(model.nodes[node].name);
                if(!obj.properties.count("lodselector"))continue;
                auto selector=canonical(obj.properties.at("lodselector"));
                if(catalog.selectors.at(selector)!=distanceCompare2LodSelectorClass||!catalog.destroyedSelectors.count(selector))continue;
                auto selected=catalog.selectorDistances.at(selector)+1;
                demand(selected<obj.children.size(),"Destroyed LOD child missing: "+model.nodes[node].name);
                VehicleDestroyedRender alternative;alternative.lodNode=node;alternative.armorNode=owner;
                std::function<void(const Placement&,int,unsigned)> addDestroyed;
                addDestroyed=[&](const Placement& placement,int parent,unsigned depth) {
                    demand(depth<48,"Destroyed vehicle template recursion");
                    auto found=catalog.objects.find(placement.name);demand(found!=catalog.objects.end(),"Destroyed template missing: "+placement.name);
                    const auto& source=found->second;
                    if(source.type=="effectbundle"||source.type=="emitter"||source.type=="spriteparticle"||source.type=="sound")return;
                    VehicleNode n;n.authoredName=source.authoredName;n.name=placement.name;n.type=source.type;n.source=source.source;n.sourceLine=source.sourceLine;n.parent=parent;n.properties=source.properties;
                    n.skeletonIKDeclarations=source.skeletonIK;
                    n.relative=placementTransform(placement.position,placement.rotation,placement.scale);
                    if(!source.geometry.empty()) {
                        const auto& g=catalog.geometries.at(source.geometry);demand(g.type=="standardmesh","Unsupported destroyed geometry type: "+g.type);
                        const auto path=vehicleMeshPath(assets,prefix,g.file);
                        if(!out.meshes.count(path))out.meshes.emplace(path,mesh(assets,path,vehicleName!="willy",levelTextures));
                        n.mesh=path;n.meshScale=g.scale;if(g.type=="standardmesh")n.standardGeometryFile=g.authoredFile;
                    }
                    int at=int(alternative.nodes.size());alternative.nodes.push_back(std::move(n));
                    size_t count=source.type=="lodobject"?std::min<size_t>(1,source.children.size()):source.children.size();
                    for(size_t i=0;i<count;++i)addDestroyed(source.children[i],at,depth+1);
                };
                try{addDestroyed(obj.children[selected],-1,0);model.destroyedRender.push_back(std::move(alternative));}
                catch(const std::exception& e){if(vehicleName=="willy")throw;++out.omitted["destroyed render: "+std::string(e.what())];}
            }
        }
        for(const auto& n:nested){
            demand(templateOnly||placement,"Directly placed object with nested spawners requires its live parent binding: "+vehicleName);
            pendingSpawnTemplates.insert(n.name);
            model.spawnChildren.push_back(placementFor(n.name,templateOnly?0:team,
                templateOnly?std::shared_ptr<const VehicleSpawnerPlacement>{}:placement,n.parent,n.relative,-1));
        }
        model.updateTransforms();
        for(const auto& node:model.nodes)if(node.type=="firearms"||node.type=="handfirearms"){
            const auto& properties=catalog.objects.at(node.name).properties;
            for(const auto* key:{"projectiletemplate","setprojectiletemplate"})if(auto p=properties.find(key);p!=properties.end()){
                const auto target=canonical(p->second);auto found=catalog.objects.find(target);
                if(found!=catalog.objects.end()&&found->second.type=="playercontrolobject")pendingWeaponTargets.insert(target);
            }
        }
        };
        unsigned ordinal=0,count=0;
        if(const auto known=sharedVariantTrees.find(vehicleName);known!=sharedVariantTrees.end()) {
            model=known->second->outcomes.front().model;
            model.world=world;model.team=team;model.spawner=spawner;
            model.spawnPlacement=templateOnly?nullptr:placement;model.variantTrees=known->second;
        }else buildTree(ordinal,count);
        if(wholeTree&&count) {
            // After the first draw the ordinal is in [1,count]. Nested draws
            // use that value, so all outcomes require at most count builds.
            auto trees=std::make_shared<VehicleVariantTrees>();
            auto initialNested=nested;
            trees->outcomes.push_back({std::move(model),ordinal});
            for(unsigned seed=1;seed<count;++seed) {
                ordinal=seed;unsigned first=0;buildTree(ordinal,first);
                demand(first==count,"Vehicle child alternatives change their first draw: "+vehicleName);
                // Initial map spawners have independent identities and are
                // emitted after this root. Retain their shared placements
                // when the selected children describe the identical spawners.
                demand(initialNested.size()==nested.size(),"Vehicle variants change the nested ObjectSpawner list: "+vehicleName);
                for(size_t i=0;i<nested.size();++i) {
                    const auto& a=initialNested[i];const auto& b=nested[i];
                    demand(a.name==b.name&&a.parent==b.parent&&simd_equal(a.relative,b.relative)&&simd_equal(a.pose,b.pose),
                        "Vehicle variant changes nested ObjectSpawner attachment: "+vehicleName);
                }
                model.spawnChildren=trees->outcomes.front().model.spawnChildren;
                trees->outcomes.push_back({std::move(model),ordinal});
            }
            nested=std::move(initialNested);
            // Placed spawners carry instance identities. Trees without them
            // share the same resources across placements and respawn templates.
            if(nested.empty())sharedVariantTrees.emplace(vehicleName,trees);
            model=trees->outcomes.front().model;model.variantTrees=std::move(trees);
        }
        if(templateOnly){
            if(placement)out.spawnTemplates.emplace(vehicleName,std::move(model));
            else out.weaponTargets.emplace(vehicleName,std::move(model));
            return;
        }
        auto children=model.spawnChildren;out.vehicles.push_back(std::move(model));
        for(size_t n=0;n<nested.size();++n)spawn(children[n],nested[n].pose,depth+1,{},"",0);
    };
    if(assets.levelScriptMode.royale){
        // Battle Royale leaves nothing on the map but cars. Where a tank or another armoured vehicle would stand there
        // is the team's car instead, so that a level without any has some; planes, ships, guns and loose kits go.
        const auto typeOf=[&](const std::string& name){
            const auto o=catalog.objects.find(name);if(o==catalog.objects.end())return std::string{};
            if(o->second.type=="kit")return std::string("kit");if(o->second.type!="playercontrolobject")return std::string{};
            const auto type=o->second.properties.find("setvehicletype");return type==o->second.properties.end()?std::string("?"):canonical(type->second);
        };
        // Vietnam's scout cars include an armoured one with a heavy gun and a jeep with guided missiles.
        const auto car=[&](const std::string& name){return typeOf(name)=="vtscoutcar"&&name!="brdm"&&name!="mutt2";};
        static const std::set<std::string> armour{"vtlighttank","vtheavytank","vtapc","vtartillery","vttankhunter","vtarmoredcar","vtscoutcar"};
        std::map<uint32_t,std::map<std::string,int>> own;
        for(const auto& s:placements)if(const auto o=catalog.objects.find(s.pose.name);o!=catalog.objects.end()&&o->second.spawner)
            for(const auto& [team,target]:o->second.spawner->templates)if(car(target))++own[team][target];
        const auto teamsCar=[&](uint32_t team)->std::string{
            if(const auto known=own.find(team);known!=own.end())
                return std::max_element(known->second.begin(),known->second.end(),[](const auto& a,const auto& b){return a.second<b.second;})->first;
            for(const char* name:team==1?std::array<const char*,2>{"uaz","kubelwagen"}:std::array<const char*,2>{"mutt","willy"})if(car(name))return name;
            return {};
        };
        std::set<std::string> done;
        for(const auto& s:placements){
            const auto o=catalog.objects.find(s.pose.name);if(o==catalog.objects.end()||!o->second.spawner||!done.insert(s.pose.name).second)continue;
            auto& templates=o->second.spawner->templates;
            for(auto t=templates.begin();t!=templates.end();){
                const auto type=typeOf(t->second);
                if(type.empty()||car(t->second)){++t;continue;} // crates and such stay
                const auto instead=armour.count(type)?teamsCar(t->first):std::string{};
                if(instead.empty())t=templates.erase(t);else{t->second=instead;++t;}
            }
        }
        placements.erase(std::remove_if(placements.begin(),placements.end(),[&](const Spawn& s){
            const auto o=catalog.objects.find(s.pose.name);if(o==catalog.objects.end())return false;
            return o->second.spawner?o->second.spawner->templates.empty():!typeOf(s.pose.name).empty()&&!car(s.pose.name);
        }),placements.end());
    }
    for(const auto& s:placements){
        auto pose=placementTransform(s.pose.position,s.pose.rotation,s.pose.scale);
        const auto placed=catalog.objects.find(s.pose.name);
        demand(placed!=catalog.objects.end(),spawns+": Object.create references undeclared template "+s.pose.name);
        if(placed!=catalog.objects.end()&&placed->second.type!="objectspawner"){
            spawn({},pose,0,{},s.pose.name,s.team);continue;
        }
        pendingSpawnTemplates.insert(s.pose.name);
        auto placement=placementFor(s.pose.name,s.team,{},0,pose,s.groupId);
        try{spawn(std::move(placement),pose,0,{},"",0);}
        catch(const std::exception& error){throw std::runtime_error(spawns+": "+s.pose.name+": "+error.what());}
    }
    // HandFireArms create ordinary Projectile graphs through the same
    // factory. Retain reachable child-spawner target models for the actual
    // map's authored Kits, without creating instances during asset preload.
    std::set<std::string> visitedKitObjects,visitedProjectileObjects;
    std::function<void(const std::string&)> projectileChildren=[&](const std::string& name){
        if(!visitedProjectileObjects.insert(name).second)return;
        auto found=catalog.objects.find(name);if(found==catalog.objects.end())return;
        const auto& object=found->second;
        if(object.type=="objectspawner"){pendingSpawnTemplates.insert(name);return;}
        for(const auto& child:object.children)projectileChildren(child.name);
    };
    std::function<void(const std::string&)> kitChildren=[&](const std::string& name){
        if(!visitedKitObjects.insert(name).second)return;
        auto found=catalog.objects.find(name);if(found==catalog.objects.end())return;
        const auto& object=found->second;
        if(object.type=="handfirearms")for(const auto* key:{"projectiletemplate","setprojectiletemplate"})
            if(auto target=object.properties.find(key);target!=object.properties.end()){
                const auto id=canonical(target->second);auto p=catalog.objects.find(id);
                if(p!=catalog.objects.end()){
                    if(p->second.type=="projectile")projectileChildren(id);
                    else if(p->second.type=="playercontrolobject")pendingWeaponTargets.insert(id);
                }
            }
        for(const auto& child:object.children)kitChildren(child.name);
    };
    // Same bounded Init Game.setKit projection used by KitMenuProfile;
    // do not load menu textures or require a Kit in an object-only fixture.
    const auto init=(std::filesystem::path(prefix)/"init.con").generic_string();
    if(assets.contains(init))for(const auto& [key,args]:commands(assets.text(init)))if(key=="game.setkit"){
        const auto words=originalConsoleArguments(args);
        demand(words.size()==3,"Invalid level Kit reference while collecting projectile spawners");
        kitChildren(canonical(words[2]));
    }
    // Preload only alternatives referenced by the already loaded original
    // ObjectSpawner catalogue. This does not add initial world instances or
    // execute a second script scan. Nested spawner declarations remain inert.
    while(!pendingSpawnTemplates.empty()){
        auto name=*pendingSpawnTemplates.begin();pendingSpawnTemplates.erase(pendingSpawnTemplates.begin());
        if(!visitedSpawnTemplates.insert(name).second)continue;
        const auto& object=catalog.objects.at(name);demand(bool(object.spawner),"Missing reachable spawner definition");
        for(const auto& [team,target]:object.spawner->templates)if(!out.spawnTemplates.count(target))
            spawn(placementFor(name,unsigned(team),{},0,matrix_identity_float4x4,-1),matrix_identity_float4x4,0,target,"",0);
    }
    // FireArms::fireBarrel creates a PCO with the ordinary GameServer factory.
    // Keep this reachable-target projection on that same graph/mesh path;
    // there is no fabricated ObjectSpawner or Projectile replacement.
    while(!pendingWeaponTargets.empty()){
        auto target=*pendingWeaponTargets.begin();pendingWeaponTargets.erase(pendingWeaponTargets.begin());
        if(!out.weaponTargets.count(target))spawn({},matrix_identity_float4x4,0,target,"",0);
    }
    if(assets.levelScriptMode.royale)for(const char* plane:{"ac-47","c47","b17"}){ // Vietnam's, Secret Weapons', everybody's
        const auto found=catalog.objects.find(plane);if(found==catalog.objects.end()||found->second.type!="playercontrolobject")continue;
        try{
            const bool known=out.weaponTargets.count(plane);if(!known)spawn({},matrix_identity_float4x4,0,plane,"",0);
            out.carrier=out.weaponTargets.at(plane);if(!known)out.weaponTargets.erase(plane);
            break;
        }catch(const std::exception& e){out.weaponTargets.erase(plane);++out.omitted["Battle Royale's plane "+std::string(plane)+": "+e.what()];}
    }
    // FlagBase constructs a separately movable Flag through its template name.
    // Only follow references from the executed host branch. Some archives
    // contain legacy FlagBase declarations whose Flag is specific to a map.
    std::set<std::string> flagObjects;
    for(const auto& placed:initialMode.modePlacements){
        auto found=catalog.objects.find(placed.name);
        if(found==catalog.objects.end()||found->second.type!="flagbase")continue;
        const auto& properties=found->second.properties;
        demand(properties.count("flagtemplate"),"Missing FlagBase.flagTemplate on "+placed.name);
        auto target=canonical(properties.at("flagtemplate"));
        demand(catalog.objects.count(target)&&catalog.objects.at(target).type=="flag",
               "Unresolved Flag template "+target+" on "+placed.name);
        flagObjects.insert(placed.name);flagObjects.insert(target);
    }
    for(const auto& [name,object]:catalog.objects)if(object.type=="controlpoint"||flagObjects.count(name)) {
        VehicleModels::ControlPointRender render;render.model.name=name;
        auto geometryNode=[&](VehicleNode& node,const std::string& key) {
            if(key.empty())return;
            const auto found=catalog.geometries.find(key);
            if(found==catalog.geometries.end()) {
                // ControlPoint inherits the same SimpleObject constructor and
                // runtime geometry setter as ordinary vehicle objects. Unknown
                // plain names return false without replacing any component.
                demand(key.find(':')==std::string::npos,node.source+":"+std::to_string(node.sourceLine)+": unrecovered dynamic control-point geometry "+key);
                ++out.omitted[node.source+":"+std::to_string(node.sourceLine)+": control point "+render.model.name+" node "+node.name+" references missing geometry "+key];
                return;
            }
            const auto& g=found->second;
            demand(g.type=="standardmesh"||g.type=="animatedmesh","Unsupported control-point geometry type");
            const auto path=vehicleMeshPath(assets,prefix,g.file);
            if(!out.meshes.count(path))out.meshes.emplace(path,mesh(assets,path,false,levelTextures));
            node.mesh=path;node.meshScale=g.scale;node.standardGeometryFile=g.type=="standardmesh"?std::optional<std::string>{g.authoredFile}:std::nullopt;
            node.animatedSkin=g.type=="animatedmesh"?g.skin:std::string{};
        };
        std::function<void(const std::string&,int,M4,unsigned)> add;
        add=[&](const std::string& name,int parent,M4 relative,unsigned depth) {
            demand(depth<32,"Control-point template recursion");const auto& object=catalog.objects.at(name);
            if(catalog.invalid.count(name))throw std::runtime_error(catalog.invalid.at(name));
            demand(object.type=="controlpoint"||object.type=="animatedbundle"||object.type=="simpleobject"||object.type=="bundle"||
                   (parent<0&&flagObjects.count(name)),("Unsupported control-point child: "+object.type).c_str());
            VehicleNode node;node.name=name;node.type=object.type;node.source=object.source;node.sourceLine=object.sourceLine;
            node.parent=parent;node.relative=relative;node.properties=object.properties;node.soundScripts=object.soundScripts;node.collisionGroups=object.collisionGroups;
            geometryNode(node,object.geometry);int index=int(render.model.nodes.size());render.model.nodes.push_back(std::move(node));
            for(const auto& child:object.children)add(child.name,index,placementTransform(child.position,child.rotation,child.scale),depth+1);
        };
        add(name,-1,matrix_identity_float4x4,0);render.model.updateTransforms();
        if(render.model.nodes.size()>1&&render.model.nodes[1].type=="animatedbundle")for(const auto& [team,geometry]:object.teamGeometry) {
            auto replacement=render.model.nodes[1];geometryNode(replacement,geometry);
            render.teamGeometry.emplace(team,std::move(replacement));
        }
        out.controlPoints.emplace(name,std::move(render));
    }
    for(const auto& [name,object]:catalog.objects){
        if(!object.properties.count("destroyed"))continue;
        try {
            if(std::stof(object.properties.at("destroyed"))==0)continue;
            VehicleModel model;model.name=name;
            std::set<std::string> ancestors;
            auto add=[&](auto&& self,const std::string& childName,int parent,M4 relative)->void{
                auto found=catalog.objects.find(childName);
                demand(found!=catalog.objects.end(),"Missing emitted object child "+childName);
                const auto& source=found->second;
                if(auto error=catalog.invalid.find(childName);error!=catalog.invalid.end())throw std::runtime_error(error->second);
                const bool effect=source.type=="effectbundle"||source.type=="emitter";
                demand(source.type=="simpleobject"||source.type=="bundle"||(parent>=0&&effect),
                    "Unsupported emitted object class "+source.type+" in "+childName);
                VehicleNode node;node.name=childName;node.type=source.type;node.source=source.source;
                node.sourceLine=source.sourceLine;node.properties=source.properties;node.collisionGroups=source.collisionGroups;
                node.parent=parent;node.relative=relative;
                if(!effect&&!source.geometry.empty()){
                    auto g=catalog.geometries.find(source.geometry);
                    demand(g!=catalog.geometries.end(),"Missing emitted object geometry "+source.geometry);
                    demand(g->second.type=="standardmesh","Unsupported emitted geometry class "+g->second.type);
                    node.mesh=vehicleMeshPath(assets,prefix,g->second.file);node.meshScale=g->second.scale;
                    node.standardGeometryFile=g->second.authoredFile;
                }
                const int index=int(model.nodes.size());model.nodes.push_back(std::move(node));
                if(effect)return; // ParticleEffects owns the effect subtree and its clocks.
                demand(ancestors.insert(childName).second,"Recursive emitted object child "+childName);
                demand(source.childVariants.empty(),"Emitted object has unresolved child variants in "+childName);
                for(size_t i=0;i<source.children.size();++i){
                    const auto& child=source.children[i];
                    if(auto error=source.invalidChildren.find(i);error!=source.invalidChildren.end())throw std::runtime_error(error->second);
                    self(self,child.name,index,placementTransform(child.position,child.rotation,child.scale));
                }
                ancestors.erase(childName);
            };
            add(add,name,-1,matrix_identity_float4x4);model.updateTransforms();
            out.emittedObjects.emplace(name,std::move(model));
        }catch(const std::exception& e){out.emittedObjectIssues[name]=object.source+":"+std::to_string(object.sourceLine)+": "+name+": "+e.what();}
    }
    return out;
}
}
