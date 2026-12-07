// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.6): the soldiers' and vehicles' own models, built on the headset from the game files.
// See replay_models.h and docs/superpowers/specs/2026-12-07-replay-table-models-build-design.md.
// Vehicles come from the level's spawn templates at rest (highest detail only), and from 0.22.7 any template
// of the mod's catalogue the recording names, split into a group per moving part (turrets, guns, wheels,
// propellers) that openbf42ReplayModelPose turns each frame; soldiers are posed standing with the game's own
// clips and skinned on the CPU, with their kit's worn parts and main weapon.
#import <Foundation/Foundation.h>
#include "replay_models.h"
#include "animated_bundle_model.hpp"
#include "animation_profile.hpp"
#include "collision_transform.hpp"
#include "conquest.hpp"
#include "dds.hpp"
#include "game_mods.hpp"
#include "handheld_model.hpp"
#include "menu_font.hpp"
#include "replay_statics.hpp"
#include "skeletal_animation.hpp"
#include "soldier_body_presentation.hpp"
#include "soldier_inventory.hpp"
#include "soldier_kit_model.hpp"
#include "soldier_model.hpp"
#include "texture_archives.hpp"
#include "vehicle_model.hpp"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>
#include <set>

struct OBRModels {
    struct Group {
        std::string name;                // the node's template, lower case ("" for a soldier)
        int engine=-1;                   // a propeller level's engine
        float x=0,y=0,z=0;               // where it rests relative to its parent group, table frame
        std::vector<bf::replay::StaticBatch> batches; // in the group's own frame
        std::vector<int> textures;       // per batch: index into textures, -1 untextured
    };
    struct Model {
        std::vector<Group> groups;                    // parents first; group 0 the object itself
        std::vector<bf::replay::PoseGroup> pose;      // per group: parent, kind, rest rotation, radius, revs window
        std::vector<bf::replay::GroupPlace> places;   // per group: name and rest place on the root (BF), for parts
        bool turns=false,rolls=false;                 // has groups the recording turns; wheels or propellers
    };
    std::vector<Model> models;       // one per model key, in the recording's order
    std::vector<bf::Image> textures; // shared by every model
    std::vector<bf::Bytes> masks;    // per texture; empty when opaque
    // openbf42ReplayModelPose's memory per object: how far its wheels and propellers have turned, and which
    // group each of its recorded parts turns. And its scratch space, so a frame allocates nothing new.
    struct Motion {int model=-1;bf::replay::PartMotion motion;std::map<int32_t,int> partGroups;};
    std::map<uint32_t,Motion> motion;
    std::vector<OBRPartPose> parts;
    std::vector<std::pair<bool,bf::replay::Quat>> recorded;
    std::vector<bf::replay::GroupPose> posed;
};

namespace {
using Batches=std::map<bf::replay::BatchKey,bf::replay::StaticBatch>;

std::filesystem::path documentsPath(){
    NSURL* documents=[NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    return std::filesystem::path(documents.fileSystemRepresentation);
}
void copyError(const std::string& message,char* error,int errorSize){
    if(!error||errorSize<=0)return;
    const size_t n=std::min(message.size(),size_t(errorSize-1));
    std::memcpy(error,message.data(),n);error[n]=0;
}
// As replay_bridge.mm: BattleView spells mods and levels in lower case.
const bf::GameModDescriptor* findMod(const bf::GameModCatalog& catalog,const std::string& wanted){
    const auto key=bf::canonical(wanted.empty()?std::string("bf1942"):wanted);
    for(const auto& mod:catalog.mods())if(bf::canonical(mod.id)==key)return &mod;
    return nullptr;
}
std::filesystem::path findLevel(const bf::GameModActivation& active,const std::string& level){
    const auto key=bf::canonical(level);
    for(const auto& archive:active.levelArchives())if(bf::canonical(archive.stem().string())==key)return archive;
    return {};
}
// "conquest", "Ctf", "objectivemode.con" or a path: the mode's folder name, lower case.
std::string modeFolder(const char* raw){
    auto mode=bf::canonical(raw?raw:"");
    if(const auto slash=mode.find_last_of('/');slash!=std::string::npos)mode=mode.substr(slash+1);
    if(mode.size()>4&&mode.compare(mode.size()-4,4,".con")==0)mode.resize(mode.size()-4);
    return mode.empty()?std::string("conquest"):mode;
}

// The archives are chosen while a mod is mounted, so the replay's Original/HD choice is set for the mount
// only and the game's own choice is put back straight after.
class TextureChoiceWhileMounting {
    bf::TextureArchiveChoice previous=bf::textureArchiveChoice();
public:
    explicit TextureChoiceWhileMounting(bool hd){bf::setTextureArchiveChoice({documentsPath()/"HD Textures",hd});}
    ~TextureChoiceWhileMounting(){bf::setTextureArchiveChoice(previous);}
    TextureChoiceWhileMounting(const TextureChoiceWhileMounting&)=delete;
    TextureChoiceWhileMounting& operator=(const TextureChoiceWhileMounting&)=delete;
};

// As replay_bridge.mm: DDS decoded at most largestSide; a TGA halved until it fits.
bf::Image decodeTexture(bf::Vfs& assets,const std::string& path,uint32_t largestSide){
    const auto bytes=assets.read(path);
    if(path.size()>=4&&bf::canonical(path.substr(path.size()-4))==".tga"){
        auto image=bf::decodeMenuTGA(bytes);
        while(image.width>largestSide&&image.width%2==0&&image.height%2==0){ // halve by box filter
            bf::Image half{image.width/2,image.height/2,bf::Bytes(size_t(image.width/2)*(image.height/2)*4)};
            for(uint32_t y=0;y<half.height;++y)for(uint32_t x=0;x<half.width;++x)for(int c=0;c<4;++c){
                const auto at=[&](uint32_t px,uint32_t py){return unsigned(image.rgba[(size_t(py)*image.width+px)*4+c]);};
                half.rgba[(size_t(y)*half.width+x)*4+c]=uint8_t((at(x*2,y*2)+at(x*2+1,y*2)+at(x*2,y*2+1)+at(x*2+1,y*2+1)+2)/4);
            }
            image=std::move(half);
        }
        return image;
    }
    return bf::decodeDDS(bytes,largestSide);
}

float finite(float x){return std::isfinite(x)?x:0.f;} // vehicle meshes keep unused NaN texture coordinates

// The batch a mesh part goes into, as the buildings' (replay_bridge.mm loadStatics).
bf::replay::BatchKey batchKey(const bf::MeshPart& part){
    bf::replay::BatchKey key;key.texture=part.texture;key.alphaTest=part.alphaTest&&!part.texture.empty();
    key.alphaRef=part.alphaTestRef;key.twoSided=part.twoSided;key.transparent=part.transparent;
    return key;
}
// A placement as the game's renderer draws a part (viewer.mm drawVehicle): the world matrix with each of
// its axes stretched by the geometry's scale. Column-major (m[c*4+r]) for addStaticPart.
void columnMajor(const bf::M4& world,bf::V3 scale,float (&m)[16]){
    for(int c=0;c<4;++c)for(int r=0;r<4;++r)m[c*4+r]=world.columns[c][r]*(c<3?scale[c]:1.f);
}
// A rigid mesh, placed in the model's own metres, into the batches in the table's handedness.
void addMesh(Batches& batches,const bf::Mesh& mesh,const bf::M4& world,bf::V3 scale){
    float m[16];columnMajor(world,scale,m);
    std::vector<bf::replay::VertexIn> vertices;
    for(const auto& part:mesh.parts){
        if(part.indices.empty()||part.vertices.empty())continue;
        vertices.clear();vertices.reserve(part.vertices.size());
        for(const auto& v:part.vertices)
            vertices.push_back({v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z,finite(v.uv.x),finite(v.uv.y)});
        bf::replay::addStaticPart(batches,batchKey(part),vertices,part.indices,m,bf::replay::TableFrame{0,0});
    }
}

// A mesh's parts end to end: 3 floats per vertex, and triangle indices into them (a bad index made
// out of range so the normals skip it).
struct FlatMesh {std::vector<float> positions,normals;std::vector<uint32_t> indices;};
FlatMesh flatten(const bf::Mesh& mesh){
    FlatMesh out;
    for(const auto& part:mesh.parts){
        const auto base=uint32_t(out.positions.size()/3);
        for(const auto& v:part.vertices){
            out.positions.insert(out.positions.end(),{v.position.x,v.position.y,v.position.z});
            out.normals.insert(out.normals.end(),{v.normal.x,v.normal.y,v.normal.z});
        }
        for(const auto i:part.indices)out.indices.push_back(i<part.vertices.size()?base+i:UINT32_MAX);
    }
    return out;
}
// A CPU-skinned mesh at its pose (positions relative to the soldier object). The skin moves only the
// positions, so the normals are made again from the posed triangles; `loaded` is the same mesh as read
// from the game, which shows which way its triangles face.
void addPosedMesh(Batches& batches,const bf::Mesh& posed,const bf::Mesh& loaded,bf::V3 scale){
    const auto now=flatten(posed),before=flatten(loaded);
    const bool sameShape=before.positions.size()==now.positions.size()&&before.indices==now.indices;
    const bool flip=sameShape&&!bf::replay::trianglesFollowNormals(before.positions,before.normals,before.indices);
    // The skinned copy still holds the loaded normals: they tell a texture seam from a hard edge.
    const auto normals=bf::replay::posedNormals(now.positions,now.normals,now.indices,flip);
    float m[16];columnMajor(matrix_identity_float4x4,scale,m);
    std::vector<bf::replay::VertexIn> vertices;size_t first=0;
    for(const auto& part:posed.parts){
        vertices.clear();vertices.reserve(part.vertices.size());
        for(size_t v=0;v<part.vertices.size();++v){
            const size_t at=(first+v)*3;const auto uv=part.vertices[v].uv;
            vertices.push_back({now.positions[at],now.positions[at+1],now.positions[at+2],normals[at],normals[at+1],normals[at+2],finite(uv.x),finite(uv.y)});
        }
        first+=part.vertices.size();
        if(!part.indices.empty())bf::replay::addStaticPart(batches,batchKey(part),vertices,part.indices,m,bf::replay::TableFrame{0,0});
    }
}

// A model as built: its groups, parents first, group 0 the object itself. Each group's frame is the rigid
// placement of its node relative to the object's root (BF's), and its batches are in that frame.
struct BuiltGroup {
    std::string name;int parent=-1;bf::replay::GroupKind kind=bf::replay::GroupKind::Fixed;
    bf::M4 frame=matrix_identity_float4x4;
    float radius=.5f;int engine=-1;float minRevs=-1,maxRevs=FLT_MAX;
    Batches batches;
};
using Built=std::vector<BuiltGroup>;

// The template among a level's vehicles: its spawn templates (both teams' alternatives of every spawner),
// then objects placed directly, weapon-made vehicles and the templates the recording asked for.
const bf::VehicleModel* findVehicle(const bf::VehicleModels& all,const std::string& name){
    if(const auto found=all.spawnTemplates.find(name);found!=all.spawnTemplates.end())return &found->second;
    for(const auto& model:all.vehicles)if(model.name==name)return &model;
    if(const auto found=all.weaponTargets.find(name);found!=all.weaponTargets.end())return &found->second;
    return nullptr;
}
bool hasSeat(const bf::VehicleModel& model){
    return std::any_of(model.nodes.begin(),model.nodes.end(),[](const bf::VehicleNode& n){return n.type=="playercontrolobject";});
}
// A placement's rigid part (its axes made unit length and square to each other): a group's frame.
bf::M4 rigidFrame(const bf::M4& m){
    simd::float3 x=m.columns[0].xyz,y=m.columns[1].xyz;
    const float lx=simd_length(x);
    x=lx>1e-6f&&std::isfinite(lx)?x/lx:simd::float3{1,0,0};
    y-=simd_dot(y,x)*x;
    float ly=simd_length(y);
    if(!(ly>1e-6f)||!std::isfinite(ly)){
        y=std::fabs(x.y)<.9f?simd::float3{0,1,0}:simd::float3{1,0,0};
        y-=simd_dot(y,x)*x;ly=simd_length(y);
    }
    y/=ly;
    const simd::float3 z=simd_cross(x,y);
    bf::M4 out=matrix_identity_float4x4;
    out.columns[0]=simd::float4{x.x,x.y,x.z,0};out.columns[1]=simd::float4{y.x,y.y,y.z,0};out.columns[2]=simd::float4{z.x,z.y,z.z,0};
    out.columns[3]=simd::float4{m.columns[3].x,m.columns[3].y,m.columns[3].z,1};
    return out;
}
// A wheel's radius as the game spins it (ResponsePhysics::SpinWheel): half its mesh's height, 5 cm at least.
float wheelRadius(const bf::VehicleModels& all,const bf::VehicleNode& node){
    const auto found=all.meshes.find(node.mesh);
    if(found==all.meshes.end())return .5f;
    const auto& bounds=found->second.bounds;
    const float r=.5f*(bounds.maximum.y-bounds.minimum.y)*std::fabs(node.meshScale.y);
    return std::isfinite(r)?std::max(r,.05f):.5f;
}
// A vehicle at rest, as viewer.mm draws a parked one: the highest level of detail, no destroyed, distance or
// cockpit alternatives. Its root at the origin, or (subRoot) one of its nodes there with what hangs from it:
// a seat or turret the recording reports as an object of its own. Each moving node has a group: a
// RotationalBundle (the recorder's `j` parts), a Spring with a mesh (a wheel), each level of an engine's
// propeller; every other node rides in its nearest moving ancestor's group.
Built vehicleGroups(const bf::VehicleModels& all,const bf::VehicleModel& declared,const std::string& subRoot){
    // Numbered alternatives (markings, kit on the hull) are picked when the game builds one: take the first.
    unsigned ordinal=0;
    bf::VehicleModel model=declared;
    try{model=bf::materializeVehicleVariants(declared,ordinal);}
    catch(const std::exception& e){std::cout<<"[replay] vehicle "<<declared.name<<": alternatives left as declared: "<<e.what()<<std::endl;}
    if(model.nodes.empty())throw std::runtime_error("no nodes");
    size_t root=0;
    if(!subRoot.empty()){
        root=model.nodes.size();
        for(size_t i=0;i<model.nodes.size();++i)if(model.nodes[i].name==subRoot){root=i;break;}
        if(root==model.nodes.size())throw std::runtime_error("no "+subRoot+" in "+declared.name+" once its alternatives are chosen");
    }
    const bf::VehicleModelIndex index(model);
    // node.model is relative to the vehicle's root; base puts the chosen root at the origin.
    const bf::M4 base=root==0?matrix_identity_float4x4:bf::originalRigidInverse(model.nodes[root].model);
    auto onRoot=[&](const bf::M4& m){return simd_mul(base,m);};
    Built groups(1);
    groups[0].name=model.nodes[root].name;
    std::vector<int> groupOf(model.nodes.size(),-1);
    groupOf[root]=0;
    for(size_t ni=root+1;ni<model.nodes.size();++ni){
        if(!index.contains(root,ni))continue;
        const auto& node=model.nodes[ni];
        const int parent=node.parent>=0&&groupOf[size_t(node.parent)]>=0?groupOf[size_t(node.parent)]:0;
        bf::replay::GroupKind kind=bf::replay::GroupKind::Fixed;
        if(node.type=="rotationalbundle")kind=bf::replay::GroupKind::Turret;
        else if(node.type=="spring"&&!node.mesh.empty())kind=bf::replay::GroupKind::Wheel;
        if(kind==bf::replay::GroupKind::Fixed){groupOf[ni]=parent;continue;}
        BuiltGroup group;group.name=node.name;group.parent=parent;group.kind=kind;group.frame=rigidFrame(onRoot(node.model));
        if(kind==bf::replay::GroupKind::Wheel)group.radius=wheelRadius(all,node);
        groupOf[ni]=int(groups.size());
        groups.push_back(std::move(group));
    }
    // A mesh placed (relative to the chosen root) into a group, in the group's own frame.
    auto place=[&](size_t group,const std::string& mesh,const bf::M4& world,bf::V3 scale){
        if(mesh.empty()||group>=groups.size())return;
        const auto found=all.meshes.find(mesh);
        if(found!=all.meshes.end())addMesh(groups[group].batches,found->second,simd_mul(simd_inverse(groups[group].frame),world),scale);
    };
    for(size_t ni=root;ni<model.nodes.size();++ni){
        if(!index.contains(root,ni))continue;
        const auto& node=model.nodes[ni];
        if(node.mesh.empty()||!node.initiallyVisible())continue;
        // Engine and distance selectors are drawn from their own levels below (viewer.mm does the same).
        bool hidden=false;
        for(const auto& visual:model.engineRender)if(index.contains(visual.lodNode,ni))hidden=true;
        for(const auto& visual:model.distanceRender)if(index.contains(visual.lodNode,ni))hidden=true;
        if(!hidden)place(size_t(groupOf[ni]),node.mesh,onRoot(node.model),node.meshScale);
    }
    for(const auto& visual:model.distanceRender){
        if(visual.levels.empty()||visual.lodNode>=model.nodes.size()||!index.contains(root,visual.lodNode))continue;
        const auto& node=visual.levels.front(); // the nearest: the most detail
        if(node.initiallyVisible())
            place(size_t(groupOf[visual.lodNode]),node.mesh,onRoot(bf::originalMatrixMultiply(node.relative,model.nodes[visual.lodNode].model)),node.meshScale);
    }
    // Each level of a propeller is a group of its own that turns about its own z; one shows at a time, by the
    // engine's revs (VehicleEngineVisual: lower_bound of |revs| in its comparisons).
    for(size_t ei=0;ei<model.engineRender.size();++ei){
        const auto& engine=model.engineRender[ei];
        if(engine.lodNode>=model.nodes.size()||!index.contains(root,engine.lodNode))continue;
        const bf::M4 lod=onRoot(model.nodes[engine.lodNode].model);
        for(size_t level=0;level<engine.levels.size();++level){
            const auto& nodes=engine.levels[level];
            if(nodes.empty())continue;
            BuiltGroup group;group.name=nodes.front().name;group.parent=groupOf[engine.lodNode];group.kind=bf::replay::GroupKind::Propeller;
            group.frame=rigidFrame(bf::originalMatrixMultiply(nodes.front().relative,lod));group.engine=int(ei);
            group.minRevs=level==0?-1.f:engine.comparisons.at(level-1);
            group.maxRevs=level<engine.comparisons.size()?engine.comparisons[level]:FLT_MAX;
            const size_t at=groups.size();
            groups.push_back(std::move(group));
            std::vector<bf::M4> poses; // level nodes are parent-first, their parents index this level
            for(const auto& node:nodes){
                poses.push_back(bf::originalMatrixMultiply(node.relative,node.parent<0?lod:poses.at(size_t(node.parent))));
                if(node.initiallyVisible())place(at,node.mesh,poses.back(),node.meshScale);
            }
        }
    }
    return groups;
}

struct SoldierBody {bf::SkeletalPose pose;Batches batches;};

// Builds the models, sharing what several keys need: the level's vehicles (read once, with every template
// the recording names), each soldier body (posed once, then dressed in each kit), each kit's worn parts and
// each weapon.
class ModelBuilder {
    bf::Vfs& assets;
    std::string mode;
    std::set<std::string> vehicleNames;
    bool vehiclesTried=false;
    std::unique_ptr<bf::VehicleModels> vehicleModels;
    std::vector<std::string> kitNames;
    bool soldiersReady=false;
    std::optional<bf::AnimationProjection> animations;
    std::vector<std::pair<bf::BoneAnimation,bool>> standing; // clip, looping
    std::unique_ptr<bf::SoldierInventoryCatalog> kits;
    std::map<std::string,SoldierBody> bodies;
    std::map<std::string,std::string> bodyProblems;
    std::map<std::string,std::unique_ptr<bf::SoldierKitVisualModel>> kitModels;
    // Declared after animations: a HandheldModel keeps a pointer to its states.
    std::map<std::string,std::unique_ptr<bf::HandheldModel>> weapons;

    void prepareSoldiers();
    const SoldierBody& body(const std::string& name);
    SoldierBody buildBody(const std::string& name);
    void addKitParts(Batches&,const std::string& kit,const bf::SkeletalPose&);
    void addWeapon(Batches&,const std::string& kit,const bf::SkeletalPose&);
    const bf::VehicleModels* vehicles();
public:
    ModelBuilder(bf::Vfs& files,std::string modeName,std::set<std::string> vehicleList,std::vector<std::string> kitList):
        assets(files),mode(std::move(modeName)),vehicleNames(std::move(vehicleList)),kitNames(std::move(kitList)){}
    Built vehicle(const std::string& name);
    Batches soldier(const std::string& name,const std::string& kit,const std::string& key);
};

// The level's vehicles, read once: the round's mode's spawners (Conquest's when the mode has no spawn files),
// and every vehicle template the recording names from the mod's whole catalogue, whatever mode spawns it.
const bf::VehicleModels* ModelBuilder::vehicles(){
    if(vehiclesTried)return vehicleModels.get();
    vehiclesTried=true;
    auto spawns=[&](const std::string& folder){
        const auto directory=(std::filesystem::path(assets.levelPrefix())/folder).generic_string();
        return assets.contains(directory+"/objectspawntemplates.con")&&assets.contains(directory+"/objectspawns.con");
    };
    std::string folder=mode;
    if(!spawns(folder)&&folder!="conquest"&&spawns("conquest")){
        std::cout<<"[replay] the "<<mode<<" folder has no spawn files: the vehicles are read with Conquest's"<<std::endl;
        folder="conquest";
    }
    try{
        vehicleModels=std::make_unique<bf::VehicleModels>(bf::VehicleModels::load(assets,assets.levelPrefix(),folder,bf::ConquestCatalog{},true,vehicleNames));
        size_t requested=0;
        for(const auto& [what,count]:vehicleModels->omitted)if(what.rfind("requested template",0)==0){
            std::cout<<"[replay] "<<what<<std::endl;requested+=count;
        }
        std::cout<<"[replay] vehicles read with the "<<folder<<" spawners; "<<vehicleNames.size()<<" templates asked for, "
            <<requested<<" not buildable"<<std::endl;
    }catch(const std::exception& e){std::cout<<"[replay] the "<<folder<<" vehicles could not be read: "<<e.what()<<std::endl;}
    return vehicleModels.get();
}

Built ModelBuilder::vehicle(const std::string& name){
    const auto* all=vehicles();
    if(!all)throw std::runtime_error("the level's vehicles could not be read");
    const auto* model=findVehicle(*all,name);
    // Something spawned as a vehicle, or a template with a seat (bridges and buildings with hit points have none).
    const bool spawned=all->spawnTemplates.count(name)||std::any_of(all->vehicles.begin(),all->vehicles.end(),
        [&](const bf::VehicleModel& v){return v.name==name;});
    if(model&&(spawned||hasSeat(*model)))return vehicleGroups(*all,*model,"");
    // A seat or turret the recording reports as an object of its own: its node inside a vehicle.
    auto inside=[&](const bf::VehicleModel& v){
        return v.name!=name&&std::any_of(v.nodes.begin(),v.nodes.end(),[&](const bf::VehicleNode& n){return n.name==name;});
    };
    std::vector<const bf::VehicleModel*> holders;
    for(const auto& [key,v]:all->spawnTemplates)if(inside(v))holders.push_back(&v);
    for(const auto& v:all->vehicles)if(inside(v))holders.push_back(&v);
    for(const auto& [key,v]:all->weaponTargets)if(inside(v))holders.push_back(&v);
    std::string why;
    for(const auto* holder:holders){
        try{return vehicleGroups(*all,*holder,name);}
        catch(const std::exception& e){why=e.what();}
    }
    if(!why.empty())throw std::runtime_error(why);
    if(model)throw std::runtime_error("not a vehicle (nothing in it to sit in)");
    throw std::runtime_error("not a template of the level's mod");
}

void ModelBuilder::prepareSoldiers(){
    if(soldiersReady)return;
    soldiersReady=true;
    // The game's standing pose: the legs' Lb_Stand and the upper body's Ub_StandAim (the soldier's default
    // states), their first frame. Without them a soldier stands in the skeleton's bind pose.
    try{animations.emplace(bf::loadLandAnimations(assets));}
    catch(const std::exception& e){std::cout<<"[replay] soldiers stand in their bind pose: "<<e.what()<<std::endl;}
    if(animations)for(const char* state:{"Lb_Stand","Ub_StandAim"})try{
        const int id=animations->definitions.find(state);
        if(id<0||animations->definitions.states[size_t(id)].clips.empty())throw std::runtime_error("no such state");
        const auto& clip=animations->definitions.states[size_t(id)].clips.front(); // the third-person clip
        if(!clip.present)throw std::runtime_error("its clip is missing");
        auto path=bf::canonical(clip.path);
        if(std::filesystem::path(path).extension()!=".baf")path+=".baf";
        standing.emplace_back(bf::decodeBoneAnimation(assets.read(path)),clip.loop);
    }catch(const std::exception& e){std::cout<<"[replay] soldiers stand without "<<state<<": "<<e.what()<<std::endl;}
    if(!kitNames.empty())try{kits=std::make_unique<bf::SoldierInventoryCatalog>(bf::SoldierInventoryCatalog::load(assets,kitNames));}
    catch(const std::exception& e){std::cout<<"[replay] the kits could not be read: "<<e.what()<<std::endl;}
}

const SoldierBody& ModelBuilder::body(const std::string& name){
    if(const auto found=bodies.find(name);found!=bodies.end())return found->second;
    if(const auto found=bodyProblems.find(name);found!=bodyProblems.end())throw std::runtime_error(found->second);
    try{return bodies.emplace(name,buildBody(name)).first->second;}
    catch(const std::exception& e){bodyProblems[name]=e.what();throw;}
}

// The soldier's third-person body, posed and skinned as SoldierBodyVisualModel and SoldierBodyPose do it,
// with each random part (heads, bodies) taking its first alternative.
SoldierBody ModelBuilder::buildBody(const std::string& name){
    const auto definition=bf::SoldierVisualDefinition::load(assets,name);
    SoldierBody body;
    body.pose=bf::decodeSkeleton(assets.read(definition.skeleton));
    for(const auto& [clip,loop]:standing)try{clip.apply(body.pose,0.f,1.f,loop);} // lower body, then upper
    catch(const std::exception& e){std::cout<<"[replay] soldier "<<name<<": a standing clip left out: "<<e.what()<<std::endl;}
    // The skeleton's axes and the character's height: positions come out relative to the soldier object.
    body.pose.transform(bf::soldierBodySkeletonRoot(definition.characterHeight,0));
    for(auto part:definition.parts)try{
        if(part.randomVariants){
            unsigned ordinal=0; // so the first alternative ("...1") is taken
            part.name=bf::soldierVariantName(part,ordinal);part.randomVariants=0;
            part=bf::resolveSoldierChildVisual(assets,std::move(part));
        }
        // Third-person parts at their nearest level of detail.
        if(part.firstPerson!=0||part.mesh.empty()||!bf::soldierVisualPartVisible(part,false,false,0))continue;
        const auto loaded=bf::loadVehicleMesh(assets,part.mesh);
        if(!part.boundBone.empty()&&part.boundBoneCount>0){
            // The head: its own skeleton, its first bones bound to the soldier's (BFSoldier's face).
            const int bone=body.pose.find(part.boundBone);
            if(bone<0)throw std::runtime_error("the skeleton has no "+part.boundBone);
            bf::AnimatedBundleModel face(assets,part);
            face.bindSoldierBones(body.pose,size_t(bone),unsigned(part.boundBoneCount));
            face.update(nullptr);
            addPosedMesh(body.batches,face.geometry.mesh,loaded,part.scale);
        }else{
            const bf::SkinnedMesh skinned(loaded,bf::decodeTrackSkin(assets.read(part.skin)),body.pose); // skinned at the pose
            addPosedMesh(body.batches,skinned.mesh,loaded,part.scale);
        }
    }catch(const std::exception& e){std::cout<<"[replay] soldier "<<name<<": part "<<part.name<<" left out: "<<e.what()<<std::endl;}
    if(body.batches.empty())throw std::runtime_error("the soldier "+name+" has no part that could be built");
    return body;
}

// The kit's worn parts (helmets, packs, pouches) on their bones, as SoldierKitVisualModel places them.
void ModelBuilder::addKitParts(Batches& batches,const std::string& kitName,const bf::SkeletalPose& pose){
    auto& visual=kitModels[kitName];
    if(!visual)visual=std::make_unique<bf::SoldierKitVisualModel>(assets,kits->kits.at(kitName));
    // A worn part with numbered alternatives stays hidden until the game picks one at spawn: show the first.
    std::map<size_t,std::string> firstOfSlot;
    for(const auto& part:visual->parts)firstOfSlot.emplace(part.wornSlot,part.name);
    for(auto& part:visual->parts)if(!part.visible&&part.name==firstOfSlot.at(part.wornSlot))part.visible=true;
    visual->update(pose);
    for(const auto& part:visual->parts)if(part.visible)addMesh(batches,part.geometry,part.relative,part.scale);
}

// The weapon in the right hand: the one the game holds after picking the kit up (pickupRetained ends by
// selecting slot 3, the main weapon), else the kit's first item. At rest, highest detail.
void ModelBuilder::addWeapon(Batches& batches,const std::string& kitName,const bf::SkeletalPose& pose){
    const auto& kit=kits->kits.at(kitName);
    std::string item;
    if(const auto main=kit.items.find(3);main!=kit.items.end())item=main->second;
    else for(const int slot:kit.priority)if(const auto found=kit.items.find(slot);found!=kit.items.end()){item=found->second;break;}
    if(item.empty())return; // a kit without weapons
    const auto definition=kits->items.find(item);
    if(definition==kits->items.end())throw std::runtime_error("its weapon "+item+" was not read");
    auto& model=weapons[item];
    if(!model){
        static const bf::AnimationStates none{}; // the weapon is never animated here
        model=std::make_unique<bf::HandheldModel>(assets,
            bf::HandheldVisualDefinition::load(assets,definition->second.name,definition->second.source,kits->geometryDeclarations),
            animations?animations->definitions:none);
        // Numbered parts (scopes, magazines) are picked when the game builds the weapon: take the first.
        std::map<std::string,std::string> chosen;
        for(const auto& group:model->definition.variants)if(!group.alternatives.empty())chosen[group.key]=group.alternatives.front().name;
        if(!chosen.empty())try{model->selectChildVariants(chosen);}
        catch(const std::exception& e){std::cout<<"[replay] weapon "<<item<<": alternatives left out: "<<e.what()<<std::endl;}
    }
    const int hand=pose.find("Bip01 R Hand");
    if(hand<0)throw std::runtime_error("the skeleton has no right hand");
    model->update(pose.world.at(size_t(hand)));
    for(const auto& [node,mesh]:model->geometry){
        // Force the highest level of detail: child 0 of every level-of-detail node.
        if(!model->nodeVisible(node,matrix_identity_float4x4,bf::V3{0,0,0},1.f,1.f,true,true))continue;
        addMesh(batches,mesh,model->transforms.at(node),model->definition.nodes.at(node).scale);
    }
}

Batches ModelBuilder::soldier(const std::string& name,const std::string& kitName,const std::string& key){
    prepareSoldiers();
    const auto& standingBody=body(name);
    Batches batches=standingBody.batches;
    if(kitName.empty())return batches;
    if(!kits||!kits->kits.count(kitName)){
        std::string reason="not read";
        if(kits)for(const auto& issue:kits->issues)if(issue.rfind(kitName+": ",0)==0){reason=issue.substr(kitName.size()+2);break;}
        std::cout<<"[replay] model "<<key<<": the kit "<<kitName<<" is "<<reason<<"; the soldier stands without it"<<std::endl;
        return batches;
    }
    try{addKitParts(batches,kitName,standingBody.pose);}
    catch(const std::exception& e){std::cout<<"[replay] model "<<key<<": worn kit parts left out: "<<e.what()<<std::endl;}
    try{addWeapon(batches,kitName,standingBody.pose);}
    catch(const std::exception& e){std::cout<<"[replay] model "<<key<<": weapon left out: "<<e.what()<<std::endl;}
    return batches;
}
}

OBRModels* openbf42ReplayLoadModels(const char* mod,const char* level,const char* modeDirectory,const OBRReplay* replay,int hd,char* error,int errorSize){
    try{
        const auto catalog=bf::GameModCatalog::discover(documentsPath()/"Data");
        const auto* found=findMod(catalog,mod?mod:"");
        if(!found)throw std::runtime_error(std::string("The mod ")+(mod?mod:"")+" is not installed on this device");
        const auto active=catalog.activate(found->id);
        const auto archive=findLevel(active,level?level:"");
        if(archive.empty())throw std::runtime_error(std::string("The map ")+(level?level:"")+" is not installed on this device");
        bf::Vfs assets;
        {TextureChoiceWhileMounting choice(hd!=0);active.mountLevel(assets,archive);}

        const int count=std::max(0,openbf42ReplayModelKeyCount(replay));
        std::vector<std::string> keys;std::vector<bf::replay::ModelKey> parsed;std::vector<std::string> kitNames;
        std::set<std::string> vehicleNames; // every vehicle template the recording names, built whatever mode spawns it
        for(int i=0;i<count;++i){
            keys.emplace_back(openbf42ReplayModelKey(replay,i));parsed.push_back(bf::replay::parseModelKey(keys.back()));
            const auto& kit=parsed.back().kit;
            if(!kit.empty()&&std::find(kitNames.begin(),kitNames.end(),kit)==kitNames.end())kitNames.push_back(kit);
            if(parsed.back().kind==bf::replay::ModelKey::Kind::Vehicle&&!parsed.back().name.empty())vehicleNames.insert(parsed.back().name);
        }
        ModelBuilder builder(assets,modeFolder(modeDirectory),vehicleNames,kitNames);
        std::vector<Built> built(static_cast<size_t>(count));
        size_t vehicles=0,soldiers=0;
        // One key at a time: a model that cannot be built never stops the others.
        for(size_t i=0;i<size_t(count);++i){
            const auto& key=parsed[i];
            try{
                if(key.name.empty())throw std::runtime_error(key.kind==bf::replay::ModelKey::Kind::Unknown?"not a vehicle or soldier key":"names no template");
                if(key.kind==bf::replay::ModelKey::Kind::Vehicle)built[i]=builder.vehicle(key.name);
                else{built[i].resize(1);built[i][0].batches=builder.soldier(key.name,key.kit,keys[i]);}
                if(std::all_of(built[i].begin(),built[i].end(),[](const BuiltGroup& g){return g.batches.empty();}))throw std::runtime_error("no geometry");
                ++(key.kind==bf::replay::ModelKey::Kind::Vehicle?vehicles:soldiers);
            }catch(const std::exception& e){built[i].clear();std::cout<<"[replay] model "<<keys[i]<<": "<<e.what()<<std::endl;}
            catch(...){built[i].clear();std::cout<<"[replay] model "<<keys[i]<<": failed"<<std::endl;}
        }

        // The groups, with their batches and textures, decoded once however many models share them.
        auto models=std::make_unique<OBRModels>();
        models->models.resize(size_t(count));
        std::map<std::string,int> textureIndex;size_t triangles=0,textureBytes=0,moving=0;
        auto textureFor=[&](const std::string& path)->int{
            if(path.empty())return -1;
            if(const auto known=textureIndex.find(path);known!=textureIndex.end())return known->second;
            int index=-1;
            try{
                auto image=decodeTexture(assets,path,512);
                if(image.width&&image.height&&image.rgba.size()==size_t(image.width)*image.height*4){
                    models->masks.push_back(bf::replay::alphaMask(image.rgba));
                    textureBytes+=image.rgba.size()+models->masks.back().size();
                    models->textures.push_back(std::move(image));index=int(models->textures.size())-1;
                }
            }catch(const std::exception& e){std::cout<<"[replay] texture "<<path<<": "<<e.what()<<std::endl;}
            textureIndex.emplace(path,index);
            return index;
        };
        auto lower=[](std::string text){for(auto& c:text)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return text;};
        for(size_t i=0;i<built.size();++i){
            auto& model=models->models[i];
            auto& groups=built[i];
            for(size_t g=0;g<groups.size();++g){
                auto& from=groups[g];
                OBRModels::Group group;group.name=lower(from.name);group.engine=from.engine;
                bf::replay::PoseGroup pose;
                pose.parent=g==0?-1:(from.parent>=0&&size_t(from.parent)<g?from.parent:0);
                pose.kind=from.kind;pose.radius=from.radius;pose.minRevs=from.minRevs;pose.maxRevs=from.maxRevs;
                // Its rest place relative to its parent group, in the table's frame (S M S, S = diag(1, 1, -1)).
                const bf::M4 parentFrame=pose.parent>=0?groups[size_t(pose.parent)].frame:matrix_identity_float4x4;
                const bf::M4 local=simd_mul(simd_inverse(parentFrame),from.frame);
                group.x=local.columns[3].x;group.y=local.columns[3].y;group.z=-local.columns[3].z;
                const auto q=bf::replay::quatFromBasis({local.columns[0].x,local.columns[0].y,local.columns[0].z},
                    {local.columns[1].x,local.columns[1].y,local.columns[1].z},{local.columns[2].x,local.columns[2].y,local.columns[2].z});
                pose.rest=g==0?bf::replay::Quat{}:bf::replay::tableQuat(q.x,q.y,q.z,q.w);
                bf::replay::GroupPlace place;place.name=group.name;place.turns=from.kind==bf::replay::GroupKind::Turret;
                place.x=from.frame.columns[3].x;place.y=from.frame.columns[3].y;place.z=from.frame.columns[3].z;
                for(auto& [look,batch]:from.batches){
                    if(batch.indices.empty())continue;
                    triangles+=batch.indices.size()/3;
                    group.textures.push_back(textureFor(look.texture));
                    group.batches.push_back(std::move(batch));
                }
                model.turns|=from.kind==bf::replay::GroupKind::Turret;
                model.rolls|=from.kind==bf::replay::GroupKind::Wheel||from.kind==bf::replay::GroupKind::Propeller;
                model.groups.push_back(std::move(group));model.pose.push_back(pose);model.places.push_back(std::move(place));
            }
            if(model.groups.size()>1)++moving;
        }
        std::cout<<"[replay] models: "<<vehicles+soldiers<<" of "<<count<<" built (vehicles "<<vehicles<<", "<<moving<<" with moving parts; soldiers "
            <<soldiers<<"), "<<triangles<<" triangles, "<<models->textures.size()<<" textures ("<<textureBytes/1048576<<" MB)"<<std::endl;
        return models.release();
    }catch(const std::exception& e){
        std::cerr<<"[replay] the models could not be built: "<<e.what()<<std::endl;
        copyError(e.what(),error,errorSize);return nullptr;
    }catch(...){
        std::cerr<<"[replay] the models could not be built"<<std::endl;
        copyError("The models could not be built",error,errorSize);return nullptr;
    }
}

static const OBRModels::Model* modelAt(const OBRModels* models,int model){
    return models&&model>=0&&model<int(models->models.size())?&models->models[size_t(model)]:nullptr;
}
static const OBRModels::Group* groupAt(const OBRModels* models,int model,int group){
    const auto* m=modelAt(models,model);
    return m&&group>=0&&group<int(m->groups.size())?&m->groups[size_t(group)]:nullptr;
}
static const bf::replay::StaticBatch* batchAt(const OBRModels* models,int model,int group,int batch){
    const auto* g=groupAt(models,model,group);
    return g&&batch>=0&&batch<int(g->batches.size())?&g->batches[size_t(batch)]:nullptr;
}
int openbf42ReplayModelsCount(const OBRModels* models){return models?int(models->models.size()):0;}
int openbf42ReplayModelGroupCount(const OBRModels* models,int model){const auto* m=modelAt(models,model);return m?int(m->groups.size()):0;}
void openbf42ReplayModelGroupInfo(const OBRModels* models,int model,int group,OBRModelGroup* info){
    const auto* g=groupAt(models,model,group);
    if(!g||!info)return;
    const auto& pose=models->models[size_t(model)].pose[size_t(group)];
    *info={pose.parent,int32_t(pose.kind),g->engine,int32_t(g->batches.size()),g->x,g->y,g->z,
        pose.rest.x,pose.rest.y,pose.rest.z,pose.rest.w,pose.radius,pose.minRevs,pose.maxRevs};
}
const char* openbf42ReplayModelGroupName(const OBRModels* models,int model,int group){
    const auto* g=groupAt(models,model,group);
    return g?g->name.c_str():"";
}
int openbf42ReplayModelBatchCount(const OBRModels* models,int model){const auto* g=groupAt(models,model,0);return g?int(g->batches.size()):0;}
void openbf42ReplayModelGroupBatchInfo(const OBRModels* models,int model,int group,int batch,OBRBatchInfo* info){
    const auto* b=batchAt(models,model,group,batch);
    if(!b||!info)return;
    *info={uint32_t(b->positions.size()/3),uint32_t(b->indices.size()),groupAt(models,model,group)->textures[size_t(batch)],
        b->key.alphaTest?1:0,b->key.twoSided?1:0,b->key.transparent?1:0,b->key.alphaRef};
}
const float* openbf42ReplayModelGroupBatchPositions(const OBRModels* models,int model,int group,int batch){const auto* b=batchAt(models,model,group,batch);return b?b->positions.data():nullptr;}
const float* openbf42ReplayModelGroupBatchNormals(const OBRModels* models,int model,int group,int batch){const auto* b=batchAt(models,model,group,batch);return b?b->normals.data():nullptr;}
const float* openbf42ReplayModelGroupBatchUVs(const OBRModels* models,int model,int group,int batch){const auto* b=batchAt(models,model,group,batch);return b?b->uvs.data():nullptr;}
const uint32_t* openbf42ReplayModelGroupBatchIndices(const OBRModels* models,int model,int group,int batch){const auto* b=batchAt(models,model,group,batch);return b?b->indices.data():nullptr;}
// Group 0's, as before 0.22.7.
void openbf42ReplayModelBatchInfo(const OBRModels* models,int model,int batch,OBRBatchInfo* info){openbf42ReplayModelGroupBatchInfo(models,model,0,batch,info);}
const float* openbf42ReplayModelBatchPositions(const OBRModels* models,int model,int batch){return openbf42ReplayModelGroupBatchPositions(models,model,0,batch);}
const float* openbf42ReplayModelBatchNormals(const OBRModels* models,int model,int batch){return openbf42ReplayModelGroupBatchNormals(models,model,0,batch);}
const float* openbf42ReplayModelBatchUVs(const OBRModels* models,int model,int batch){return openbf42ReplayModelGroupBatchUVs(models,model,0,batch);}
const uint32_t* openbf42ReplayModelBatchIndices(const OBRModels* models,int model,int batch){return openbf42ReplayModelGroupBatchIndices(models,model,0,batch);}
int openbf42ReplayModelsTextureCount(const OBRModels* models){return models?int(models->textures.size()):0;}
const uint8_t* openbf42ReplayModelsTexture(const OBRModels* models,int texture,uint32_t* width,uint32_t* height){
    if(!models||texture<0||texture>=int(models->textures.size()))return nullptr;
    const auto& image=models->textures[size_t(texture)];
    if(width)*width=image.width;
    if(height)*height=image.height;
    return image.rgba.data();
}
const uint8_t* openbf42ReplayModelsTextureMask(const OBRModels* models,int texture,uint32_t* width,uint32_t* height){
    if(!models||texture<0||texture>=int(models->masks.size())||models->masks[size_t(texture)].empty())return nullptr;
    const auto& image=models->textures[size_t(texture)];
    if(width)*width=image.width;
    if(height)*height=image.height;
    return models->masks[size_t(texture)].data();
}
void openbf42ReplayFreeModels(OBRModels* models){delete models;}
void openbf42ReplayModelsReleaseGeometry(OBRModels* models){
    if(!models)return;
    for(auto& model:models->models)for(auto& group:model.groups){
        std::vector<bf::replay::StaticBatch>().swap(group.batches);std::vector<int>().swap(group.textures);
    }
    std::vector<bf::Image>().swap(models->textures);std::vector<bf::Bytes>().swap(models->masks);
}

int openbf42ReplayModelPose(OBRModels* models,const OBRReplay* replay,int model,uint32_t object,double t,OBRGroupPose* out,int max){
    if(!models||!out||max<=0||model<0||model>=int(models->models.size()))return 0;
    const auto& m=models->models[size_t(model)];
    const size_t count=m.pose.size();
    if(count==0)return 0;
    auto& state=models->motion[object];
    if(state.model!=model){state=OBRModels::Motion{};state.model=model;} // a new object on this id
    // The recorded parts (j), each on its group: matched once, again when a part not seen before turns up.
    auto& recorded=models->recorded;
    recorded.assign(count,{false,bf::replay::Quat{}});
    if(m.turns&&replay){
        auto& parts=models->parts;
        if(parts.size()<256)parts.resize(256);
        const int n=std::clamp(openbf42ReplayPartsAt(replay,object,t,parts.data(),int(parts.size())),0,int(parts.size()));
        bool known=true;
        for(int i=0;i<n&&known;++i)known=state.partGroups.count(parts[size_t(i)].id)!=0;
        if(!known){
            std::vector<bf::replay::PartSeen> seen;seen.reserve(size_t(n));
            for(int i=0;i<n;++i){const auto& p=parts[size_t(i)];seen.push_back({std::string(p.name),p.placed!=0,p.x,p.y,p.z});}
            const auto match=bf::replay::matchParts(seen,m.places);
            state.partGroups.clear();
            for(int i=0;i<n;++i)state.partGroups[parts[size_t(i)].id]=match[size_t(i)];
        }
        for(int i=0;i<n;++i){
            const auto& p=parts[size_t(i)];
            if(!p.valid)continue;
            const int g=state.partGroups[p.id];
            if(g>0&&size_t(g)<count)recorded[size_t(g)]={true,bf::replay::tableQuat(p.qx,p.qy,p.qz,p.qw)};
        }
    }
    // Wheels by the object's speed along its heading; propellers by the engine's revs, else by its speed.
    float forward=0,revs=0;
    if(m.rolls&&replay){
        float vx=0,vy=0,vz=0,speed=0;OBRPose pose{};
        if(openbf42ReplayObjectVelocity(replay,object,t,&vx,&vy,&vz)&&openbf42ReplayObjectPose(replay,object,t,&pose)){
            // The object's own z (its forward) in BF's world, from its rotation.
            const float fx=2*(pose.qx*pose.qz+pose.qw*pose.qy),fy=2*(pose.qy*pose.qz-pose.qw*pose.qx),fz=1-2*(pose.qx*pose.qx+pose.qy*pose.qy);
            forward=vx*fx+vy*fy+vz*fz;speed=std::sqrt(vx*vx+vy*vy+vz*vz);
        }
        if(!openbf42ReplayRevsAt(replay,object,t,&revs)||!std::isfinite(revs))revs=bf::replay::revsFromSpeed(speed);
    }
    state.motion.advance(t,forward,revs);
    bf::replay::poseGroups(m.pose,recorded,state.motion.travel,float(state.motion.spin*3.14159265358979323846/180),revs,models->posed);
    const int written=int(std::min(count,size_t(max)));
    for(int g=0;g<written;++g){
        const auto& p=models->posed[size_t(g)];
        out[g]={p.local.x,p.local.y,p.local.z,p.local.w,p.visible?1:0};
    }
    return written;
}
