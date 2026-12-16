// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene.hpp"
#include "bfv_forest.hpp"
#include "tree_mesh_stream.hpp"
#include "tree_sway_commands.hpp"
#include "engine_uniform.hpp"
#include "collision_geometry.hpp"
#include "sound_script_path.hpp"
#include "console_vector.hpp"
#include "geometry_scale.hpp"
#include "template_mask_console.hpp"
#include "binary.hpp"
#include "soldier_look.hpp"
#include "collision_transform.hpp"
#include "console_arguments.hpp"
#include "template_child_transform.hpp"
#include "level_textures.hpp"
#include "level_object_scripts.hpp"
#include "standard_mesh_material.hpp"
#include <algorithm>
#include <functional>
#include <sstream>
#include <set>
#include <regex>
using namespace simd;
namespace bf {
static V3 vec(Reader& r){float x=r.f32(),y=r.f32(),z=r.f32();return {x,y,z};}
static void collisionTriangles(Mesh& mesh) {
    if(mesh.collisionLods.empty())return;
    const auto& data=mesh.collisionLods.front();
    for(const auto& face:data.faces)mesh.collision.push_back({data.vertices[face.vertices[0]].position,
        data.vertices[face.vertices[1]].position,data.vertices[face.vertices[2]].position,face.material});
}
Mesh decodeStandardMesh(const Bytes& bytes,bool omitInvalidUvTriangles,NonfiniteMeshUv nonfiniteUv) {
    Reader r{bytes};auto version=r.u32();demand(version==9||version==10,"Unsupported StandardMesh version");
    r.u32();Mesh result;result.bounds.minimum=vec(r);result.bounds.maximum=vec(r);if(version==10)result.objectLightmap=r.u8()!=0;
    auto collisions=r.count(16);
    for(uint32_t i=0;i<collisions;++i) {
        auto size=r.u32();r.need(size);size_t end=r.p+size;
        result.collisionLods.push_back(size?readCollisionMesh(r,end):CollisionMeshData{});
        demand(r.p==end,"Unconsumed collision section data");
    }
    collisionTriangles(result);
    auto lods=r.count(32);demand(lods>0,"No StandardMesh LOD");auto materials=r.count(1024);
    struct Header {std::string name;uint32_t type,stride,nv,ni;size_t auxiliary=0;};std::vector<Header> headers;
    for(uint32_t i=0;i<materials;++i){Header h;h.name=r.string();r.skip(12);h.type=r.u32();auto layout=r.u32();h.stride=r.u32();h.nv=r.count(65536);h.ni=r.count(3000000);r.u32();
        const bool dual=h.type==4&&layout==1041&&h.stride==64;
        demand((h.type==4||h.type==5) && (h.stride==32||h.stride==40||dual),"Unsupported mesh vertex layout");headers.push_back(h);}
    // Imported meshes leave the old-client geometry and shadow stream intact.
    // Their footer indexes original auxiliary streams for all visual LODs.
    constexpr size_t footerSize=12;
    if(bytes.size()>=footerSize&&!std::memcmp(bytes.data()+bytes.size()-8,"OB42BFV1",8)){
        const size_t end=bytes.size()-footerSize;
        Reader footer{bytes,end};
        Reader table{bytes,footer.u32(),end};
        demand(table.p>=r.p,"Invalid BFV vertex stream table");
        r.limit=table.p;
        const auto count=table.count(32*4096);
        for(uint32_t i=0;i<count;++i){const auto lod=table.u32(),material=table.u32(),vertices=table.count(65536);
            demand(lod<lods,"Invalid BFV vertex stream LOD");
            if(!lod){
                demand(material<headers.size(),"Invalid BFV vertex stream material");auto& h=headers[material];
                demand(h.nv==vertices&&h.stride==32&&!h.auxiliary,"Invalid BFV material vertex stream");
                h.auxiliary=table.p;
            }
            table.skip(size_t(vertices)*32);
        }
        demand(table.p==end,"Invalid BFV vertex stream table size");
    }
    for(auto& h:headers) {
        MeshPart part;part.material=canonical(h.name);r.need(size_t(h.nv)*h.stride+size_t(h.ni)*2);
        for(uint32_t j=0;j<h.nv;++j){MeshVertex v;v.position=vec(r);v.normal=vec(r);
            for(unsigned axis=0;axis<2;++axis) {
                if(!omitInvalidUvTriangles&&nonfiniteUv==NonfiniteMeshUv::Reject)v.uv[axis]=r.f32();
                else {uint32_t bits=r.u32();float value;std::memcpy(&value,&bits,4);v.uv[axis]=value;}
            }
            // Only lightmapped meshes have the longer vertices.
            if(h.stride==40)for(unsigned axis=0;axis<2;++axis){uint32_t bits=r.u32();float value;std::memcpy(&value,&bits,4);v.lightmapUv[axis]=std::isfinite(value)?value:0;}
            part.vertices.push_back(v);}
        if(h.stride==64||h.auxiliary){
            Reader stream{bytes,h.auxiliary?h.auxiliary:r.p};
            part.tangentFrame.reserve(h.nv);
            for(uint32_t j=0;j<h.nv;++j){
                stream.skip(8); // Auxiliary UV, followed by two independent directions.
                const auto tangent=vec(stream),bitangent=vec(stream);
                part.tangentFrame.push_back({tangent,bitangent});
            }
            if(h.stride==64)r.p=stream.p;
        }
        std::vector<uint32_t> values;for(uint32_t j=0;j<h.ni;++j){auto ix=r.u16();demand(ix<h.nv,"Render index out of range");values.push_back(ix);}
        if(h.type==4){demand(h.ni%3==0,"Triangle list is incomplete");part.indices=std::move(values);}
        else for(size_t j=2;j<values.size();++j){auto a=values[j-2],b=values[j-1],c=values[j];if(a!=b&&b!=c&&a!=c){if(j&1)std::swap(a,b);part.indices.insert(part.indices.end(),{a,b,c});}}
        if(omitInvalidUvTriangles) {
            // Some retail vehicle assets contain referenced NaN texture
            // coordinates. Keep valid triangles verbatim and report omissions;
            // do not invent UVs or claim to reproduce undefined GPU sampling.
            std::vector<uint32_t> kept;std::vector<bool> used(part.vertices.size());
            for(size_t j=0;j<part.indices.size();j+=3) {
                bool valid=true;for(unsigned k=0;k<3;++k){auto uv=part.vertices[part.indices[j+k]].uv;valid&=std::isfinite(uv.x)&&std::isfinite(uv.y);}
                if(!valid){++result.omittedInvalidUvTriangles;continue;}
                for(unsigned k=0;k<3;++k){auto index=part.indices[j+k];kept.push_back(index);used[index]=true;}
            }
            std::vector<MeshVertex> vertices;std::vector<uint32_t> remap(part.vertices.size());
            std::vector<MeshTangentFrame> tangentFrame;
            for(size_t j=0;j<part.vertices.size();++j)if(used[j]){
                remap[j]=uint32_t(vertices.size());vertices.push_back(part.vertices[j]);
                if(!part.tangentFrame.empty())tangentFrame.push_back(part.tangentFrame[j]);
            }
            part.tangentFrame=std::move(tangentFrame);
            for(auto& index:kept)index=remap[index];part.indices=std::move(kept);part.vertices=std::move(vertices);
        }
        if(omitInvalidUvTriangles&&part.indices.empty())continue;
        result.parts.push_back(std::move(part));
    }
    return result;
}
Mesh decodeTreeMesh(const Bytes& bytes) {
    auto tree=readTreeMeshStream(bytes);demand(tree.angles>0,"Missing tree angles");
    Mesh result;result.bounds=tree.bounds;result.collisionLods.push_back(std::move(tree.collision));collisionTriangles(result);
    const auto nv=tree.vertices,ni=tree.indices;Reader r{bytes,tree.vertexOffset};std::vector<MeshVertex> vertices;
    for(uint32_t i=0;i<nv;++i){MeshVertex v;v.position=vec(r);v.normal=vec(r);r.u32();v.uv={r.f32(),r.f32()};v.spriteOffset={r.f32(),r.f32()};vertices.push_back(v);}
    r.p=tree.indexOffset;std::vector<uint32_t> indices;
    for(uint32_t i=0;i<ni;++i){auto ix=r.u16();demand(ix<nv,"Tree render index out of range");indices.push_back(ix);}
    for(size_t type=0;type<3;++type)for(const auto& g:tree.groups[type]){demand(g.indexStart<=ni && uint64_t(g.faces)*3<=ni-g.indexStart,"Tree group outside index data");MeshPart p;p.texture=canonical(g.texture)+".dds";
        // TreeMesh::realDraw 0x32f27c..0x32f5d8 draws group 1 before
        // enabling the foliage alpha test. A shared texture is not a material.
        p.alphaTest=type!=1;
        p.twoSided=true; // Preserve the existing TreeMesh draw path; separate from StandardMesh RS.
        // One index ordering is sufficient; the other angles sort the same leaves for blending.
        std::map<uint32_t,uint32_t> remap;
        for(uint32_t i=0;i<g.faces*3;++i){auto ix=indices[g.indexStart+i];if(!remap.count(ix)){auto v=vertices[ix];if(type!=2)v.spriteOffset={0,0};remap[ix]=uint32_t(p.vertices.size());p.vertices.push_back(v);}p.indices.push_back(remap.at(ix));}
        result.parts.push_back(std::move(p));
    }
    return result;
}
static std::vector<std::pair<std::string,std::string>> commands(const std::string& text,std::vector<size_t>* sourceLines=nullptr) {
    std::vector<std::pair<std::string,std::string>> result;std::istringstream in(text);std::string line;bool block=false;size_t lineNumber=0;
    while(std::getline(in,line)){++lineNumber;std::istringstream ls(line);std::string cmd,args;ls>>cmd;cmd=canonical(cmd);
        if(cmd=="beginrem"){block=true;continue;}if(cmd=="endrem"){block=false;continue;}if(block||cmd.empty()||cmd=="rem")continue;
        std::getline(ls,args);auto start=args.find_first_not_of(" \t\r");if(start==std::string::npos){result.emplace_back(cmd,"");if(sourceLines)sourceLines->push_back(lineNumber);continue;}
        args=args.substr(start,args.find_last_not_of(" \t\r")-start+1);
        if(cmd=="objecttemplate.addtemplate"){
            // The registered BundleTemplate wrapper (0x182fb4) requires one argument.
            auto words=originalConsoleArguments(args);if(words.size()!=1)continue;
            args=std::move(words.front());
        }else if(cmd!="objecttemplate.setposition"&&cmd!="objecttemplate.setrotation"&&args.size()>1&&args.front()=='"'&&args.back()=='"')args=args.substr(1,args.size()-2);
        result.emplace_back(cmd,args);if(sourceLines)sourceLines->push_back(lineNumber);
    }return result;
}
std::vector<Placement> parsePlacements(const std::string& text){
    std::vector<Placement> result;
    for(auto& [cmd,args]:commands(text)){
        if(cmd=="object.create")result.push_back({canonical(args)});
        else if(!result.empty()){
            if(cmd=="object.absoluteposition")result.back().position=originalConsoleVector3(args);
            if(cmd=="object.rotation")result.back().rotation=originalConsoleVector3(args);
            if(cmd=="object.geometry.scale"){
                result.back().scale=originalGeometryScale(args,"Object.geometry.scale");
                result.back().hasGeometryScale=true;
            }
        }
    }return result;
}
M4 transform(V3 p,V3 rot,V3 scale) {
    const float k=3.141592653589793f/180;rot*=k;
    float a=rot.x,b=rot.y,c=rot.z;
    M4 yaw{float4{cosf(a),0,-sinf(a),0},float4{0,1,0,0},float4{sinf(a),0,cosf(a),0},float4{0,0,0,1}};
    M4 pitch{float4{1,0,0,0},float4{0,cosf(b),sinf(b),0},float4{0,-sinf(b),cosf(b),0},float4{0,0,0,1}};
    M4 roll{float4{cosf(c),sinf(c),0,0},float4{-sinf(c),cosf(c),0,0},float4{0,0,1,0},float4{0,0,0,1}};
    M4 s{float4{scale.x,0,0,0},float4{0,scale.y,0,0},float4{0,0,scale.z,0},float4{0,0,0,1}};
    auto m=roll*pitch*yaw*s;m.columns[3]={p.x,p.y,p.z,1};return m;
}
static V3 point(const M4& m,V3 p){auto v=m*float4{p.x,p.y,p.z,1};return {v.x,v.y,v.z};}
M4 placementTransform(V3 p,V3 angles,V3 scale) {
    // Object::setRotation 0x8342f0..0x834340 and BundleTemplate::setRotation
    // 0x197b3c..0x197b88: yaw, pitch, roll about the CURRENT local axes.
    auto r=matrix_identity_float3x3;
    for(unsigned i:{1u,0u,2u})r=originalRotateAboutAxis(r,r.columns[i],angles[i==1?0:i==0?1:2]);
    auto result=matrix_identity_float4x4;
    for(unsigned i=0;i<3;++i)result.columns[i].xyz=r.columns[i]*scale[i];
    result.columns[3].xyz=p;return result;
}
Scene Scene::load(Vfs& assets,const std::string& prefix,const Terrain* terrain) {
    struct Geometry {
        std::string type,file;V3 scale={1,1,1};
        TreeSwaySettings sway;
    };
    // This is the rendered scenery projection. Its private stream uses the engine's
    // generator without advancing either a hosted game or a remote content replay.
    uint32_t renderRandom=originalEngineRandomSeed;
    const auto treeUniform=[&]{return originalEngineUniform(renderRandom);};
    OriginalConsoleBoolArgument swayEnable,rendererSwayEnable;
    struct Template {std::string type,geometry;std::vector<Placement> children;uint32_t collisionGroups=0;float obstacleDamage=5;std::optional<SupplyDepotDefinition> supply;std::string source;bool hasArmor=false;
        std::map<std::string,std::string> properties;std::vector<std::string> soundScripts;
        std::vector<std::pair<std::string,std::string>> areaCommands;};
    std::map<std::string,std::string> invalidTemplates;
    std::map<std::string,Geometry> geometry;std::map<std::string,Template> objects;
    Scene scene;TemplateMaskConsole masks(assets);int activeMember=0;
    const LevelTexturePaths levelTextures(assets,prefix);
    // All admitted declarations share this parser. Global template discovery
    // remains the existing declarative projection, not original mod activation.
    auto declaration=[&](const std::string& name,size_t line,const std::string& cmd,const std::string& args,std::string& activeGeo,std::string& activeObj) {
            try {
            if(cmd=="const"||cmd=="objecttemplate.addtocollisiongroup"){
                auto mask=masks.execute({name,line},cmd,args,!activeObj.empty(),scene.scriptDiagnostics);
                if(mask){
                    auto& object=objects[activeObj];
                    object.collisionGroups|=mask->bits;
                    object.properties["addtocollisiongroup"]=mask->text;
                }
            }else if(cmd=="lodselectortemplate.create"){
                std::istringstream input(args);std::string type,selector;
                if(input>>type>>selector)scene.lodSelectorClasses[canonical(selector)]=originalLodSelectorClass(canonical(type));
            }else if(cmd=="geometrytemplate.create"){
                std::istringstream in(args);std::string type,key;in>>type>>key;activeGeo=canonical(key);
                if(geometry.count(activeGeo))activeGeo.clear();
                else{
                    auto& value=geometry[activeGeo];value.type=canonical(type);
                    if(value.type=="treemesh")value.sway.direction=originalTreeSwayDirection(treeUniform);
                }
            }
            else if(cmd=="geometrytemplate.active"){activeGeo=canonical(args);if(!geometry.count(activeGeo))activeGeo.clear();}
            else if(!activeGeo.empty() && cmd=="geometrytemplate.file"&&!args.empty())geometry[activeGeo].file=canonical(args);
            else if(!activeGeo.empty() && cmd=="geometrytemplate.scale")geometry[activeGeo].scale=originalGeometryTemplateScale(args);
            else if(!activeGeo.empty()&&cmd.rfind("geometrytemplate.sway",0)==0&&geometry[activeGeo].type=="treemesh"){
                const auto key=cmd.substr(17);
                if(isTreeSwayProperty(key))setTreeSwayProperty(geometry[activeGeo].sway,key,args,swayEnable,treeUniform);
            }
            else if(cmd=="objecttemplate.create"){std::istringstream a(args);std::string type,key;a>>type>>key;activeObj=canonical(key);if(objects.count(activeObj)){activeObj.clear();return;}objects[activeObj]=Template{};objects[activeObj].type=canonical(type);objects[activeObj].source=name;if(canonical(type)=="supplydepot")objects[activeObj].supply.emplace();}
            else if(cmd=="objecttemplate.active"){activeObj=canonical(args);if(!objects.count(activeObj))activeObj.clear();}
            else if(!activeObj.empty()) {
                auto& object=objects[activeObj];
                if(cmd.rfind("objecttemplate.",0)==0) {
                    const auto property=cmd.substr(15);object.properties[property]=args;
                    if(property=="loadsoundscript")object.soundScripts.push_back(originalSoundScriptPath(name,args));
                    if(property=="addlinepoint"||property=="triggerradius")object.areaCommands.emplace_back(property,args);
                }
                if(object.supply&&cmd.rfind("objecttemplate.",0)==0)object.supply->command(cmd.substr(15),args);
                if(cmd=="objecttemplate.hasarmor")object.hasArmor=std::stoi(args)!=0;
                if(cmd=="objecttemplate.geometry")object.geometry=canonical(args);
                else if(cmd=="objecttemplate.setdamage"&&object.type=="obstacle") {
                    std::istringstream value(args);std::string extra;
                    demand(bool(value>>object.obstacleDamage)&&!(value>>extra)&&std::isfinite(object.obstacleDamage),"Invalid obstacle damage");
                }
                else if(cmd=="objecttemplate.addtemplate"){
                    object.children.push_back({canonical(args)});
                    activeMember=int(object.children.size())-1;
                }else if(cmd=="objecttemplate.setactivetemplate"){
                    const auto words=originalConsoleArguments(args);int member;
                    if(words.size()==1&&(std::istringstream(words[0])>>member)&&member>=0&&size_t(member)<object.children.size())
                        activeMember=member;
                }else if(cmd=="objecttemplate.setposition"||cmd=="objecttemplate.setrotation"){
                    applyTemplateChildTransform(cmd.substr(15),args,activeMember,object.children);
                }
            }
            }catch(const std::exception& e){
                if(cmd=="const")scene.scriptDiagnostics.push_back(name+":"+std::to_string(line)+": "+e.what());
                else invalidTemplates[activeObj.empty()?activeGeo:activeObj]=name+": "+e.what();
            }
    };
    // Map Init.con can extend a mod's existing repair list. This projection
    // reads the map first for local template precedence and discovers global
    // definitions afterwards. Retain the evaluated arguments in script order
    // until the depot exists. Never re-run includes or map conditions.
    struct RepairAddition {std::string depot,args,source;size_t line;};
    std::vector<RepairAddition> repairAdditions;
    std::string levelGeometry,levelObject,pendingGlobal;
    AiStartupConsole console([&](const std::string& name)->std::optional<std::string>{
        if(!assets.contains(name))return {};
        return assets.text(name);
    },[&](const AiStartupCommand& command){
        const auto name=originalArchivePath(command.source.file);
        const auto key=canonical(command.name);
        if(key=="treerenderer.swayenable"||key=="treerenderer.setswayenable"){
            if(command.args.size()==1)scene.treeSwayEnabled=rendererSwayEnable.extract(command.args[0]);
        }else if(key=="environmentsound.load"){
            if(command.args.size()==1)scene.environmentSoundScripts.push_back(canonical(
                (std::filesystem::path(name).parent_path()/command.args.front()).lexically_normal().generic_string()));
        }else{
            for(const auto& [cmd,args]:commands(key+" "+levelCommandArguments(command.args))){
                if(cmd=="objecttemplate.active"||cmd=="objecttemplate.create")pendingGlobal.clear();
                if(cmd=="objecttemplate.addvehicletype"&&!pendingGlobal.empty()){
                    repairAdditions.push_back({pendingGlobal,args,name,command.source.line});
                    continue;
                }
                declaration(name,command.source.line,cmd,args,levelGeometry,levelObject);
                if(cmd=="objecttemplate.active"&&levelObject.empty())pendingGlobal=canonical(args);
            }
        }
        return AiStartupCommandResult{AiStartupCommandStatus::Applied,{}};
    });
    console.relativePaths=true;console.constant=originalAiStartupConstant;
    console.retainExternalConstantNames=true;
    console.readProperty=[&](const std::string& key){return assets.levelScriptMode.readProperty(key);};
    const auto treeRendererSetting=[](const std::string& key){
        return key=="treerenderer.swayenable"||key=="treerenderer.setswayenable";
    };
    // Setup enables tree sway, executes the shared world script, and later
    // executes the level script. Either script can override the switch.
    console.projectCommand=treeRendererSetting;
    if(!prefix.empty()&&assets.contains("bf1942/game/init.con"))console.run({"bf1942/game/init.con"});
    console.projectCommand=[&](const std::string& key){
        return treeRendererSetting(key)||key=="environmentsound.load"||key.rfind("objecttemplate.",0)==0||
            key.rfind("geometrytemplate.",0)==0||key.rfind("lodselectortemplate.",0)==0;
    };
    runLevelObjectScripts(assets,prefix,console);
    const auto forestTemplates=prefix+"/growth/forestobjects.con";
    if(assets.contains(forestTemplates)){
        std::string activeGeo,activeObj;
        std::vector<size_t> lines;size_t i=0;
        for(const auto& [cmd,args]:commands(assets.text(forestTemplates),&lines))
            declaration(forestTemplates,lines[i++],cmd,args,activeGeo,activeObj);
    }
    for(const auto& d:console.diagnostics)scene.scriptDiagnostics.push_back(
        d.source.file+":"+std::to_string(d.source.line)+": "+d.message);
    auto names=assets.names();
    for(const auto& name:names) {
        if(name.rfind("objects/",0)!=0||name.size()<15)continue;
        const bool geometryFile=name.size()>=15&&name.substr(name.size()-15)=="/geometries.con";
        const bool objectFile=name.size()>=12&&name.substr(name.size()-12)=="/objects.con"&&name.find("/ai/")==std::string::npos;
        if(!geometryFile&&!objectFile)continue;
        std::string activeGeo,activeObj;
        TemplateMaskConsole::Scope scope(masks);
        std::vector<size_t> lines;size_t i=0;
        for(const auto& [cmd,args]:commands(assets.text(name),&lines))declaration(name,lines[i++],cmd,args,activeGeo,activeObj);
    }
    for(const auto& addition:repairAdditions){
        auto it=objects.find(addition.depot);
        // A later level-local create cannot satisfy an earlier failed lookup.
        if(it==objects.end()||!it->second.supply||it->second.source.rfind("objects/",0)!=0)continue;
        std::string active=addition.depot,geometryName;
        declaration(addition.source,addition.line,"objecttemplate.addvehicletype",addition.args,geometryName,active);
    }
    for(const auto& [name,object]:objects){
        auto& hierarchy=scene.aiHierarchy[name];hierarchy.type=object.type;
        const auto found=object.properties.find("aitemplate");
        if(found!=object.properties.end())hierarchy.aiTemplate=found->second;
        for(const auto& child:object.children)hierarchy.children.push_back(child.name);
    }
    auto placements=parsePlacements(assets.text(prefix+"/staticobjects.con"));
    scene.placementCount=placements.size();
    std::set<std::string> failed;
    uint64_t nextObjectId=1;
    std::function<void(const Placement&,int,int,uint64_t,bool)> add;
    add=[&](const Placement& placement,int parentIndex,int depth,uint64_t rootId,bool ancestorHasArmor) {
        const auto& name=placement.name;
        demand(depth<32,"Object template nesting exceeds limit");
        if(invalidTemplates.count(name)){++scene.skipped[invalidTemplates.at(name)];return;}
        auto it=objects.find(name);
        if(it==objects.end()){++scene.skipped["template: "+name];return;}
        auto& object=it->second;const uint64_t objectId=nextObjectId++;if(!rootId)rootId=objectId;
        // Object.geometry.scale calls setScale on the selected mesh (0x31b530).
        // Child object transforms inherit the rigid pose, including translation.
        const M4 relative=placementTransform(placement.position,placement.rotation);
        const M4 parent=parentIndex<0?relative:originalMatrixMultiply(relative,scene.objects.at(parentIndex).world);
        const size_t objectIndex=scene.objects.size();
        scene.objects.push_back({name,object.type,object.source,objectId,rootId,parentIndex,relative,parent,object.properties,object.soundScripts,object.areaCommands});
        ancestorHasArmor|=object.hasArmor;
        if(object.supply)scene.supplies.push_back({name,object.source,*object.supply,parent,objectId,rootId,ancestorHasArmor});
        if(!object.geometry.empty()) {
            auto g=geometry.find(object.geometry);
            if(g==geometry.end()){++scene.skipped["geometry: "+object.geometry];}
            else if(invalidTemplates.count(object.geometry)){++scene.skipped[invalidTemplates.at(object.geometry)];}
            else if(g->second.type!="standardmesh" && g->second.type!="treemesh"){++scene.skipped["type "+g->second.type+": "+object.geometry];}
            else {
                bool tree=g->second.type=="treemesh";
                std::string directory=tree?"treemesh/":"standardmesh/",extension=tree?".tm":".sm";
                auto meshName=g->second.file;if(meshName.rfind(directory,0)!=0)meshName=directory+meshName;
                if(meshName.size()<3||meshName.substr(meshName.size()-3)!=extension)meshName+=extension;
                meshName=resolveLevelFile(assets,prefix,meshName);
                scene.authoredMeshFiles.emplace(meshName,g->second.file);
                if(!scene.meshes.count(meshName)&&!failed.count(meshName)) {
                    try {
                        // Original loadLod86b8cc copies/endian-swaps the vertex
                        // buffer verbatim. Some authored scenery has NaN UVs;
                        // retain those bits and triangles without changing the
                        // finite position/normal/bounds or index checks.
                        auto mesh=tree?decodeTreeMesh(assets.read(meshName)):
                            decodeStandardMesh(assets.read(meshName),false,NonfiniteMeshUv::PreserveOriginal);
                        auto rsName=standardMeshMaterialPath(assets,prefix,meshName.substr(0,meshName.size()-3)+".rs");
                        std::string rs=assets.contains(rsName)?assets.text(rsName):"";
                        if(tree)for(auto& part:mesh.parts)part.texture=levelTextures.resolve(assets,part.texture);
                        else applyStandardMeshMaterialScript(mesh,assets,levelTextures,rs);
                        scene.meshes.emplace(meshName,std::move(mesh));
                    }catch(const std::exception& e){failed.insert(meshName);++scene.skipped[meshName+": "+e.what()];}
                }
                if(scene.meshes.count(meshName)){
                    const V3 scale=placement.hasGeometryScale?placement.scale:g->second.scale;
                    scene.instances.push_back({meshName,parent*transform(V3{0,0,0},V3{0,0,0},scale),name,bool(object.collisionGroups&4),object.type,objectId,rootId,object.obstacleDamage,objectIndex,scale,false,0,object.collisionGroups,g->second.scale,g->first});
                    if(tree){
                        const auto phases=originalTreeSwayPhases(treeUniform);
                        if(g->second.sway.enabled)scene.instances.back().treeSway=SceneTreeSway{g->second.sway,phases};
                    }
                }
            }
        }
        size_t n=object.type=="lodobject"?std::min<size_t>(1,object.children.size()):object.children.size();
        for(size_t i=0;i<n;++i)add(object.children[i],int(objectIndex),depth+1,rootId,ancestorHasArmor);
    };
    for(const auto& p:placements)add(p,-1,0,0,false);
    if(assets.contains(prefix+"/growth/overgrowth.wst")){
        std::optional<Terrain> ownedTerrain;
        if(!terrain) {
            ownedTerrain=Terrain::load(assets,std::filesystem::path(prefix).filename().string());
            terrain=&*ownedTerrain;
        }
        loadBfvForest(scene,assets,*terrain,levelTextures,[&](const std::string& name) {
            const auto o=objects.find(name);
            demand(o!=objects.end(),("Missing BFV forest object "+name).c_str());
            const auto& definition=o->second;
            const auto g=geometry.find(definition.geometry);
            demand(g!=geometry.end()&&g->second.type=="standardmesh",("Invalid BFV forest geometry "+definition.geometry).c_str());
            return BfvForestObject{name,definition.type,definition.source,g->second.file,
                                   definition.properties,definition.collisionGroups};
        });
    }
    for(size_t index=0;index<scene.instances.size();++index) {
        auto& inst=scene.instances[index];
        auto& mesh=scene.meshes.at(inst.mesh);if(mesh.collision.empty())continue;
        Collider c;c.sceneInstance=index;c.low={INFINITY,INFINITY,INFINITY};c.high={-INFINITY,-INFINITY,-INFINITY};
        for(auto& t:mesh.collision){Triangle world{point(inst.matrix,t.a),point(inst.matrix,t.b),point(inst.matrix,t.c),t.material};c.triangles.push_back(world);for(auto v:{world.a,world.b,world.c}){c.low=simd_min(c.low,v);c.high=simd_max(c.high,v);}}
        scene.colliders.push_back(std::move(c));
    }
    return scene;
}
const M4& Scene::objectWorld(uint64_t objectId) const {
    demand(objectId&&objectId<=objects.size()&&objects[objectId-1].objectId==objectId,"Unknown scenery object identity");
    return objects[objectId-1].world;
}
// Closest point on a triangle, including edge and vertex Voronoi regions.
static V3 closest(V3 p,const Triangle& t) {
    V3 ab=t.b-t.a,ac=t.c-t.a,ap=p-t.a;float d1=dot(ab,ap),d2=dot(ac,ap);
    if(d1<=0&&d2<=0)return t.a;V3 bp=p-t.b;float d3=dot(ab,bp),d4=dot(ac,bp);if(d3>=0&&d4<=d3)return t.b;
    float vc=d1*d4-d3*d2;if(vc<=0&&d1>=0&&d3<=0)return t.a+ab*(d1/(d1-d3));
    V3 cp=p-t.c;float d5=dot(ab,cp),d6=dot(ac,cp);if(d6>=0&&d5<=d6)return t.c;
    float vb=d5*d2-d1*d6;if(vb<=0&&d2>=0&&d6<=0)return t.a+ac*(d2/(d2-d6));
    float va=d3*d6-d5*d4;if(va<=0&&(d4-d3)>=0&&(d5-d6)>=0)return t.b+(t.c-t.b)*((d4-d3)/((d4-d3)+(d5-d6)));
    float sum=va+vb+vc;if(std::abs(sum)<1e-12f)return t.a;return t.a+ab*(vb/sum)+ac*(vc/sum);
}
V3 Scene::moveCapsule(V3 feet,V3 delta,float radius,float height) const {
    int steps=std::max(1,int(std::ceil(length(delta)/(radius*0.5f))));steps=std::min(steps,128);
    for(int s=0;s<steps;++s){feet+=delta/float(steps);
        for(int iteration=0;iteration<3;++iteration)for(auto& c:colliders){
            if(feet.x+radius<c.low.x||feet.x-radius>c.high.x||feet.z+radius<c.low.z||feet.z-radius>c.high.z||feet.y+height<c.low.y||feet.y>c.high.y)continue;
            for(auto& t:c.triangles)for(float y:{radius,height/2,height-radius}) {
                V3 center=feet+V3{0,y,0},d=center-closest(center,t);float dist=length(d);
                if(dist>0.0001f&&dist<radius)feet+=d*((radius-dist)/dist);
            }
        }
    }return feet;
}
bool Scene::canOccupy(V3 feet,float radius,float height) const {
    if(!std::isfinite(radius)||!std::isfinite(height)||radius<=0||height<2*radius)return false;
    // Densely sampled upright volume, not the original skeleton collision body.
    const int samples=std::max(1,int(std::ceil((height-2*radius)/(radius*0.5f))));
    for(const auto& c:colliders) {
        if(feet.x+radius<c.low.x||feet.x-radius>c.high.x||feet.z+radius<c.low.z||feet.z-radius>c.high.z||feet.y+height<c.low.y||feet.y>c.high.y)continue;
        for(const auto& t:c.triangles)for(int i=0;i<=samples;++i) {
            V3 center=feet+V3{0,radius+(height-2*radius)*float(i)/samples,0};
            if(length(center-closest(center,t))<radius-0.001f)return false;
        }
    }
    return true;
}
float Scene::floorAt(V3 feet,float fallback) const {
    float best=fallback;
    for(auto& c:colliders){if(feet.x<c.low.x||feet.x>c.high.x||feet.z<c.low.z||feet.z>c.high.z)continue;
        for(auto& t:c.triangles){V3 ab=t.b-t.a,ac=t.c-t.a;float den=ab.x*ac.z-ab.z*ac.x;if(std::abs(den)<1e-7f)continue;
            float dx=feet.x-t.a.x,dz=feet.z-t.a.z,u=(dx*ac.z-dz*ac.x)/den,v=(ab.x*dz-ab.z*dx)/den;
            if(u<0||v<0||u+v>1)continue;float y=t.a.y+u*ab.y+v*ac.y;
            if(y<=feet.y+0.4f&&y>best)best=y;
        }
    }return best;
}
}
