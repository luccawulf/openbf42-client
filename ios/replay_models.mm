// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.6): the soldiers' and vehicles' own models, built on the headset from the game files.
// See replay_models.h and docs/superpowers/specs/2026-12-07-replay-table-models-build-design.md.
// Vehicles come from the level's spawn templates at rest (highest detail only), and from 0.22.7 any template
// of the mod's catalogue the recording names, split into a group per moving part (turrets, guns, wheels,
// propellers) that openbf42ReplayModelPose turns each frame. Soldiers (0.22.7) are skinned to their skeleton
// for the GPU, with their kit's worn parts on their bones and each of the kit's items on a joint of its own
// that follows the right hand while it is held; openbf42ReplaySoldierPose poses the skeleton each frame as the
// engine poses a soldier it is sent (the recording's states through the engine's state machine and clips).
#import <Foundation/Foundation.h>
#include "replay_models.h"
#include "animated_bundle_model.hpp"
#include "animation_profile.hpp"
#include "animation_script.hpp"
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
#include <chrono>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>
#include <set>

// Soldiers that move (0.22.7): what posing one needs, made once a model.
namespace obr {
// An animation clip as BoneAnimation::apply reads it, its values decoded once: per frame, per channel, the
// rotation (x, y, z, w) then the translation.
struct SoldierClip {unsigned frames=0;std::vector<std::string> bones;std::vector<float> values;};
struct SoldierRig {
    float height=0;std::array<float,2> lyingBounds{}; // the template's character height and lying aim bounds
    bf::SkeletalPose bind;                  // the skeleton at rest, transformed into the soldier object's frame (BF)
    size_t bones=0;int still=-1;            // joints [0, bones) are the skeleton's bones; still never moves
    int spine=-1,hand=-1;                   // Bip01 Spine (the aim's chain) and Bip01 R Hand (the items')
    std::vector<int> itemSlots;             // per item joint (bones + 1 + k): its kit slot
    std::map<int,std::string> itemNames;    // kit slot: the item's template, which the engine's item states are named after
    int mainSlot=-1;                        // the item held when the recording does not say
    std::vector<std::string> names;         // per joint
    std::vector<OBRJointPose> bindJoints,restJoints; // per joint, table frame: where the vertices were placed; standing
    std::map<const SoldierClip*,std::vector<int>> clipBones; // per clip, each channel's bone
    std::array<int,9> gaitLower,gaitUpper;  // per bf::replay::Gait, the states chosen (-2: not looked for yet)
    SoldierRig(){gaitLower.fill(-2);gaitUpper.fill(-2);}
};
// One soldier body's animation as the engine keeps it: its two state machines, its skeleton, the movement twist.
struct SoldierMotion {
    int model=-1;double born=-1;
    bool started=false,recorded=false;double t=0;
    std::optional<bf::AnimationInstance> lower,upper;
    bf::AnimationRandomStream random{1};
    bf::SkeletalPose pose;
    int recordedLower=-1,recordedUpper=-1,gaitShown=-1;
    float twist=0;
    bf::replay::GaitFilter gait;
};
}

struct OBRModels {
    struct Group {
        std::string name;                // the node's template, lower case ("" for a soldier)
        int engine=-1;                   // a propeller level's engine
        float x=0,y=0,z=0;               // where it rests relative to its parent group, table frame
        std::vector<bf::replay::StaticBatch> batches; // in the group's own frame
        std::vector<int> textures;       // per batch: index into textures, -1 untextured
        // A soldier's (0.22.7): per batch, per vertex its 4 joints and their weights; empty for a vehicle.
        std::vector<std::vector<uint16_t>> joints;
        std::vector<std::vector<float>> weights;
    };
    struct Model {
        std::vector<Group> groups;                    // parents first; group 0 the object itself
        std::vector<bf::replay::PoseGroup> pose;      // per group: parent, kind, rest rotation, radius, revs window
        std::vector<bf::replay::GroupPlace> places;   // per group: name and rest place on the root (BF), for parts
        bool turns=false,rolls=false;                 // has groups the recording turns; wheels or propellers
        std::shared_ptr<obr::SoldierRig> rig;         // a skinned soldier's skeleton (0.22.7)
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
    // Soldiers (0.22.7): the level's files, kept for the animation clips (read when a state first needs one);
    // the engine's soldier animation states (the whole authored set, numbered as the game numbers them, when
    // fullStates); fresh state machines copied for each soldier; the decoded clips; each body's animation.
    std::unique_ptr<bf::Vfs> files;
    std::unique_ptr<bf::AnimationStates> states;
    bool fullStates=false;
    std::optional<bf::AnimationInstance> lowerStart,upperStart;
    std::map<const bf::AnimationClip*,std::unique_ptr<obr::SoldierClip>> clips;
    std::map<uint32_t,obr::SoldierMotion> soldiers;
    // The recording's state numbers to the install's states (by the recording's own table when it has one).
    const OBRReplay* stateMapFor=nullptr;
    bool stateMapByName=false;
    std::vector<int> stateMap;
    std::set<std::string> said; // what posing has logged, once each
    uint64_t poses=0;
    // The torso's standing state when Ub_StandAim is a hub with no clip of its own (the whole authored set): the
    // first Ub_StandAim<item> with a clip; and each hub and item, resolved once.
    int upperFallback=-1;
    std::map<std::pair<int,std::string>,int> hubs;
    // Clips are read when first needed, on the main thread: at most two a frame, so a busy moment does not stall.
    std::chrono::steady_clock::time_point decodeWindow{};
    int decodes=0;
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
// A soldier's vertices' joints (0.22.7), batch by batch beside the batches' vertices.
using Joints=std::map<bf::replay::BatchKey,std::vector<bf::replay::VertexJoints>>;
// Per mesh part, per vertex: its joints, as the game's skin hangs it (SkinnedMesh: the skin's vertices matched
// to the mesh's, each influence's bone by name). jointOf names a skin bone's joint (-1 none); a vertex the
// skin does not reach keeps its place, on `still`. One influence moves its vertex whole, whatever its weight.
template<class JointOf>
std::vector<std::vector<bf::replay::VertexJoints>> skinJoints(const bf::Mesh& mesh,const bf::TrackSkin& skin,JointOf jointOf,int still){
    const auto matches=bf::matchTrackSkin(mesh,skin);
    std::vector<int> joints(skin.boneNames.size(),-1);
    for(size_t b=0;b<skin.boneNames.size();++b)joints[b]=jointOf(skin.boneNames[b]);
    const auto alone=bf::replay::vertexJoints({},still);
    std::vector<std::vector<bf::replay::VertexJoints>> out(mesh.parts.size());
    std::vector<std::pair<int,float>> influences;
    for(size_t p=0;p<mesh.parts.size();++p){
        out[p].assign(mesh.parts[p].vertices.size(),alone);
        for(size_t v=0;v<mesh.parts[p].vertices.size();++v){
            const int match=p<matches.size()&&v<matches[p].size()?matches[p][v]:-1;
            if(match<0||size_t(match)>=skin.vertices.size())continue;
            const auto& list=skin.vertices[size_t(match)].influences;
            influences.clear();
            for(const auto& i:list)influences.push_back({i.bone<joints.size()?joints[i.bone]:-1,list.size()==1?1.f:i.weight});
            out[p][v]=bf::replay::vertexJoints(influences,still);
        }
    }
    return out;
}
// Every batch's joints as long as its vertices: the vertices just added hang from `joint` alone (a rigid part).
void fillJoints(const Batches& batches,Joints& joints,int joint){
    const auto rigid=bf::replay::vertexJoints({{joint,1.f}},joint);
    for(const auto& [key,batch]:batches){
        auto& list=joints[key];
        const size_t count=batch.positions.size()/3;
        if(list.size()<count)list.resize(count,rigid);
    }
}
// A skinned mesh at its pose (positions relative to the soldier object). The skin moves only the positions,
// so the normals are made again from the posed triangles; `loaded` is the same mesh as read from the game,
// which shows which way its triangles face. 0.22.7: with each vertex's joints (per part, per vertex).
void addPosedMesh(Batches& batches,Joints& joints,const bf::Mesh& posed,const bf::Mesh& loaded,bf::V3 scale,
                  const std::vector<std::vector<bf::replay::VertexJoints>>& skin){
    const auto now=flatten(posed),before=flatten(loaded);
    const bool sameShape=before.positions.size()==now.positions.size()&&before.indices==now.indices;
    const bool flip=sameShape&&!bf::replay::trianglesFollowNormals(before.positions,before.normals,before.indices);
    // The skinned copy still holds the loaded normals: they tell a texture seam from a hard edge.
    const auto normals=bf::replay::posedNormals(now.positions,now.normals,now.indices,flip);
    float m[16];columnMajor(matrix_identity_float4x4,scale,m);
    std::vector<bf::replay::VertexIn> vertices;size_t first=0;
    for(size_t p=0;p<posed.parts.size();++p){
        const auto& part=posed.parts[p];
        vertices.clear();vertices.reserve(part.vertices.size());
        for(size_t v=0;v<part.vertices.size();++v){
            const size_t at=(first+v)*3;const auto uv=part.vertices[v].uv;
            vertices.push_back({now.positions[at],now.positions[at+1],now.positions[at+2],normals[at],normals[at+1],normals[at+2],finite(uv.x),finite(uv.y)});
        }
        first+=part.vertices.size();
        if(part.indices.empty())continue;
        const auto key=batchKey(part);
        bf::replay::addStaticPart(batches,key,vertices,part.indices,m,bf::replay::TableFrame{0,0});
        // addStaticPart appended every vertex of the part: its joints go in the same places.
        auto& list=joints[key];
        list.resize(batches.at(key).positions.size()/3-part.vertices.size(),bf::replay::vertexJoints({},0));
        for(size_t v=0;v<part.vertices.size();++v)
            list.push_back(p<skin.size()&&v<skin[p].size()?skin[p][v]:bf::replay::vertexJoints({},0));
    }
}

// A model as built: its groups, parents first, group 0 the object itself. Each group's frame is the rigid
// placement of its node relative to the object's root (BF's), and its batches are in that frame.
struct BuiltGroup {
    std::string name;int parent=-1;bf::replay::GroupKind kind=bf::replay::GroupKind::Fixed;
    bf::M4 frame=matrix_identity_float4x4;
    float radius=.5f;int engine=-1;float minRevs=-1,maxRevs=FLT_MAX;
    Batches batches;
    Joints joints;                         // a soldier's (0.22.7): its vertices' joints, beside the batches
    std::shared_ptr<obr::SoldierRig> rig;  // and its skeleton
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

// A soldier template's body (0.22.7): its skeleton at rest (where the vertices are placed) and standing (shown
// until posed), both transformed into the soldier object's frame; its parts placed at rest with their joints.
struct SoldierBody {
    bf::SkeletalPose bind,standing;
    float height=0;std::array<float,2> lyingBounds{};
    Batches batches;Joints joints;
};
// A soldier model as built: its batches with their joints, and its skeleton.
struct SkinnedSoldier {Batches batches;Joints joints;std::shared_ptr<obr::SoldierRig> rig;};

// Builds the models, sharing what several keys need: the level's vehicles (read once, with every template
// the recording names), each soldier body (placed once, then dressed in each kit), each kit's worn parts and
// each weapon.
class ModelBuilder {
    bf::Vfs& assets;
    std::string mode;
    std::set<std::string> vehicleNames;
    bool vehiclesTried=false;
    std::unique_ptr<bf::VehicleModels> vehicleModels;
    std::vector<std::string> kitNames;
    bool soldiersReady=false;
    // The engine's soldier animation states: the whole authored set (0.22.7, as the game numbers them), else
    // the land projection (standing only).
    std::optional<bf::AnimationProjection> animations;
    bool fullStates=false;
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
    void addKitParts(Batches&,Joints&,const std::string& kit,const bf::SkeletalPose&);
    void addWeapons(SkinnedSoldier&,const std::string& kit,const bf::SkeletalPose&,const std::string& key);
    const bf::VehicleModels* vehicles();
public:
    ModelBuilder(bf::Vfs& files,std::string modeName,std::set<std::string> vehicleList,std::vector<std::string> kitList):
        assets(files),mode(std::move(modeName)),vehicleNames(std::move(vehicleList)),kitNames(std::move(kitList)){}
    Built vehicle(const std::string& name);
    SkinnedSoldier soldier(const std::string& name,const std::string& kit,const std::string& key);
    // The animation states the soldiers were read with (null when no soldier was asked for), and whether
    // they are the whole authored set.
    const bf::AnimationStates* soldierStates() const {return animations?&animations->definitions:nullptr;}
    bool soldierStatesComplete() const {return fullStates;}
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
    // The engine's soldier animation states, the whole authored set as the game builds it (0.22.7: the
    // recording's states are its numbers); the land projection when that cannot be read (standing only).
    try{
        auto armed=bf::loadArmedAnimations(assets);
        std::cout<<"[replay] soldier animations: "<<armed.definitions.states.size()<<" states ("<<armed.missingClips.size()
            <<" clips missing, "<<armed.unresolvedReferences.size()<<" references unresolved)"<<std::endl;
        animations.emplace(std::move(armed));fullStates=true;
    }catch(const std::exception& e){
        std::cerr<<"[replay] the soldiers' animation states could not be read; they stand: "<<e.what()<<std::endl;
        try{animations.emplace(bf::loadLandAnimations(assets));}
        catch(const std::exception& e2){std::cerr<<"[replay] soldiers stand in their bind pose: "<<e2.what()<<std::endl;}
    }
    // The game's standing pose: the legs' Lb_Stand and the upper body's Ub_StandAim (the soldier's default
    // states), their first frame. Without them a soldier stands in the skeleton's bind pose.
    if(animations)for(const char* state:{"Lb_Stand","Ub_StandAim"})try{
        const auto& states=animations->definitions.states;
        int id=animations->definitions.find(state);
        if(id<0)throw std::runtime_error("no such state");
        // In the whole authored set a torso state can be a hub that picks the item's own (Ub_StandAimThompson):
        // then the first of those stands for it.
        if(states[size_t(id)].clips.empty()){
            auto lower=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;};
            const std::string prefix=lower(state);
            id=-1;
            for(size_t i=0;i<states.size()&&id<0;++i){
                const auto name=lower(states[i].name);
                if(name.size()>prefix.size()&&name.compare(0,prefix.size(),prefix)==0&&!states[i].clips.empty()&&states[i].clips.front().present)id=int(i);
            }
            if(id<0)throw std::runtime_error("no clip");
        }
        const auto& clip=states[size_t(id)].clips.front(); // the third-person clip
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

// The soldier's third-person body as SoldierBodyVisualModel and SoldierBodyPose build it, with each random part
// (heads, bodies) taking its first alternative. 0.22.7: placed at the skeleton's rest (the bind pose of the
// GPU skin), each vertex with its joints: a body part's from its skin, the head's (its own skeleton, its first
// bones bound to the soldier's: BFSoldier's face) through the soldier's bones it is bound to.
SoldierBody ModelBuilder::buildBody(const std::string& name){
    const auto definition=bf::SoldierVisualDefinition::load(assets,name);
    SoldierBody body;
    body.height=definition.characterHeight;body.lyingBounds=definition.lyingLookBounds;
    body.bind=bf::decodeSkeleton(assets.read(definition.skeleton));
    body.standing=body.bind;
    for(const auto& [clip,loop]:standing)try{clip.apply(body.standing,0.f,1.f,loop);} // lower body, then upper
    catch(const std::exception& e){std::cout<<"[replay] soldier "<<name<<": a standing clip left out: "<<e.what()<<std::endl;}
    // The skeleton's axes and the character's height: positions come out relative to the soldier object.
    const auto root=bf::soldierBodySkeletonRoot(definition.characterHeight,0);
    body.bind.transform(root);body.standing.transform(root);
    const int still=int(body.bind.bones.size()); // the joint after the bones
    // How far the skin's influences disagree about a vertex at rest (a GPU skin moves it from one place).
    float worst=0;size_t apart=0,vertices=0;
    auto measure=[&](const bf::TrackSkin& skin,const bf::SkeletalPose& pose,const std::function<int(const std::string&)>& boneOf){
        std::vector<int> bones;
        for(const auto& n:skin.boneNames)bones.push_back(boneOf(n));
        for(const auto& v:skin.vertices){
            if(v.influences.size()<2)continue;
            ++vertices;
            bf::V3 sum{0,0,0};std::vector<bf::V3> each;
            for(const auto& i:v.influences){
                const int bone=i.bone<bones.size()?bones[i.bone]:-1;
                if(bone<0||size_t(bone)>=pose.world.size())continue;
                each.push_back(bf::originalTransformPoint(pose.world[size_t(bone)],i.local));sum+=each.back()*i.weight;
            }
            float spread=0;
            for(const auto& p:each)spread=std::max(spread,float(simd_length(p-sum)));
            worst=std::max(worst,spread);
            if(spread>.01f)++apart;
        }
    };
    for(auto part:definition.parts)try{
        if(part.randomVariants){
            unsigned ordinal=0; // so the first alternative ("...1") is taken
            part.name=bf::soldierVariantName(part,ordinal);part.randomVariants=0;
            part=bf::resolveSoldierChildVisual(assets,std::move(part));
        }
        // Third-person parts at their nearest level of detail.
        if(part.firstPerson!=0||part.mesh.empty()||!bf::soldierVisualPartVisible(part,false,false,0))continue;
        const auto loaded=bf::loadVehicleMesh(assets,part.mesh);
        const auto skin=bf::decodeTrackSkin(assets.read(part.skin));
        if(!part.boundBone.empty()&&part.boundBoneCount>0){
            const int bone=body.bind.find(part.boundBone);
            if(bone<0)throw std::runtime_error("the skeleton has no "+part.boundBone);
            bf::AnimatedBundleModel face(assets,part);
            face.bindSoldierBones(body.bind,size_t(bone),unsigned(part.boundBoneCount));
            face.update(nullptr);
            const auto& head=face.skeleton();
            std::vector<int> parents;parents.reserve(head.bones.size());
            for(const auto& b:head.bones)parents.push_back(b.parent);
            const std::function<int(const std::string&)> jointOf=[&](const std::string& n){
                const int h=head.find(n);
                return h<0?-1:bf::replay::boundJoint(parents,h,part.boundBoneCount,bone);
            };
            const std::function<int(const std::string&)> headBone=[&](const std::string& n){return head.find(n);};
            measure(skin,head,headBone);
            addPosedMesh(body.batches,body.joints,face.geometry.mesh,loaded,part.scale,skinJoints(loaded,skin,jointOf,still));
        }else{
            const bf::SkinnedMesh skinned(loaded,skin,body.bind); // skinned at rest
            const std::function<int(const std::string&)> jointOf=[&](const std::string& n){return body.bind.find(n);};
            measure(skin,body.bind,jointOf);
            addPosedMesh(body.batches,body.joints,skinned.mesh,loaded,part.scale,skinJoints(loaded,skin,jointOf,still));
        }
    }catch(const std::exception& e){std::cout<<"[replay] soldier "<<name<<": part "<<part.name<<" left out: "<<e.what()<<std::endl;}
    if(body.batches.empty())throw std::runtime_error("the soldier "+name+" has no part that could be built");
    std::cout<<"[replay] soldier "<<name<<": "<<body.bind.bones.size()<<" bones; of "<<vertices<<" skin vertices on several bones, "
        <<apart<<" disagree by over 1 cm at rest (the most "<<worst*100<<" cm)"<<std::endl;
    return body;
}

// The kit's worn parts (helmets, packs, pouches) on their bones, as SoldierKitVisualModel places them; each
// hangs from its bone's joint.
void ModelBuilder::addKitParts(Batches& batches,Joints& joints,const std::string& kitName,const bf::SkeletalPose& pose){
    auto& visual=kitModels[kitName];
    if(!visual)visual=std::make_unique<bf::SoldierKitVisualModel>(assets,kits->kits.at(kitName));
    // A worn part with numbered alternatives stays hidden until the game picks one at spawn: show the first.
    std::map<size_t,std::string> firstOfSlot;
    for(const auto& part:visual->parts)firstOfSlot.emplace(part.wornSlot,part.name);
    for(auto& part:visual->parts)if(!part.visible&&part.name==firstOfSlot.at(part.wornSlot))part.visible=true;
    visual->update(pose);
    for(const auto& part:visual->parts){
        if(!part.visible)continue;
        const int bone=pose.find(part.bone);
        if(bone<0)continue; // update() has refused it already
        addMesh(batches,part.geometry,part.relative,part.scale);
        fillJoints(batches,joints,bone);
    }
}

// The kit's items in the right hand (0.22.7: every one, each on a joint of its own that follows the hand
// while it is held and is shrunk to nothing otherwise), at rest, highest detail. The one held when the
// recording does not say: the one the game holds after picking the kit up (pickupRetained ends by selecting
// slot 3, the main weapon), else the kit's first.
void ModelBuilder::addWeapons(SkinnedSoldier& out,const std::string& kitName,const bf::SkeletalPose& pose,const std::string& key){
    const auto& kit=kits->kits.at(kitName);
    auto& rig=*out.rig;
    if(kit.items.count(3))rig.mainSlot=3;
    else for(const int slot:kit.priority)if(kit.items.count(slot)){rig.mainSlot=slot;break;}
    const int hand=pose.find("Bip01 R Hand");
    if(hand<0)throw std::runtime_error("the skeleton has no right hand");
    for(const auto& [slot,item]:kit.items)try{
        const auto definition=kits->items.find(item);
        if(definition==kits->items.end())throw std::runtime_error("not read");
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
        model->update(pose.world.at(size_t(hand)));
        const int joint=int(rig.bones)+1+int(rig.itemSlots.size());
        size_t drawn=0;
        for(const auto& [node,mesh]:model->geometry){
            // Force the highest level of detail: child 0 of every level-of-detail node.
            if(!model->nodeVisible(node,matrix_identity_float4x4,bf::V3{0,0,0},1.f,1.f,true,true))continue;
            addMesh(out.batches,mesh,model->transforms.at(node),model->definition.nodes.at(node).scale);
            fillJoints(out.batches,out.joints,joint);
            ++drawn;
        }
        rig.itemSlots.push_back(slot);
        rig.itemNames[slot]=definition->second.name;
        if(!drawn)std::cout<<"[replay] model "<<key<<": item "<<item<<" has nothing to draw"<<std::endl;
    }catch(const std::exception& e){std::cout<<"[replay] model "<<key<<": item "<<item<<" left out: "<<e.what()<<std::endl;}
}

SkinnedSoldier ModelBuilder::soldier(const std::string& name,const std::string& kitName,const std::string& key){
    prepareSoldiers();
    const auto& b=body(name);
    SkinnedSoldier out;out.batches=b.batches;out.joints=b.joints;
    out.rig=std::make_shared<obr::SoldierRig>();
    auto& rig=*out.rig;
    rig.height=b.height;rig.lyingBounds=b.lyingBounds;rig.bind=b.bind;
    rig.bones=b.bind.bones.size();rig.still=int(rig.bones);
    rig.spine=b.bind.find("Bip01 Spine");rig.hand=b.bind.find("Bip01 R Hand");
    if(!kitName.empty()){
        if(!kits||!kits->kits.count(kitName)){
            std::string reason="not read";
            if(kits)for(const auto& issue:kits->issues)if(issue.rfind(kitName+": ",0)==0){reason=issue.substr(kitName.size()+2);break;}
            std::cout<<"[replay] model "<<key<<": the kit "<<kitName<<" is "<<reason<<"; the soldier stands without it"<<std::endl;
        }else{
            try{addKitParts(out.batches,out.joints,kitName,b.bind);}
            catch(const std::exception& e){std::cout<<"[replay] model "<<key<<": worn kit parts left out: "<<e.what()<<std::endl;}
            try{addWeapons(out,kitName,b.bind,key);}
            catch(const std::exception& e){std::cout<<"[replay] model "<<key<<": weapons left out: "<<e.what()<<std::endl;}
        }
    }
    // The joints: the bones, the still joint, the items (on the hand). Where the vertices were placed (rest)
    // and where a clone stands until posed (the standing pose, holding the main item).
    auto tableOf=[](const bf::M4& m){
        float c[16];
        for(int col=0;col<4;++col)for(int row=0;row<4;++row)c[col*4+row]=m.columns[col][row];
        return bf::replay::tableJoint(c);
    };
    const OBRJointPose identity{0,0,0,0,0,0,1,1};
    const size_t count=rig.bones+1+rig.itemSlots.size();
    rig.names.reserve(count);rig.bindJoints.reserve(count);rig.restJoints.reserve(count);
    for(size_t j=0;j<count;++j)rig.names.push_back("j"+std::to_string(j));
    for(size_t j=0;j<rig.bones;++j){rig.bindJoints.push_back(tableOf(b.bind.world.at(j)));rig.restJoints.push_back(tableOf(b.standing.world.at(j)));}
    rig.bindJoints.push_back(identity);rig.restJoints.push_back(identity);
    for(const int slot:rig.itemSlots){
        const auto hand=rig.hand>=0?tableOf(b.bind.world.at(size_t(rig.hand))):identity;
        const auto held=rig.hand>=0?tableOf(b.standing.world.at(size_t(rig.hand))):identity;
        rig.bindJoints.push_back(hand);
        rig.restJoints.push_back(slot==rig.mainSlot?held:bf::replay::hiddenJoint(held));
    }
    std::cout<<"[replay] model "<<key<<": skinned to "<<count<<" joints ("<<rig.bones<<" bones, "<<rig.itemSlots.size()<<" items"
        <<(rig.spine<0?"; no Bip01 Spine, so no aim":"")<<(rig.hand<0?"; no right hand":"")<<")"<<std::endl;
    return out;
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
        // Kept with the models (0.22.7): a soldier's animation clips are read when a state first needs one.
        auto files=std::make_unique<bf::Vfs>();
        bf::Vfs& assets=*files;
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
                else{
                    auto soldier=builder.soldier(key.name,key.kit,keys[i]);
                    built[i].resize(1);
                    built[i][0].batches=std::move(soldier.batches);built[i][0].joints=std::move(soldier.joints);built[i][0].rig=std::move(soldier.rig);
                }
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
                    if(from.rig){ // a soldier's vertices' joints, 4 per vertex, beside its batches (0.22.7)
                        const size_t vertexCount=batch.positions.size()/3;
                        auto list=from.joints[look];
                        if(list.size()!=vertexCount){
                            std::cerr<<"[replay] model "<<keys[i]<<": "<<list.size()<<" joints for "<<vertexCount<<" vertices; the rest stay still"<<std::endl;
                            list.resize(vertexCount,bf::replay::vertexJoints({},from.rig->still));
                        }
                        std::vector<uint16_t> joints;std::vector<float> weights;
                        joints.reserve(vertexCount*4);weights.reserve(vertexCount*4);
                        for(const auto& v:list)for(int k=0;k<4;++k){joints.push_back(v.joint[size_t(k)]);weights.push_back(v.weight[size_t(k)]);}
                        group.joints.push_back(std::move(joints));group.weights.push_back(std::move(weights));
                    }
                    group.batches.push_back(std::move(batch));
                }
                if(from.rig)model.rig=from.rig;
                model.turns|=from.kind==bf::replay::GroupKind::Turret;
                model.rolls|=from.kind==bf::replay::GroupKind::Wheel||from.kind==bf::replay::GroupKind::Propeller;
                model.groups.push_back(std::move(group));model.pose.push_back(pose);model.places.push_back(std::move(place));
            }
            if(model.groups.size()>1)++moving;
        }
        std::cout<<"[replay] models: "<<vehicles+soldiers<<" of "<<count<<" built (vehicles "<<vehicles<<", "<<moving<<" with moving parts; soldiers "
            <<soldiers<<"), "<<triangles<<" triangles, "<<models->textures.size()<<" textures ("<<textureBytes/1048576<<" MB)"<<std::endl;
        // What posing the soldiers needs (0.22.7): the engine's animation states and two fresh state machines
        // in the soldier's default states, copied for each soldier (making one checks the whole table).
        if(const auto* states=builder.soldierStates();states&&!states->states.empty())try{
            models->states=std::make_unique<bf::AnimationStates>(*states);
            models->fullStates=builder.soldierStatesComplete();
            const int lower=models->states->find("Lb_Stand"),upper=models->states->find("Ub_StandAim");
            models->upperFallback=upper;
            if(upper<0||models->states->states[size_t(upper)].clips.empty()){
                const auto& all=models->states->states;
                for(size_t i=0;i<all.size();++i){
                    std::string name=all[i].name;for(auto& c:name)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
                    if(name.size()>11&&name.compare(0,11,"ub_standaim")==0&&!all[i].clips.empty()&&all[i].clips.front().present){models->upperFallback=int(i);break;}
                }
            }
            models->lowerStart.emplace(*models->states,std::max(lower,0));
            models->upperStart.emplace(*models->lowerStart); // a copy, so the table is checked once
            models->upperStart->reset(std::max(models->upperFallback,0));
        }catch(const std::exception& e){
            models->lowerStart.reset();models->upperStart.reset();models->states.reset();
            std::cerr<<"[replay] the soldiers stand: their animation states are unusable: "<<e.what()<<std::endl;
        }
        models->files=std::move(files);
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
        std::vector<std::vector<uint16_t>>().swap(group.joints);std::vector<std::vector<float>>().swap(group.weights);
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

// Soldiers that move (0.22.7) ----------------------------------------------------------------------------------
int openbf42ReplayModelJointCount(const OBRModels* models,int model){
    const auto* m=modelAt(models,model);
    return m&&m->rig?int(m->rig->names.size()):0;
}
const char* openbf42ReplayModelJointName(const OBRModels* models,int model,int joint){
    const auto* m=modelAt(models,model);
    return m&&m->rig&&joint>=0&&joint<int(m->rig->names.size())?m->rig->names[size_t(joint)].c_str():"";
}
void openbf42ReplayModelJointInfo(const OBRModels* models,int model,int joint,OBRJointPose* bind,OBRJointPose* rest){
    const auto* m=modelAt(models,model);
    if(!m||!m->rig||joint<0||joint>=int(m->rig->names.size()))return;
    if(bind)*bind=m->rig->bindJoints[size_t(joint)];
    if(rest)*rest=m->rig->restJoints[size_t(joint)];
}
const uint16_t* openbf42ReplayModelGroupBatchJoints(const OBRModels* models,int model,int group,int batch){
    const auto* g=groupAt(models,model,group);
    return g&&batch>=0&&batch<int(g->joints.size())&&!g->joints[size_t(batch)].empty()?g->joints[size_t(batch)].data():nullptr;
}
const float* openbf42ReplayModelGroupBatchWeights(const OBRModels* models,int model,int group,int batch){
    const auto* g=groupAt(models,model,group);
    return g&&batch>=0&&batch<int(g->weights.size())&&!g->weights[size_t(batch)].empty()?g->weights[size_t(batch)].data():nullptr;
}

namespace {
void say(OBRModels& models,const std::string& message){ // once each: posing runs every frame
    if(models.said.size()<256&&models.said.insert(message).second)std::cerr<<message<<std::endl;
}
// A clip's values for every frame, decoded once (BoneAnimation::value); empty when it cannot be read.
const obr::SoldierClip& soldierClip(OBRModels& models,const bf::AnimationClip& clip){
    if(const auto found=models.clips.find(&clip);found!=models.clips.end()&&found->second)return *found->second;
    const auto now=std::chrono::steady_clock::now();
    if(now-models.decodeWindow>std::chrono::milliseconds(11)){models.decodeWindow=now;models.decodes=0;}
    static const obr::SoldierClip notYet; // read on a later frame; the soldier keeps the rest of his pose meanwhile
    if(models.decodes>=2)return notYet;
    ++models.decodes;
    auto& slot=models.clips[&clip];
    slot=std::make_unique<obr::SoldierClip>();
    try{
        if(!models.files)throw std::runtime_error("the level's files are gone");
        auto path=bf::canonical(clip.path); // as SoldierBodyPose::animation finds it
        if(std::filesystem::path(path).extension()!=".baf")path+=".baf";
        const auto animation=bf::decodeBoneAnimation(models.files->read(path));
        auto& out=*slot;
        const size_t channels=animation.channels.size();
        for(const auto& channel:animation.channels)out.bones.push_back(channel.bone);
        out.values.resize(size_t(animation.frameCount)*channels*7);
        for(unsigned f=0;f<animation.frameCount;++f)for(size_t c=0;c<channels;++c)for(unsigned k=0;k<7;++k)
            out.values[(size_t(f)*channels+c)*7+k]=animation.value(c,f,k);
        out.frames=animation.frameCount;
    }catch(const std::exception& e){
        *slot=obr::SoldierClip{};
        say(models,"[replay] soldiers: the clip "+clip.path+" could not be read: "+e.what());
    }
    return *slot;
}
// BoneAnimation::apply on a decoded clip, each channel's bone looked up once for the skeleton: the same
// frames, interpolation and weight, with the engine's own quaternion functions.
void applyClip(obr::SoldierRig& rig,const obr::SoldierClip& clip,bf::SkeletalPose& pose,float phase,float weight,bool loop){
    if(!clip.frames||clip.bones.empty())return;
    if(!std::isfinite(phase)||!std::isfinite(weight))throw std::runtime_error("Nonfinite bone animation phase or weight");
    auto& bones=rig.clipBones[&clip];
    if(bones.size()!=clip.bones.size()){bones.clear();for(const auto& name:clip.bones)bones.push_back(rig.bind.find(name));}
    const unsigned n=clip.frames;
    unsigned first=0,second=0;float fraction=0;
    if(!loop&&phase>1){
        if(n<2)throw std::runtime_error("Single-frame nonloop animation outside recovered interval");
        first=n-2;second=n-1;fraction=1;
    }else if(!loop&&phase<0){
        if(n<2)throw std::runtime_error("Single-frame nonloop animation outside recovered interval");
        second=1;
    }else{
        double integral;float wrapped=float(std::modf(double(phase),&integral));if(wrapped<0)wrapped+=1;
        const float frame=wrapped*float(loop?n:n-1);const unsigned whole=unsigned(frame);
        first=whole%n;second=(first+1)%n;fraction=frame-float(whole);
    }
    auto interpolate=[](bf::V3 a,bf::V3 b,float t){ // subtract, multiply, add, as the engine's
        for(unsigned i=0;i<3;++i){const float delta=b[i]-a[i];const float scaled=delta*t;a[i]=a[i]+scaled;}
        return a;
    };
    const size_t channels=clip.bones.size();
    for(size_t i=0;i<channels;++i){
        const int mapped=bones[i];
        if(mapped<0||size_t(mapped)>=pose.bones.size())continue;
        const float* a=&clip.values[(size_t(first)*channels+i)*7];
        const float* b=&clip.values[(size_t(second)*channels+i)*7];
        auto rotation=bf::skeletonSlerp(simd::float4{a[0],a[1],a[2],a[3]},simd::float4{b[0],b[1],b[2],b[3]},fraction);
        auto translation=interpolate(bf::V3{a[4],a[5],a[6]},bf::V3{b[4],b[5],b[6]},fraction);
        auto& target=pose.bones[size_t(mapped)].local;
        if(weight<1){
            rotation=bf::skeletonSlerp(bf::skeletonMatrixQuaternion(target),rotation,weight);
            translation=interpolate(target.columns[3].xyz,translation,weight);
        }
        target=bf::skeletonQuaternionMatrix(rotation);target.columns[3].xyz=translation;
    }
}
// A state machine's clips on the skeleton, as SoldierBodyPose::apply: the one fading out, then the current one.
void applyMachine(OBRModels& models,obr::SoldierRig& rig,bf::SkeletalPose& pose,const bf::AnimationInstance& machine){
    if(!machine.canSample(0))return;
    if(const auto* previous=machine.previousAnimationClip())
        applyClip(rig,soldierClip(models,*previous),pose,machine.previousPhase,1.f-machine.blend,previous->loop);
    if(const auto* active=machine.activeClip())
        applyClip(rig,soldierClip(models,*active),pose,machine.phase,machine.blend,active->loop);
}
// The install's state for one of the recording's numbers: by the recording's own table when it has one, else
// the number itself when the install's states are the whole authored set (the game numbers them the same).
int recordedState(OBRModels& models,const OBRReplay* replay,int number){
    if(models.stateMapFor!=replay){
        models.stateMapFor=replay;models.stateMap.clear();
        const int count=std::max(0,openbf42ReplayAnimationStateCount(replay));
        models.stateMapByName=count>0;
        if(count>0){
            std::vector<std::string> recorded(static_cast<size_t>(count)),ours;
            for(int i=0;i<count;++i){const char* name=openbf42ReplayAnimationStateName(replay,i);recorded[size_t(i)]=name?name:"";}
            ours.reserve(models.states->states.size());
            for(const auto& s:models.states->states)ours.push_back(s.name);
            models.stateMap=bf::replay::mapStateNames(recorded,ours);
            size_t named=0,found=0;
            for(size_t i=0;i<recorded.size();++i)if(!recorded[i].empty()){++named;if(models.stateMap[i]>=0)++found;}
            std::cout<<"[replay] soldiers: the recording names "<<named<<" animation states, "<<found<<" of them among this install's "
                <<models.states->states.size()<<std::endl;
        }else std::cout<<"[replay] soldiers: the recording has no animation state table; its state numbers are "
            <<(models.fullStates?"read as this install's own":"unreadable, so they walk by speed")<<std::endl;
    }
    if(number<0)return -1;
    if(models.stateMapByName)return size_t(number)<models.stateMap.size()?models.stateMap[size_t(number)]:-1;
    return models.fullStates&&size_t(number)<models.states->states.size()?number:-1;
}
// The first of a gait's states the install has, tried with the item's name after it first (the engine's item
// states are named so; a mod's per-weapon legs too).
int gaitState(const bf::AnimationStates& states,const std::vector<const char*>& names,const std::string& item){
    for(const char* name:names){
        if(!item.empty())if(const int id=states.find(std::string(name)+item);id>=0)return id;
        if(const int id=states.find(std::string(name));id>=0)return id;
    }
    return -1;
}
// The torso's state to show: a hub with no clip of its own (Ub_StandAim in the whole authored set) stays only
// when the item has its own state for the engine's item transition to find; else the standing fallback, or the
// arms would keep the bind pose and the machine search the table every frame.
int playableUpper(OBRModels& models,int state,const std::string& item){
    if(state<0||!models.states||size_t(state)>=models.states->states.size())return state;
    const auto& hub=models.states->states[size_t(state)];
    if(!hub.clips.empty())return state;
    const auto key=std::make_pair(state,item);
    if(const auto found=models.hubs.find(key);found!=models.hubs.end())return found->second;
    int out=models.upperFallback>=0?models.upperFallback:state;
    if(!item.empty())if(const int own=models.states->find(hub.name+item);own>=0&&!models.states->states[size_t(own)].clips.empty())out=state;
    if(models.hubs.size()<4096)models.hubs.emplace(key,out);
    return out;
}
// A state machine settled into `state` as if it had run for `elapsed` seconds: its clip chosen with nothing to
// fade from (a seek, or a soldier first seen), then advanced as the engine advances it.
void settle(bf::AnimationInstance& machine,int state,double elapsed,const bf::AnimationRandom& random,const std::string& item){
    if(state<0)return;
    machine.setCurrent(state);
    machine.update(0.f,0,random,item);
    machine.blend=1;
    const float seconds=float(std::clamp(elapsed,0.0,60.0));
    if(seconds>0)machine.update(seconds,0,random,item);
}
bool finiteJoint(const OBRJointPose& j){
    return std::isfinite(j.x)&&std::isfinite(j.y)&&std::isfinite(j.z)&&std::isfinite(j.qx)&&std::isfinite(j.qy)&&
        std::isfinite(j.qz)&&std::isfinite(j.qw)&&std::isfinite(j.scale);
}
// One soldier's joints at t (openbf42ReplaySoldierPose); false when he can only stand.
bool poseSoldier(OBRModels& models,obr::SoldierRig& rig,const OBRReplay* replay,int model,uint32_t object,double t,OBRJointPose* out,int count){
    if(!models.states||!models.lowerStart||!models.upperStart){say(models,"[replay] soldiers stand: there are no animation states");return false;}
    // Bodies not posed for a while are forgotten (an id comes back as a new body, and a seek starts over anyway).
    if(++models.poses%4096==0&&models.soldiers.size()>128)
        for(auto it=models.soldiers.begin();it!=models.soldiers.end();)it=std::fabs(it->second.t-t)>30?models.soldiers.erase(it):std::next(it);
    OBRSoldierState st{};
    const bool recorded=replay&&openbf42ReplaySoldierStateAt(replay,object,t,&st)!=0;
    auto& m=models.soldiers[object];
    if(m.model!=model||(recorded&&m.born!=st.born)){ // another body on this id, or a kit picked up
        m=obr::SoldierMotion{};
        m.model=model;m.born=recorded?st.born:-1;
        m.random.seed=object*2654435761u+12345u;
        m.pose=rig.bind;
    }
    if(!m.lower)m.lower.emplace(*models.lowerStart);
    if(!m.upper)m.upper.emplace(*models.upperStart);
    const bool seek=!m.started||t<m.t||t-m.t>1;
    const float dt=seek?0.f:float(t-m.t);
    m.started=true;m.t=t;
    auto& stream=m.random;
    const bf::AnimationRandom random=[&stream]()->uint32_t{return stream.next();};
    int lower=-1,upper=-1;
    if(recorded){lower=recordedState(models,replay,st.lower);upper=recordedState(models,replay,st.upper);}
    const bool driven=lower>=0||upper>=0;
    int held=rig.mainSlot;bf::SoldierLook look{0,0};uint16_t bits=0;
    if(driven){held=bf::replay::heldSlot(st.item,rig.itemSlots,rig.mainSlot);look.pitch=st.pitch;look.yaw=st.twist;bits=uint16_t(st.bits);}
    static const std::string noItem;
    const auto named=rig.itemNames.find(held);
    const std::string& item=named!=rig.itemNames.end()?named->second:noItem;
    if(driven)upper=playableUpper(models,upper,item);
    if(driven){
        // The recording's states, as the engine takes a soldier's states from the network: each set when it
        // changes, the state machine running on between (clips, fades, completion and item transitions).
        if(seek||!m.recorded){
            m.lower.emplace(*models.lowerStart);m.upper.emplace(*models.upperStart);
            settle(*m.lower,lower,t-st.lowerSince,random,item);
            m.upper->synchronizedPhase=m.lower->phase;
            settle(*m.upper,upper,t-st.upperSince,random,item);
            m.twist=bf::soldierMovementTwistTarget(bits);
        }else{
            if(lower>=0&&lower!=m.recordedLower)m.lower->setCurrent(lower);
            if(upper>=0&&upper!=m.recordedUpper)m.upper->setCurrent(upper);
        }
        m.recordedLower=lower;m.recordedUpper=upper;m.gaitShown=-1;
    }else{
        // No states: stand, walk or run by his speed along his heading and to his right (BF's object z and x).
        float forward=0,right=0,vx=0,vy=0,vz=0;OBRPose p{};
        if(replay&&openbf42ReplayObjectVelocity(replay,object,t,&vx,&vy,&vz)&&openbf42ReplayObjectPose(replay,object,t,&p)){
            const float fx=2*(p.qx*p.qz+p.qw*p.qy),fy=2*(p.qy*p.qz-p.qw*p.qx),fz=1-2*(p.qx*p.qx+p.qy*p.qy);
            const float rx=1-2*(p.qy*p.qy+p.qz*p.qz),ry=2*(p.qx*p.qy+p.qw*p.qz),rz=2*(p.qx*p.qz-p.qw*p.qy);
            forward=vx*fx+vy*fy+vz*fz;right=vx*rx+vy*ry+vz*rz;
        }
        if(seek)m.gait=bf::replay::GaitFilter{};
        const int gait=std::clamp(m.gait.update(int(bf::replay::gaitFor(forward,right)),t),0,8);
        auto& lowerState=rig.gaitLower[size_t(gait)];
        auto& upperState=rig.gaitUpper[size_t(gait)];
        if(lowerState==-2)lowerState=gaitState(*models.states,bf::replay::gaitLowerStates(bf::replay::Gait(gait)),item);
        if(upperState==-2)upperState=gaitState(*models.states,bf::replay::gaitUpperStates(bf::replay::Gait(gait)),item);
        const int upperShown=playableUpper(models,upperState,item);
        if(seek||m.recorded){
            m.lower.emplace(*models.lowerStart);m.upper.emplace(*models.upperStart);
            const double offset=double(((object*2654435761u)>>16)&1023)/1024.0; // a step of his own: a squad is not in step
            settle(*m.lower,lowerState,offset,random,item);
            m.upper->synchronizedPhase=m.lower->phase;
            settle(*m.upper,upperShown,offset,random,item);
            m.twist=0;
        }else if(gait!=m.gaitShown){
            if(lowerState>=0)m.lower->setCurrent(lowerState);
            if(upperShown>=0)m.upper->setCurrent(upperShown);
        }
        m.gaitShown=gait;m.recordedLower=m.recordedUpper=-1;
    }
    m.recorded=driven;
    // The engine's third-person soldier, in its order (RemoteActorWorld143::updateThirdPersonSoldier): the two
    // clocks, the legs' then the torso's clips, the movement twist, the aim on the spine, the skeleton. The clocks
    // as advanceSoldierBodyClocks(.., firstPerson false, visualPhase false, ..) runs them, less its face and
    // weapon commands (the table draws neither; they look a state up by name, every frame).
    if(m.lower->current>=0)m.lower->update(dt,0,random,item);
    if(m.upper->current>=0){m.upper->synchronizedPhase=m.lower->phase;m.upper->update(dt,0,random,item);}
    applyMachine(models,rig,m.pose,*m.lower);
    applyMachine(models,rig,m.pose,*m.upper);
    m.twist=bf::soldierMovementTwistStep(m.twist,bf::soldierMovementTwistTarget(bits),dt);
    if(rig.spine>=0&&size_t(rig.spine)+5<m.pose.bones.size()){
        auto bounds=rig.lyingBounds;
        if(bounds[1]>bounds[0])std::swap(bounds[0],bounds[1]);
        bf::applySoldierBodyAim(m.pose,rig.spine,look,m.lower->flags(),bounds,m.twist);
    }
    m.pose.transform(bf::soldierBodySkeletonRoot(rig.height,m.twist));
    // The joints on the table: the bones, the still joint, each item on the hand (shown while it is held).
    float c[16];
    auto tableOf=[&c](const bf::M4& w){
        for(int col=0;col<4;++col)for(int row=0;row<4;++row)c[col*4+row]=w.columns[col][row];
        return bf::replay::tableJoint(c);
    };
    const OBRJointPose identity{0,0,0,0,0,0,1,1};
    const bool hasHand=rig.hand>=0&&size_t(rig.hand)<m.pose.world.size();
    const OBRJointPose hand=hasHand?tableOf(m.pose.world[size_t(rig.hand)]):identity;
    for(int j=0;j<count;++j){
        const size_t at=size_t(j);
        if(at<rig.bones&&at<m.pose.world.size())out[j]=tableOf(m.pose.world[at]);
        else if(at<=rig.bones)out[j]=identity;
        else{
            const size_t k=at-rig.bones-1;
            out[j]=k<rig.itemSlots.size()&&rig.itemSlots[k]==held?hand:bf::replay::hiddenJoint(hand);
        }
        if(!finiteJoint(out[j]))throw std::runtime_error("a joint is not a number");
    }
    return true;
}
}

int openbf42ReplaySoldierPose(OBRModels* models,const OBRReplay* replay,int model,uint32_t object,double t,OBRJointPose* out,int max){
    if(!models||!out||max<=0||model<0||model>=int(models->models.size()))return 0;
    auto* rig=models->models[size_t(model)].rig.get();
    if(!rig)return 0;
    const int count=int(std::min(rig->restJoints.size(),size_t(max)));
    try{
        if(poseSoldier(*models,*rig,replay,model,object,t,out,count))return count;
    }catch(const std::exception& e){
        say(*models,std::string("[replay] soldiers: a pose failed, the soldier stands (")+e.what()+")");
        models->soldiers.erase(object); // started over next time
    }
    std::copy(rig->restJoints.begin(),rig->restJoints.begin()+count,out);
    return count;
}
