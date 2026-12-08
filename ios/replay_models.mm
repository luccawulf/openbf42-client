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
#include "replay_flags.h"
#include "replay_viewmodel.h" // 0.22.9: the skinning shared with the first-person arms (end of this file)
#include "animated_bundle_model.hpp"
#include "animation_profile.hpp"
#include "animation_script.hpp"
#include "collision_transform.hpp"
#include "conquest.hpp"
#include "dds.hpp"
#include "environment.hpp"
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
    std::map<int,float> itemZoomFov;        // kit slot: the weapon's zoomFov (0.22.9, the camera window's zoom), -1 none
    int mainSlot=-1;                        // the item held when the recording does not say
    std::vector<std::string> names;         // per joint
    std::vector<OBRJointPose> bindJoints,restJoints; // per joint, table frame: where the vertices were placed; standing
    std::map<const SoldierClip*,std::vector<int>> clipBones; // per clip, each channel's bone
    std::array<int,9> gaitLower;            // per bf::replay::Gait, the legs' state (-2: not looked for yet)
    SoldierRig(){gaitLower.fill(-2);}       // 0.22.8: the torso's is by item (OBRModels::gaitUppers)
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
    // 0.22.8: the item in hand as the last shot named it, when the torso fires because of a shot (until the
    // burst's last shot is past), the item shown last (a new one raises it), and the clip each machine showed
    // last (shown while a clip nobody predicted is read).
    std::string fired;int firedSlot=-1; // and its kit slot (-1: the kit has none of that name)
    double firingUntil=-1;
    int heldShown=-1;
    std::array<const SoldierClip*,2> shown{};
};
}

struct OBRModels {
    struct Group {
        std::string name;                // the node's template, lower case ("" for a soldier)
        int engine=-1;                   // a propeller level's engine
        float x=0,y=0,z=0;               // where it rests relative to its parent group, table frame
        std::vector<bf::replay::StaticBatch> batches; // in the group's own frame
        std::vector<int> textures;       // per batch: index into textures, -1 untextured
        std::vector<bf::replay::PartLight> lights; // per batch: how its shader lights it (0.22.8)
        // A soldier's (0.22.7): per batch, per vertex its 4 joints and their weights; empty for a vehicle.
        std::vector<std::vector<uint16_t>> joints;
        std::vector<std::vector<float>> weights;
    };
    struct Model {
        std::vector<Group> groups;                    // parents first; group 0 the object itself
        std::vector<bf::replay::PoseGroup> pose;      // per group: parent, kind, rest rotation, radius, revs window
        std::vector<bf::replay::GroupPlace> places;   // per group: name and rest place on the root (BF), for parts
        bool turns=false,rolls=false;                 // has groups the recording turns; wheels or propellers
        float smallestWheel=0;                        // its smallest wheel's radius, 0 without wheels (0.22.8)
        std::string key;                              // the recording's model key, for the log (0.22.8)
        std::shared_ptr<obr::SoldierRig> rig;         // a skinned soldier's skeleton (0.22.7)
        // 0.22.9, the camera window: the root's bounding radius, and each Camera node in its group's frame (table frame).
        float radius=0;
        struct Camera {std::string seat;int group=0;bool driver=false;float x=0,y=0,z=0;bf::replay::Quat q;};
        std::vector<Camera> cameras;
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
    // 0.22.8: every clip the recording can need is read while the models are built (preloadClips); one nobody
    // predicted is read when first needed, on the main thread, at most two a frame, the nearest clip already
    // read showing meanwhile.
    std::chrono::steady_clock::time_point decodeWindow{};
    int decodes=0;
    // The models' light (0.22.8), from the level's init.con.
    OBRModelLighting lighting{};
    // Each soldier body's shots (0.22.8), in time order, with the weapon fired: they start the engine's firing
    // states (the recording's own states miss most of them between samples) and name the item in hand.
    std::map<uint32_t,std::vector<std::pair<double,std::string>>> shots;
    // A recorded state number the install lacks, retargeted for an item (retargetState), resolved once each; the
    // recording's own state names; the engine's default torso state (the Ub_StandAim hub), -1 when none.
    std::map<std::pair<int,std::string>,int> retargets;
    std::vector<std::string> recordedNames;
    int standAimHub=-1;
    std::map<std::pair<int,std::string>,int> gaitUppers; // per gait and item: the torso's state + 2 (0 not asked yet)
    // The game's own flags (0.22.9, replay_flags.mm), built with the models; null when the recording has none.
    std::unique_ptr<OBRFlagModels,void(*)(OBRFlagModels*)> flags{nullptr,obr::freeFlags};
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

// The batch a mesh part goes into, as the buildings' (replay_bridge.mm loadStatics). 0.22.8: with how its shader
// lights it (lighting, depthWrite, materialDiffuse), which the models' material follows.
bf::replay::BatchKey batchKey(const bf::MeshPart& part){
    bf::replay::BatchKey key;key.alphaTest=part.alphaTest&&!part.texture.empty();
    key.alphaRef=part.alphaTestRef;key.twoSided=part.twoSided;key.transparent=part.transparent;
    bf::replay::PartLight light;light.lit=part.lighting&&!part.defaultShader;light.depthWrite=part.depthWrite;
    light.diffuse={part.materialDiffuse.x,part.materialDiffuse.y,part.materialDiffuse.z};
    key.texture=bf::replay::withPartLight(part.texture,light);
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
// 0.22.8: with each influence's place in its joint's bind frame (BF, the soldier object's): frameOf gives the
// matrix taking the skin bone's local place there (identity for the soldier's own bones; for a head's, its
// bone at rest seen from the soldier joint it rides), so the skin's bind frames can be fitted (fitSkinBinds).
template<class JointOf,class FrameOf>
std::vector<std::vector<bf::replay::VertexJoints>> skinJoints(const bf::Mesh& mesh,const bf::TrackSkin& skin,JointOf jointOf,FrameOf frameOf,int still){
    const auto matches=bf::matchTrackSkin(mesh,skin);
    std::vector<int> joints(skin.boneNames.size(),-1);
    std::vector<bf::M4> frames(skin.boneNames.size(),matrix_identity_float4x4);
    for(size_t b=0;b<skin.boneNames.size();++b){joints[b]=jointOf(skin.boneNames[b]);frames[b]=frameOf(skin.boneNames[b]);}
    const auto alone=bf::replay::vertexJoints({},still);
    std::vector<std::vector<bf::replay::VertexJoints>> out(mesh.parts.size());
    std::vector<std::pair<int,float>> influences;
    std::vector<std::array<float,3>> places;
    for(size_t p=0;p<mesh.parts.size();++p){
        out[p].assign(mesh.parts[p].vertices.size(),alone);
        for(size_t v=0;v<mesh.parts[p].vertices.size();++v){
            const int match=p<matches.size()&&v<matches[p].size()?matches[p][v]:-1;
            if(match<0||size_t(match)>=skin.vertices.size())continue;
            const auto& list=skin.vertices[size_t(match)].influences;
            influences.clear();places.clear();
            for(const auto& i:list){
                const bool known=i.bone<joints.size();
                influences.push_back({known?joints[i.bone]:-1,list.size()==1?1.f:i.weight});
                const auto at=known?bf::originalTransformPoint(frames[i.bone],i.local):i.local;
                places.push_back({at.x,at.y,at.z});
            }
            out[p][v]=bf::replay::vertexJoints(influences,still,&places);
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
    // A part drawn at another size keeps its places out of the fit (fitSoldierSkin): they are the skin's, unscaled.
    const bool unscaled=scale.x==1&&scale.y==1&&scale.z==1;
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
        for(size_t v=0;v<part.vertices.size();++v){
            list.push_back(p<skin.size()&&v<skin[p].size()?skin[p][v]:bf::replay::vertexJoints({},0));
            if(!unscaled)list.back().placed=false;
        }
    }
}

// A model as built: its groups, parents first, group 0 the object itself. Each group's frame is the rigid
// placement of its node relative to the object's root (BF's), and its batches are in that frame.
struct BuiltGroup {
    std::string name;int parent=-1;bf::replay::GroupKind kind=bf::replay::GroupKind::Fixed;
    bf::M4 frame=matrix_identity_float4x4;
    float radius=.5f;int engine=-1;float minRevs=-1,maxRevs=FLT_MAX;
    std::array<float,3> axle{0,0,0}; // a wheel's axle in its own frame, the table's handedness (0.22.8)
    Batches batches;
    Joints joints;                         // a soldier's (0.22.7): its vertices' joints, beside the batches
    std::shared_ptr<obr::SoldierRig> rig;  // and its skeleton
    // 0.22.9, on group 0 of a vehicle: its bounding radius and its Camera nodes (each on the root, BF's frame, with the
    // group it rides in and its seat's template).
    float boundingRadius=0;
    struct Camera {std::string seat;int group=0,id=0;bool driver=false;bf::M4 frame=matrix_identity_float4x4;};
    std::vector<Camera> cameras;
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
    // 0.22.9: the driver's cockpit (viewer.mm's useCockpit for the root's own seat, seen from inside): a seated
    // alternative's internal mesh in a Cockpit group, and the node it replaces, with all that hangs from it, in an
    // Exterior group; both at their parent group's frame. Placed below, once `place` is known.
    std::vector<std::pair<size_t,size_t>> cockpits; // (cockpit group, node)
    for(size_t ni=root+1;ni<model.nodes.size();++ni){
        if(!index.contains(root,ni))continue;
        const auto& node=model.nodes[ni];
        const int parent=node.parent>=0&&groupOf[size_t(node.parent)]>=0?groupOf[size_t(node.parent)]:0;
        if((node.seatedAlternative||!node.seatedMesh.empty())&&node.parent>=0&&index.controlOwner(ni)==std::optional<size_t>(root)){
            BuiltGroup exterior;exterior.name=node.name;exterior.parent=parent;exterior.kind=bf::replay::GroupKind::Exterior;
            exterior.frame=groups[size_t(parent)].frame;
            BuiltGroup inside;inside.name="cockpit "+node.name;inside.parent=parent;inside.kind=bf::replay::GroupKind::Cockpit;
            inside.frame=groups[size_t(parent)].frame;
            groups.push_back(std::move(inside));
            cockpits.emplace_back(groups.size()-1,ni);
            groupOf[ni]=int(groups.size());
            groups.push_back(std::move(exterior));
            continue;
        }
        bf::replay::GroupKind kind=bf::replay::GroupKind::Fixed;
        if(node.type=="rotationalbundle")kind=bf::replay::GroupKind::Turret;
        else if(node.type=="spring"&&!node.mesh.empty())kind=bf::replay::GroupKind::Wheel;
        if(kind==bf::replay::GroupKind::Fixed){groupOf[ni]=parent;continue;}
        BuiltGroup group;group.name=node.name;group.parent=parent;group.kind=kind;group.frame=rigidFrame(onRoot(node.model));
        if(kind==bf::replay::GroupKind::Wheel){
            group.radius=wheelRadius(all,node);
            // Its axle (0.22.8): ResponsePhysics::SpinWheel sets the spring's relative rotation to a pitch of the
            // spin angle (vehicle_dynamics.cpp calls.spin), so a wheel turns about its parent node's x: a steering
            // bundle's when it hangs from one. That x in the wheel's own frame, z turned round for the table.
            const bf::M4 above=node.parent>=0?rigidFrame(onRoot(model.nodes[size_t(node.parent)].model)):matrix_identity_float4x4;
            const simd::float3 x=above.columns[0].xyz;
            group.axle={simd_dot(group.frame.columns[0].xyz,x),simd_dot(group.frame.columns[1].xyz,x),-simd_dot(group.frame.columns[2].xyz,x)};
        }
        groupOf[ni]=int(groups.size());
        groups.push_back(std::move(group));
    }
    // A mesh placed (relative to the chosen root) into a group, in the group's own frame.
    auto place=[&](size_t group,const std::string& mesh,const bf::M4& world,bf::V3 scale){
        if(mesh.empty()||group>=groups.size())return;
        const auto found=all.meshes.find(mesh);
        if(found!=all.meshes.end())addMesh(groups[group].batches,found->second,simd_mul(simd_inverse(groups[group].frame),world),scale);
    };
    for(const auto& [group,ni]:cockpits){
        const auto& node=model.nodes[ni];
        if(!node.seatedMesh.empty())
            place(group,node.seatedMesh,onRoot(bf::originalMatrixMultiply(node.seatedRelative,model.nodes[size_t(node.parent)].model)),node.seatedScale);
    }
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
    // 0.22.9, the camera window: each Camera node, its seat's eye (the PlayerControlObject it belongs to, as
    // vehicle_entry.cpp vehiclePositions finds them, the lowest cameraId first), and the root's bounding radius as the
    // game measures it (ObjectNode::boundingRadius: a part's mesh radius about its origin, a child's distance plus its own).
    for(size_t ni=root;ni<model.nodes.size();++ni){
        if(!index.contains(root,ni)||model.nodes[ni].type!="camera")continue;
        BuiltGroup::Camera camera;
        const auto owner=index.controlOwner(ni);
        camera.seat=owner?model.nodes[*owner].name:std::string();
        camera.driver=!owner||*owner==root;
        camera.group=groupOf[ni]>=0?groupOf[ni]:0;
        camera.frame=rigidFrame(onRoot(model.nodes[ni].model));
        if(model.nodes[ni].properties.count("cameraid"))try{camera.id=int(model.nodes[ni].scalar("cameraid"));}catch(const std::exception&){}
        groups[0].cameras.push_back(std::move(camera));
    }
    std::stable_sort(groups[0].cameras.begin(),groups[0].cameras.end(),[](const auto& a,const auto& b){return a.id<b.id;});
    auto meshRadius=[&](const std::string& mesh,bf::V3 scale){
        const auto found=all.meshes.find(mesh);
        if(mesh.empty()||found==all.meshes.end())return 0.f;
        const float r=found->second.bounds.originRadius()*std::max({std::fabs(scale.x),std::fabs(scale.y),std::fabs(scale.z)});
        return std::isfinite(r)?r:0.f;
    };
    std::vector<float> radius(model.nodes.size(),0.f);
    for(size_t ni=root;ni<model.nodes.size();++ni)if(index.contains(root,ni))radius[ni]=meshRadius(model.nodes[ni].mesh,model.nodes[ni].meshScale);
    for(const auto& visual:model.distanceRender){
        if(visual.levels.empty()||visual.lodNode>=model.nodes.size()||!index.contains(root,visual.lodNode))continue;
        const auto& nearest=visual.levels.front();
        radius[visual.lodNode]=std::max(radius[visual.lodNode],simd_length(nearest.relative.columns[3].xyz)+meshRadius(nearest.mesh,nearest.meshScale));
    }
    for(size_t ni=model.nodes.size();ni-->root+1;){ // children after their parents: each is whole before its parent takes it
        const int parent=model.nodes[ni].parent;
        if(!index.contains(root,ni)||parent<int(root)||size_t(parent)>=ni)continue;
        const float reach=simd_length(model.nodes[ni].relative.columns[3].xyz)+radius[ni];
        if(std::isfinite(reach))radius[size_t(parent)]=std::max(radius[size_t(parent)],reach);
    }
    groups[0].boundingRadius=radius[root];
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
    std::string vehicleFolder; // the mode folder they were read with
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
    // The level's control point templates for the flags (0.22.9): the vehicles' catalogue, and the folder read.
    const bf::VehicleModels* controlPoints(std::string& folder){const auto* all=vehicles();folder=vehicleFolder;return all;}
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
    vehicleFolder=folder;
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
            // A head bone's places, seen from the soldier joint it rides (0.22.8).
            const auto frameOf=[&](const std::string& n)->bf::M4{
                const int h=head.find(n),j=jointOf(n);
                if(h<0||j<0||size_t(h)>=head.world.size()||size_t(j)>=body.bind.world.size())return matrix_identity_float4x4;
                return simd_mul(simd_inverse(body.bind.world[size_t(j)]),head.world[size_t(h)]);
            };
            const std::function<int(const std::string&)> headBone=[&](const std::string& n){return head.find(n);};
            measure(skin,head,headBone);
            addPosedMesh(body.batches,body.joints,face.geometry.mesh,loaded,part.scale,skinJoints(loaded,skin,jointOf,frameOf,still));
        }else{
            const bf::SkinnedMesh skinned(loaded,skin,body.bind); // skinned at rest
            const std::function<int(const std::string&)> jointOf=[&](const std::string& n){return body.bind.find(n);};
            const auto frameOf=[](const std::string&)->bf::M4{return matrix_identity_float4x4;};
            measure(skin,body.bind,jointOf);
            addPosedMesh(body.batches,body.joints,skinned.mesh,loaded,part.scale,skinJoints(loaded,skin,jointOf,frameOf,still));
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
        rig.itemZoomFov[slot]=definition->second.zoom.fieldOfView; // 0.22.9
        if(!drawn)std::cout<<"[replay] model "<<key<<": item "<<item<<" has nothing to draw"<<std::endl;
    }catch(const std::exception& e){std::cout<<"[replay] model "<<key<<": item "<<item<<" left out: "<<e.what()<<std::endl;}
}

// The skin's own bind frames (0.22.8): each bone's frame refitted so every vertex the skin shares between bones has
// one place in them (bf::replay::fitSkinBinds), every vertex then placed there and turned with its bones' frames.
// The GPU's skin, sum w W A^-1 v, is then the engine's SkinnedMesh sum, sum w W l. Joints: the bones (fitted),
// the still joint and the items (rigid; their vertices only follow their joint's frame).
void fitSoldierSkin(SkinnedSoldier& out,const bf::SkeletalPose& bind,const std::string& key){
    auto& rig=*out.rig;
    const size_t count=rig.bones+1+rig.itemSlots.size();
    auto rigidOf=[](const bf::M4& m){
        bf::replay::Rigid r;
        r.q=bf::replay::quatFromBasis({m.columns[0].x,m.columns[0].y,m.columns[0].z},{m.columns[1].x,m.columns[1].y,m.columns[1].z},
                                      {m.columns[2].x,m.columns[2].y,m.columns[2].z});
        r.t={m.columns[3].x,m.columns[3].y,m.columns[3].z};
        return r;
    };
    std::vector<bf::replay::Rigid> rest(count);
    for(size_t j=0;j<rig.bones&&j<bind.world.size();++j)rest[j]=rigidOf(bind.world[j]);
    for(size_t k=0;k<rig.itemSlots.size();++k)
        if(rig.hand>=0&&size_t(rig.hand)<bind.world.size())rest[rig.bones+1+k]=rigidOf(bind.world[size_t(rig.hand)]);
    // A vertex's places must give where it was put at rest (the skin's weighted places in the skeleton's frames);
    // one that does not (a part whose bones are not the soldier's frames) is left out and moved as before.
    size_t refused=0;
    for(auto& [look,list]:out.joints){
        const auto found=out.batches.find(look);
        if(found==out.batches.end())continue;
        const auto& positions=found->second.positions;
        for(size_t i=0;i<list.size()&&i*3+2<positions.size();++i){
            auto& v=list[i];
            if(!v.placed)continue;
            const auto at=bf::replay::skinPlace(rest,bf::replay::skinVertex(v));
            const float dx=at[0]-positions[i*3],dy=at[1]-positions[i*3+1],dz=at[2]+positions[i*3+2];
            if(!(dx*dx+dy*dy+dz*dz<.03f*.03f)){v.placed=false;++refused;}
        }
    }
    std::vector<bf::replay::SkinVertex> shared;
    for(const auto& [look,list]:out.joints)for(const auto& v:list){
        if(!v.placed)continue;
        auto s=bf::replay::skinVertex(v);
        bool bones=s.count>1;
        for(int k=0;k<s.count;++k)if(size_t(s.joint[size_t(k)])>=rig.bones)bones=false; // the fit is the bones'
        if(bones)shared.push_back(s);
    }
    auto fitted=rest;
    bf::replay::fitSkinBinds(fitted,shared);
    auto spread=[&](const std::vector<bf::replay::Rigid>& binds){
        std::vector<float> s;s.reserve(shared.size());
        for(const auto& v:shared)s.push_back(bf::replay::skinSpread(binds,v));
        std::sort(s.begin(),s.end());
        return s.empty()?std::pair<float,float>{0,0}:std::pair<float,float>{s[s.size()/2],s.back()};
    };
    const auto before=spread(rest),after=spread(fitted);
    // Every vertex in the fitted frames (BF: the table's z turned round).
    for(auto& [look,batch]:out.batches){
        const auto found=out.joints.find(look);
        if(found==out.joints.end())continue;
        const auto& list=found->second;
        const size_t n=std::min(batch.positions.size()/3,list.size());
        const bool withNormals=batch.normals.size()==batch.positions.size();
        for(size_t i=0;i<n;++i){
            const auto& v=list[i];
            const std::array<float,3> at{batch.positions[i*3],batch.positions[i*3+1],-batch.positions[i*3+2]};
            std::array<float,3> place=at;
            if(v.placed)place=bf::replay::skinPlace(fitted,bf::replay::skinVertex(v));
            else{ // where it was, each joint's share moved with that joint's frame (a rigid part: with its one joint)
                double sum[3]={0,0,0},total=0;
                for(size_t k=0;k<4;++k){
                    const size_t j=v.joint[k];
                    if(!(v.weight[k]>0)||j>=count)continue;
                    const auto p=bf::replay::rigidApply(fitted[j],bf::replay::rigidUnapply(rest[j],at));
                    for(int c=0;c<3;++c)sum[c]+=double(v.weight[k])*p[size_t(c)];
                    total+=v.weight[k];
                }
                if(total>0)place={float(sum[0]/total),float(sum[1]/total),float(sum[2]/total)};
            }
            batch.positions[i*3]=place[0];batch.positions[i*3+1]=place[1];batch.positions[i*3+2]=-place[2];
            if(!withNormals)continue;
            const std::array<float,3> normal{batch.normals[i*3],batch.normals[i*3+1],-batch.normals[i*3+2]};
            double turned[3]={0,0,0};
            for(size_t k=0;k<4;++k){
                const size_t j=v.joint[k];
                if(!(v.weight[k]>0)||j>=count)continue;
                const auto r=bf::replay::quatRotate(bf::replay::quatMul(fitted[j].q,bf::replay::quatConj(rest[j].q)),normal);
                for(int c=0;c<3;++c)turned[c]+=double(v.weight[k])*r[size_t(c)];
            }
            const double length=std::sqrt(turned[0]*turned[0]+turned[1]*turned[1]+turned[2]*turned[2]);
            if(!(length>1e-9))continue;
            batch.normals[i*3]=float(turned[0]/length);batch.normals[i*3+1]=float(turned[1]/length);batch.normals[i*3+2]=-float(turned[2]/length);
        }
    }
    rig.bindJoints.clear();rig.bindJoints.reserve(count);
    for(const auto& r:fitted){
        float m[16]={0};
        const auto x=bf::replay::quatRotate(r.q,{1,0,0}),y=bf::replay::quatRotate(r.q,{0,1,0}),z=bf::replay::quatRotate(r.q,{0,0,1});
        for(int c=0;c<3;++c){m[c]=x[size_t(c)];m[4+c]=y[size_t(c)];m[8+c]=z[size_t(c)];m[12+c]=r.t[size_t(c)];}
        m[15]=1;
        rig.bindJoints.push_back(bf::replay::tableJoint(m));
    }
    std::cout<<"[replay] model "<<key<<": skin binds fitted to "<<shared.size()<<" shared vertices: their bones' places "<<before.first*100
        <<" cm apart at the skeleton's rest (the most "<<before.second*100<<"), "<<after.first*100<<" (the most "<<after.second*100<<") fitted"
        <<(refused?"; "+std::to_string(refused)+" vertices whose places did not give their rest moved as before":"")<<std::endl;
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
    // The joints: the bones, the still joint, the items (on the hand). Where the vertices were placed (the skin's
    // own bind frames, 0.22.8: fitSoldierSkin) and where a clone stands until posed (the standing pose, holding
    // the main item).
    auto tableOf=[](const bf::M4& m){
        float c[16];
        for(int col=0;col<4;++col)for(int row=0;row<4;++row)c[col*4+row]=m.columns[col][row];
        return bf::replay::tableJoint(c);
    };
    const OBRJointPose identity{0,0,0,0,0,0,1,1};
    const size_t count=rig.bones+1+rig.itemSlots.size();
    rig.names.reserve(count);rig.restJoints.reserve(count);
    for(size_t j=0;j<count;++j)rig.names.push_back("j"+std::to_string(j));
    for(size_t j=0;j<rig.bones;++j)rig.restJoints.push_back(tableOf(b.standing.world.at(j)));
    rig.restJoints.push_back(identity);
    for(const int slot:rig.itemSlots){
        const auto held=rig.hand>=0?tableOf(b.standing.world.at(size_t(rig.hand))):identity;
        rig.restJoints.push_back(slot==rig.mainSlot?held:bf::replay::hiddenJoint(held));
    }
    fitSoldierSkin(out,b.bind,key);
    std::cout<<"[replay] model "<<key<<": skinned to "<<count<<" joints ("<<rig.bones<<" bones, "<<rig.itemSlots.size()<<" items"
        <<(rig.spine<0?"; no Bip01 Spine, so no aim":"")<<(rig.hand<0?"; no right hand":"")<<")"<<std::endl;
    return out;
}

// The level's light for the models (0.22.8), as the engine reads it for a StandardMesh (StandardMeshLighting::load:
// init.con and what it runs, Sky.sunLightDirectionVec and the Renderer colours), and the soldiers' own ambient
// (renderer.animatedMeshAmbientColor, which StandardMeshLighting leaves out: environment.hpp's "animated-soldier
// lighting"). The engine's viewer still draws soldiers with a fixed preview light, so this is the game's script.
OBRModelLighting levelLighting(bf::Vfs& assets){
    OBRModelLighting out{};
    bf::StandardMeshLighting light;
    bool read=false;
    try{light=bf::StandardMeshLighting::load(assets,assets.levelPrefix());read=true;}
    catch(const std::exception& e){std::cout<<"[replay] model lighting: the level's init.con could not be read ("<<e.what()<<"); the engine's defaults"<<std::endl;}
    std::optional<std::array<float,3>> soldier;
    if(read)try{
        bf::AiStartupConsole console([&](const std::string& path)->std::optional<std::string>{
            const auto file=bf::canonical(std::filesystem::path(path).lexically_normal().generic_string());
            if(assets.contains(file))return assets.text(file);
            return std::nullopt;
        },[&](const bf::AiStartupCommand& command){
            if(bf::canonical(command.name)=="renderer.animatedmeshambientcolor"&&command.args.size()==1)
                if(const auto c=bf::replay::consoleColour(command.args.front()))soldier=c;
            return bf::AiStartupCommandResult{bf::AiStartupCommandStatus::Applied,{}};
        });
        console.readProperty=[&](const std::string& name){return assets.levelScriptMode.readProperty(name);};
        console.relativePaths=true;
        console.run({bf::canonical(assets.levelPrefix())+"/init.con"});
    }catch(const std::exception&){} // the StandardMesh light stands alone
    const auto sun=bf::replay::tableSun(light.sunDirection.x,light.sunDirection.y,light.sunDirection.z);
    const simd::float3 ambient=light.globalAmbient+light.ambient;
    const std::array<float,3> soldierAmbient=soldier?*soldier:std::array<float,3>{ambient.x,ambient.y,ambient.z};
    out={sun[0],sun[1],sun[2],ambient.x,ambient.y,ambient.z,light.diffuse.x,light.diffuse.y,light.diffuse.z,
         soldierAmbient[0],soldierAmbient[1],soldierAmbient[2],read?1:0};
    std::cout<<"[replay] model lighting: sun "<<light.sunDirection.x<<"/"<<light.sunDirection.y<<"/"<<light.sunDirection.z
        <<", ambient "<<ambient.x<<"/"<<ambient.y<<"/"<<ambient.z<<", diffuse "<<light.diffuse.x<<"/"<<light.diffuse.y<<"/"<<light.diffuse.z
        <<", soldiers' ambient "<<soldierAmbient[0]<<"/"<<soldierAmbient[1]<<"/"<<soldierAmbient[2]
        <<(soldier?"":" (as the rest: the level sets none)")<<(read?"":" (defaults)")<<std::endl;
    return out;
}

// Each soldier body's shots in time order with the weapon fired (0.22.8; the recording's `f`, keyed by the firer).
void indexShots(OBRModels& models,const OBRReplay* replay){
    models.shots.clear();
    const int count=replay?openbf42ReplayShotCount(replay):0;
    for(int i=0;i<count;++i){
        OBRShotInfo shot{};
        openbf42ReplayShotAt(replay,i,&shot);
        const char* weapon=openbf42ReplayShotWeapon(replay,i);
        models.shots[shot.object].push_back({shot.t,weapon?weapon:""});
    }
    for(auto& [object,list]:models.shots)std::stable_sort(list.begin(),list.end(),[](const auto& a,const auto& b){return a.first<b.first;});
}
void preloadSoldierClips(OBRModels& models,const OBRReplay* replay); // with the posing, below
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
        std::map<std::string,int> textureIndex;size_t triangles=0,textureBytes=0,moving=0,unlitBatches=0;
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
            model.key=keys[i];
            for(size_t g=0;g<groups.size();++g){
                auto& from=groups[g];
                OBRModels::Group group;group.name=lower(from.name);group.engine=from.engine;
                bf::replay::PoseGroup pose;
                pose.parent=g==0?-1:(from.parent>=0&&size_t(from.parent)<g?from.parent:0);
                pose.kind=from.kind;pose.radius=from.radius;pose.minRevs=from.minRevs;pose.maxRevs=from.maxRevs;pose.axle=from.axle;
                if(from.kind==bf::replay::GroupKind::Wheel)
                    model.smallestWheel=model.smallestWheel>0?std::min(model.smallestWheel,from.radius):from.radius;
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
                    const auto [texture,light]=bf::replay::splitPartLight(look.texture); // 0.22.8
                    group.textures.push_back(textureFor(texture));
                    group.lights.push_back(light);
                    if(!light.lit)++unlitBatches;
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
            // 0.22.9: the radius and each Camera in its group's frame (table frame, S M S as the groups' rest places).
            if(!groups.empty()){
                model.radius=groups[0].boundingRadius;
                for(const auto& from:groups[0].cameras){
                    if(from.group<0||size_t(from.group)>=groups.size())continue;
                    const bf::M4 local=simd_mul(simd_inverse(groups[size_t(from.group)].frame),from.frame);
                    OBRModels::Model::Camera camera;camera.seat=lower(from.seat);camera.group=from.group;camera.driver=from.driver;
                    camera.x=local.columns[3].x;camera.y=local.columns[3].y;camera.z=-local.columns[3].z;
                    const auto q=bf::replay::quatFromBasis({local.columns[0].x,local.columns[0].y,local.columns[0].z},
                        {local.columns[1].x,local.columns[1].y,local.columns[1].z},{local.columns[2].x,local.columns[2].y,local.columns[2].z});
                    camera.q=bf::replay::tableQuat(q.x,q.y,q.z,q.w);
                    model.cameras.push_back(std::move(camera));
                }
            }
        }
        std::cout<<"[replay] models: "<<vehicles+soldiers<<" of "<<count<<" built (vehicles "<<vehicles<<", "<<moving<<" with moving parts; soldiers "
            <<soldiers<<"), "<<triangles<<" triangles, "<<models->textures.size()<<" textures ("<<textureBytes/1048576<<" MB), "
            <<unlitBatches<<" parts the game draws unlit"<<std::endl;
        models->lighting=levelLighting(assets); // 0.22.8
        // What posing the soldiers needs (0.22.7): the engine's animation states and two fresh state machines
        // in the soldier's default states, copied for each soldier (making one checks the whole table).
        if(const auto* states=builder.soldierStates();states&&!states->states.empty())try{
            models->states=std::make_unique<bf::AnimationStates>(*states);
            models->fullStates=builder.soldierStatesComplete();
            const int lower=models->states->find("Lb_Stand"),upper=models->states->find("Ub_StandAim");
            models->upperFallback=upper;models->standAimHub=upper;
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
        // 0.22.9: the game's own flags (replay_flags.mm), when the recording has any; else the table keeps 0.22.8's.
        try{models->flags.reset(obr::buildFlags(assets,replay,[&](std::string& folder){return builder.controlPoints(folder);},builder.soldierStates()));}
        catch(const std::exception& e){std::cout<<"[replay] flags: "<<e.what()<<"; the 0.22.8 pole and cloth"<<std::endl;}
        models->files=std::move(files);
        // 0.22.8: each soldier's shots, and every clip the recording can need, read now (this is the loading task).
        indexShots(*models,replay);
        if(models->states&&soldiers>0)try{preloadSoldierClips(*models,replay);}
        catch(const std::exception& e){std::cout<<"[replay] soldiers: their clips are read as they are needed ("<<e.what()<<")"<<std::endl;}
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
void openbf42ReplayModelsLighting(const OBRModels* models,OBRModelLighting* out){
    if(!out)return;
    if(models)*out=models->lighting;
    else *out={0,.707f,-.707f,1,1,1,1,1,1,1,1,1,0}; // StandardMeshLighting's defaults, on the table
}
void openbf42ReplayModelGroupBatchLight(const OBRModels* models,int model,int group,int batch,OBRBatchLight* light){
    if(!light)return;
    *light={1,1,1,1,1};
    const auto* g=groupAt(models,model,group);
    if(!g||batch<0||batch>=int(g->lights.size()))return;
    const auto& l=g->lights[size_t(batch)];
    *light={l.lit?1:0,l.depthWrite?1:0,l.diffuse[0],l.diffuse[1],l.diffuse[2]};
}
void openbf42ReplayFreeModels(OBRModels* models){delete models;}
OBRFlagModels* openbf42ReplayModelsFlags(OBRModels* models){return models?models->flags.get():nullptr;} // 0.22.9
void openbf42ReplayModelsReleaseGeometry(OBRModels* models){
    if(!models)return;
    for(auto& model:models->models)for(auto& group:model.groups){
        std::vector<bf::replay::StaticBatch>().swap(group.batches);std::vector<int>().swap(group.textures);
        std::vector<bf::replay::PartLight>().swap(group.lights);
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
    // 0.22.8: at most so far a frame (fast playback would otherwise alias into a wobble or a backward turn).
    const double maxTravel=m.smallestWheel>0?double(m.smallestWheel)*bf::replay::maxWheelTurn:HUGE_VAL;
    state.motion.advance(t,forward,revs,maxTravel,bf::replay::maxPropellerTurn);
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
std::string lowerCase(std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;}
// A clip's values for every frame, decoded once (BoneAnimation::value); empty when it cannot be read.
std::unique_ptr<obr::SoldierClip> decodeClip(OBRModels& models,const bf::AnimationClip& clip){
    auto out=std::make_unique<obr::SoldierClip>();
    try{
        if(!models.files)throw std::runtime_error("the level's files are gone");
        auto path=bf::canonical(clip.path); // as SoldierBodyPose::animation finds it
        if(std::filesystem::path(path).extension()!=".baf")path+=".baf";
        const auto animation=bf::decodeBoneAnimation(models.files->read(path));
        const size_t channels=animation.channels.size();
        for(const auto& channel:animation.channels)out->bones.push_back(channel.bone);
        out->values.resize(size_t(animation.frameCount)*channels*7);
        for(unsigned f=0;f<animation.frameCount;++f)for(size_t c=0;c<channels;++c)for(unsigned k=0;k<7;++k)
            out->values[(size_t(f)*channels+c)*7+k]=animation.value(c,f,k);
        out->frames=animation.frameCount;
    }catch(const std::exception& e){
        *out=obr::SoldierClip{};
        say(models,"[replay] soldiers: the clip "+clip.path+" could not be read: "+e.what());
    }
    return out;
}
// The decoded clip, or null while it is not read. 0.22.8: every clip the recording can need was read with the
// models (preloadSoldierClips); one nobody foresaw is read now, on the main thread, at most two a frame.
const obr::SoldierClip* soldierClip(OBRModels& models,const bf::AnimationClip& clip){
    if(const auto found=models.clips.find(&clip);found!=models.clips.end()&&found->second)return found->second.get();
    const auto now=std::chrono::steady_clock::now();
    if(now-models.decodeWindow>std::chrono::milliseconds(11)){models.decodeWindow=now;models.decodes=0;}
    if(models.decodes>=2)return nullptr; // a later frame; the nearest clip read shows meanwhile
    ++models.decodes;
    say(models,"[replay] soldiers: a clip nobody foresaw is read while playing ("+clip.path+")");
    auto& slot=models.clips[&clip];
    slot=decodeClip(models,clip);
    return slot.get();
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
// 0.22.8: while a clip nobody foresaw is read, the clip this machine showed last goes on at the machine's phase
// (the nearest clip read), so he never holds a pose.
void applyMachine(OBRModels& models,obr::SoldierRig& rig,obr::SoldierMotion& m,size_t which,const bf::AnimationInstance& machine){
    if(!machine.canSample(0))return;
    if(const auto* previous=machine.previousAnimationClip())
        if(const auto* clip=soldierClip(models,*previous))applyClip(rig,*clip,m.pose,machine.previousPhase,1.f-machine.blend,previous->loop);
    const auto* active=machine.activeClip();
    if(!active)return;
    if(const auto* clip=soldierClip(models,*active)){
        applyClip(rig,*clip,m.pose,machine.phase,machine.blend,active->loop);
        m.shown[which]=clip;
    }else if(m.shown[which])applyClip(rig,*m.shown[which],m.pose,machine.phase,1.f,true);
}
// The install's state for one of the recording's numbers: by the recording's own table when it has one, else
// the number itself when the install's states are the whole authored set (the game numbers them the same).
// 0.22.8: a named state this install lacks (another install's weapons) is the same action with the item in hand
// (bf::replay::retargetState); without the table a number that names another machine's state (another install's
// numbering) is refused, so he moves by his speed instead.
int recordedState(OBRModels& models,const OBRReplay* replay,int number,bool lowerMachine,const std::string& item){
    if(models.stateMapFor!=replay){
        models.stateMapFor=replay;models.stateMap.clear();models.retargets.clear();models.recordedNames.clear();
        const int count=std::max(0,openbf42ReplayAnimationStateCount(replay));
        models.stateMapByName=count>0;
        if(count>0){
            models.recordedNames.resize(static_cast<size_t>(count));
            std::vector<std::string> ours;
            for(int i=0;i<count;++i){const char* name=openbf42ReplayAnimationStateName(replay,i);models.recordedNames[size_t(i)]=name?name:"";}
            ours.reserve(models.states->states.size());
            for(const auto& s:models.states->states)ours.push_back(s.name);
            models.stateMap=bf::replay::mapStateNames(models.recordedNames,ours);
            size_t named=0,found=0;
            for(size_t i=0;i<models.recordedNames.size();++i)if(!models.recordedNames[i].empty()){++named;if(models.stateMap[i]>=0)++found;}
            std::cout<<"[replay] soldiers: the recording names "<<named<<" animation states, "<<found<<" of them among this install's "
                <<models.states->states.size()<<std::endl;
        }else std::cout<<"[replay] soldiers: the recording has no animation state table; its state numbers are "
            <<(models.fullStates?"read as this install's own where they fit":"unreadable, so they walk by speed")<<std::endl;
    }
    if(number<0)return -1;
    if(models.stateMapByName){
        if(size_t(number)>=models.stateMap.size())return -1;
        if(const int state=models.stateMap[size_t(number)];state>=0)return state;
        const auto key=std::make_pair(number,item);
        if(const auto known=models.retargets.find(key);known!=models.retargets.end())return known->second;
        const auto& name=models.recordedNames[size_t(number)];
        const auto& states=*models.states;
        const auto target=name.empty()?std::string():bf::replay::retargetState(name,item,[&states](const std::string& n){return states.find(n)>=0;});
        const int state=target.empty()?-1:states.find(target);
        if(models.retargets.size()<4096)models.retargets.emplace(key,state);
        if(!name.empty())say(models,"[replay] soldiers: the recording's "+name+" is not in this install: "+(state>=0?"shown as "+target:"not shown"));
        return state;
    }
    if(!models.fullStates||size_t(number)>=models.states->states.size())return -1;
    return bf::replay::stateFitsMachine(models.states->states[size_t(number)].name,lowerMachine)?number:-1;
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
// An item's state for an action (0.22.8): <action><item>, with a clip, else -1.
int itemState(const bf::AnimationStates& states,const char* action,const std::string& item){
    if(item.empty())return -1;
    const int id=states.find(std::string(action)+item);
    return id>=0&&!states.states[size_t(id)].clips.empty()?id:-1;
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
// A soldier's speed along his heading and to his right (BF's object z and x) at t, m/s: 0.22.8 over half a
// second around t (the recording is there to read ahead), as one sample's jitter flickered the gait between run,
// walk and stand and the gait filter then kept the first.
bool soldierMotion(const OBRReplay* replay,uint32_t object,double t,float& forward,float& right){
    OBRPose p{},a{},b{};
    if(!replay||!openbf42ReplayObjectPose(replay,object,t,&p))return false;
    float vx=0,vy=0,vz=0;
    constexpr double half=.25;
    if(openbf42ReplayObjectPose(replay,object,t-half,&a)&&openbf42ReplayObjectPose(replay,object,t+half,&b)){
        vx=float((b.x-a.x)/(2*half));vy=float((b.y-a.y)/(2*half));vz=float((b.z-a.z)/(2*half));
    }else if(!openbf42ReplayObjectVelocity(replay,object,t,&vx,&vy,&vz))return false;
    const float fx=2*(p.qx*p.qz+p.qw*p.qy),fy=2*(p.qy*p.qz-p.qw*p.qx),fz=1-2*(p.qx*p.qx+p.qy*p.qy);
    const float rx=1-2*(p.qy*p.qy+p.qz*p.qz),ry=2*(p.qx*p.qy+p.qw*p.qz),rz=2*(p.qx*p.qz-p.qw*p.qy);
    forward=vx*fx+vy*fy+vz*fz;right=vx*rx+vy*ry+vz*rz;
    return std::isfinite(forward)&&std::isfinite(right);
}
// The item in hand's name (0.22.8): the recorded slot's when the kit has it; else the item the last shot fired,
// as the kit names it, or by the shot's own name when the kit is not this install's.
std::string heldItem(const obr::SoldierRig& rig,const obr::SoldierMotion& m,bool recorded,int recordedItem,int& held){
    held=recorded?bf::replay::heldSlot(recordedItem,rig.itemSlots,rig.mainSlot):rig.mainSlot;
    if((!recorded||std::find(rig.itemSlots.begin(),rig.itemSlots.end(),recordedItem)==rig.itemSlots.end())&&!m.fired.empty()){
        if(m.firedSlot>=0)held=m.firedSlot;
        else if(rig.itemNames.empty())return m.fired;
    }
    const auto named=rig.itemNames.find(held);
    return named!=rig.itemNames.end()?named->second:m.fired;
}
// The kit slot of an item by its name, case aside (-1 none).
int slotNamed(const obr::SoldierRig& rig,const std::string& item){
    const auto wanted=lowerCase(item);
    for(const auto& [slot,name]:rig.itemNames)if(lowerCase(name)==wanted)return slot;
    return -1;
}
// One soldier's joints at t (openbf42ReplaySoldierPose); false when he can only stand.
bool poseSoldier(OBRModels& models,obr::SoldierRig& rig,const OBRReplay* replay,int model,uint32_t object,double t,OBRJointPose* out,int count){
    if(!models.states||!models.lowerStart||!models.upperStart){say(models,"[replay] soldiers stand: there are no animation states");return false;}
    const auto& states=*models.states;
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
    const double since=m.t;
    m.started=true;m.t=t;
    auto& stream=m.random;
    const bf::AnimationRandom random=[&stream]()->uint32_t{return stream.next();};
    // 0.22.8: the shots since the last frame (the recording's `f`); on a seek, the last one before t names the item.
    bool shot=false;std::string shotWeapon;
    if(const auto list=models.shots.find(object);list!=models.shots.end()){
        const auto& shots=list->second;
        const auto upTo=std::upper_bound(shots.begin(),shots.end(),t,[](double v,const std::pair<double,std::string>& s){return v<s.first;});
        if(seek){
            m.fired.clear();m.firingUntil=-1;
            if(upTo!=shots.begin()&&t-std::prev(upTo)->first<30)m.fired=std::prev(upTo)->second;
            m.firedSlot=m.fired.empty()?-1:slotNamed(rig,m.fired);
        }else{
            const auto from=std::upper_bound(shots.begin(),shots.end(),since,[](double v,const std::pair<double,std::string>& s){return v<s.first;});
            for(auto it=from;it!=upTo;++it){shot=true;if(!it->second.empty())shotWeapon=it->second;}
            if(!shotWeapon.empty()&&shotWeapon!=m.fired){m.fired=shotWeapon;m.firedSlot=slotNamed(rig,m.fired);}
        }
    }
    int held=rig.mainSlot;
    const std::string item=heldItem(rig,m,recorded,st.item,held);
    int lower=-1,upper=-1;
    if(recorded){lower=recordedState(models,replay,st.lower,true,item);upper=recordedState(models,replay,st.upper,false,item);}
    const bool driven=lower>=0||upper>=0;
    bf::SoldierLook look{0,0};uint16_t bits=0;
    if(driven){look.pitch=st.pitch;look.yaw=st.twist;bits=uint16_t(st.bits);}
    if(driven)upper=playableUpper(models,upper,item);
    // The engine's default torso state is the Ub_StandAim hub: a one-shot (fire, reload, raise) that ends in
    // _POSE_ goes back to it and on to the item's own (0.22.7 went to the first weapon's stand, whatever was held).
    const int upperPose=playableUpper(models,models.standAimHub,item);
    if(upperPose>=0)m.upper->defaultState=upperPose;
    bool upperSet=false; // the recording (or the gait) set the torso this frame
    if(driven){
        // The recording's states, as the engine takes a soldier's states from the network: each set when it
        // changes, the state machine running on between (clips, fades, completion and item transitions).
        if(seek||!m.recorded){
            m.lower.emplace(*models.lowerStart);m.upper.emplace(*models.upperStart);
            if(upperPose>=0)m.upper->defaultState=upperPose;
            settle(*m.lower,lower,t-st.lowerSince,random,item);
            m.upper->synchronizedPhase=m.lower->phase;
            settle(*m.upper,upper,t-st.upperSince,random,item);
            m.twist=bf::soldierMovementTwistTarget(bits);
            upperSet=true;
        }else{
            if(lower>=0&&lower!=m.recordedLower)m.lower->setCurrent(lower);
            if(upper>=0&&upper!=m.recordedUpper){m.upper->setCurrent(upper);upperSet=true;}
        }
        m.recordedLower=lower;m.recordedUpper=upper;m.gaitShown=-1;
    }else{
        // No states: stand, walk or run by his speed along his heading and to his right (BF's object z and x).
        float forward=0,right=0;
        if(!soldierMotion(replay,object,t,forward,right))forward=right=0;
        if(seek)m.gait=bf::replay::GaitFilter{};
        const int gait=std::clamp(m.gait.update(int(bf::replay::gaitFor(forward,right)),t,.15),0,8);
        auto& lowerState=rig.gaitLower[size_t(gait)];
        if(lowerState==-2)lowerState=gaitState(states,bf::replay::gaitLowerStates(bf::replay::Gait(gait)),item);
        // The torso's gait state for the item in hand (0.22.8: by item, as a shot can put another one there),
        // looked up once each (a state is found by its name through the whole table).
        auto& known=models.gaitUppers[{gait,item}];
        if(known==0)known=gaitState(states,bf::replay::gaitUpperStates(bf::replay::Gait(gait)),item)+2; // 0: not asked yet
        const int upperShown=playableUpper(models,known-2,item);
        if(seek||m.recorded){
            m.lower.emplace(*models.lowerStart);m.upper.emplace(*models.upperStart);
            if(upperPose>=0)m.upper->defaultState=upperPose;
            const double offset=double(((object*2654435761u)>>16)&1023)/1024.0; // a step of his own: a squad is not in step
            settle(*m.lower,lowerState,offset,random,item);
            m.upper->synchronizedPhase=m.lower->phase;
            settle(*m.upper,upperShown,offset,random,item);
            m.twist=0;upperSet=true;
        }else if(gait!=m.gaitShown){
            if(lowerState>=0)m.lower->setCurrent(lowerState);
            if(upperShown>=0){m.upper->setCurrent(upperShown);upperSet=true;}
        }
        m.gaitShown=gait;m.recordedLower=m.recordedUpper=-1;
    }
    m.recorded=driven;
    // 0.22.8: what the hands do, as the engine's input would start it, where the recording's states miss it (most
    // fire states fall between its samples; a client recording at 10 Hz, or one without states, has none):
    // a shot fires (Ub_Fire<item> or lying Ub_LieFire<item>: a grenade's is its throw) until the burst's last
    // shot is past, and a new item in hand is raised (Ub_StandRaiseWeapon<item>, crouched or lying).
    const uint32_t flags=m.lower->flags();
    const bool lying=(flags&64)!=0,crouching=(flags&32)!=0;
    const auto currentName=[&]()->std::string{return m.upper->current>=0?states.states[size_t(m.upper->current)].name:std::string();};
    if(shot&&!seek){
        const std::string& weapon=shotWeapon.empty()?item:shotWeapon;
        if(!bf::replay::firingState(currentName())){
            int fire=itemState(states,lying?"Ub_LieFire":"Ub_Fire",weapon);
            if(fire<0)fire=itemState(states,lying?"Ub_LieFire":"Ub_Fire",item);
            if(fire>=0){
                m.upper->setCurrent(fire);
                const auto& clips=states.states[size_t(fire)].clips;
                const float speed=clips.empty()?1.f:std::fabs(clips.front().speed);
                m.firingUntil=t+std::max(.35,speed>1e-3f?1.0/double(speed):.35);
            }
        }else if(m.firingUntil>=0)m.firingUntil=std::max(m.firingUntil,t+.35);
    }else if(!seek&&!upperSet&&m.heldShown>=0&&held!=m.heldShown){
        const int raise=itemState(states,lying?"Ub_LieRaiseWeapon":crouching?"Ub_CrouchRaiseWeapon":"Ub_StandRaiseWeapon",item);
        if(raise>=0)m.upper->setCurrent(raise);
    }
    m.heldShown=held;
    if(m.firingUntil>=0&&t>m.firingUntil){m.firingUntil=-1;m.recordedUpper=-1;m.gaitShown=-1;} // the recorded torso again next frame
    // The engine's third-person soldier, in its order (RemoteActorWorld143::updateThirdPersonSoldier): the two
    // clocks, the legs' then the torso's clips, the movement twist, the aim on the spine, the skeleton. The clocks
    // as advanceSoldierBodyClocks(.., firstPerson false, visualPhase false, ..) runs them, less its face and
    // weapon commands (the table draws neither; they look a state up by name, every frame).
    if(m.lower->current>=0)m.lower->update(dt,0,random,item);
    if(m.upper->current>=0){m.upper->synchronizedPhase=m.lower->phase;m.upper->update(dt,0,random,item);}
    applyMachine(models,rig,m,0,*m.lower);
    applyMachine(models,rig,m,1,*m.upper);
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

// The states a machine can reach from `wanted` on its own (update: done, random and item transitions with each
// of `items`), added to it. A done of _POSE_ goes to the machine's default: `pose`.
void closeStates(const bf::AnimationStates& states,std::set<int>& wanted,const std::set<std::string>& items,int pose){
    std::vector<int> todo(wanted.begin(),wanted.end());
    auto add=[&](int s){if(s>=0&&size_t(s)<states.states.size()&&wanted.insert(s).second)todo.push_back(s);};
    while(!todo.empty()){
        const auto& s=states.states[size_t(todo.back())];todo.pop_back();
        if(s.doneState>=0)add(s.doneState==65535?pose:s.doneState);
        for(const int r:s.randomStates)add(r);
        if(s.itemTransition)for(const auto& item:items)add(states.find(s.name+item));
    }
}
// What a state shows, for the log: its name, where its item takes it, and its third-person clip's file.
std::string describeState(const bf::AnimationStates& states,int state,const std::string& item){
    if(state<0||size_t(state)>=states.states.size())return "none";
    const auto* s=&states.states[size_t(state)];
    std::string out=s->name;
    if(s->clips.empty()&&s->itemTransition){
        const int to=item.empty()?-1:states.find(s->name+item);
        if(to<0)return out+" (a hub; no state for "+(item.empty()?std::string("no item"):item)+")";
        s=&states.states[size_t(to)];out+=" > "+s->name;
    }
    if(s->clips.empty()||!s->clips.front().present)return out+" (no third-person clip)";
    const auto& path=s->clips.front().path;
    const auto slash=path.find_last_of("/\\");
    return out+" = "+(slash==std::string::npos?path:path.substr(slash+1));
}

// Every clip the recording can need (0.22.8), read while the models are built (openbf42ReplayLoadModels runs on
// the loading task), so no soldier holds his pose while one is read: the states each soldier body takes (its
// records walked one by one, the bodies found from the markers once a second), the states those lead to on their
// own (done, random and item transitions, with every item of the soldier's kit and every weapon his shots name),
// each gait's states and each item's firing and raising states. Their third-person clips, once each.
void preloadSoldierClips(OBRModels& models,const OBRReplay* replay){
    const auto started=std::chrono::steady_clock::now();
    const auto& states=*models.states;
    struct Need {std::set<int> states;std::set<std::string> items;std::map<std::pair<int,int>,size_t> uses;std::string item;};
    std::map<int,Need> needs; // per soldier model
    for(size_t i=0;i<models.models.size();++i){
        const auto& rig=models.models[i].rig;
        if(!rig)continue;
        auto& need=needs[int(i)];
        for(const auto& [slot,name]:rig->itemNames)need.items.insert(name);
        const auto main=rig->itemNames.find(rig->mainSlot);
        need.item=main!=rig->itemNames.end()?main->second:std::string();
    }
    // The bodies the markers show, and when (each id with each model it shows, once a second).
    std::map<std::pair<uint32_t,int>,std::pair<double,double>> bodies;
    double duration=replay?openbf42ReplayDuration(replay):0;
    if(!std::isfinite(duration)||duration<0)duration=0; // one bad line's time must not make the walk endless
    // At most 20000 looks, and two seconds for the whole walk: a clip it misses is read while playing, as before.
    const double scanStep=std::max(1.0,duration/20000);
    const auto late=[&]{return std::chrono::steady_clock::now()-started>std::chrono::seconds(2);};
    std::vector<OBRMarker> markers(1024);
    for(double t=0;replay&&t<=duration+.5&&!late();t+=scanStep){
        const int n=std::clamp(openbf42ReplayMarkers(replay,t,markers.data(),int(markers.size())),0,int(markers.size()));
        for(int i=0;i<n;++i){
            const auto& mk=markers[size_t(i)];
            if(!needs.count(mk.model))continue;
            auto [at,fresh]=bodies.emplace(std::make_pair(mk.object,int(mk.model)),std::make_pair(t,t));
            if(!fresh)at->second.second=t;
        }
    }
    // Each body's records, one by one: the next is the first moment its record no longer stands.
    size_t records=0;
    for(const auto& [body,when]:bodies){
        const uint32_t id=body.first;auto& need=needs[body.second];
        const auto& rig=*models.models[size_t(body.second)].rig;
        if(const auto shots=models.shots.find(id);shots!=models.shots.end())
            for(const auto& s:shots->second)if(!s.second.empty())need.items.insert(s.second);
        if(late())break;
        const double end=std::min(duration,when.second+scanStep);
        double t=when.first;
        OBRSoldierState s{},h{};
        while(t<=end&&!openbf42ReplaySoldierStateAt(replay,id,t,&s))t+=.5; // his first record may come later
        for(int guard=0;t<=end&&guard<200000&&!late()&&openbf42ReplaySoldierStateAt(replay,id,t,&s);++guard){
            ++records;
            const int held=bf::replay::heldSlot(s.item,rig.itemSlots,rig.mainSlot);
            const auto named=rig.itemNames.find(held);
            const std::string item=named!=rig.itemNames.end()?named->second:std::string();
            const int lower=recordedState(models,replay,s.lower,true,item),upper=recordedState(models,replay,s.upper,false,item);
            if(lower>=0)need.states.insert(lower);
            if(upper>=0)need.states.insert(upper);
            ++need.uses[{0,s.lower}];++need.uses[{1,s.upper}];
            const auto same=[&](double at){return openbf42ReplaySoldierStateAt(replay,id,at,&h)&&h.t==s.t;};
            // Forward in doubling steps from a sample (1/30 s), then halving: a few looks a record, not twenty.
            double lo=t,step=1.0/30,hi=std::min(end,t+step);
            while(hi<end&&same(hi)){lo=hi;step*=2;hi=std::min(end,t+step);}
            if(same(hi))break; // this record stands to the end
            for(int k=0;k<40&&hi-lo>1e-3;++k){const double mid=(lo+hi)/2;(same(mid)?lo:hi)=mid;} // records are a sample apart
            t=hi;
        }
    }
    // Each model's whole set, closed under the machines' own transitions; then every clip of it, once.
    const int lowerPose=std::max(0,states.find("Lb_Stand"));
    size_t clips=0,bytes=0,failed=0;std::set<int> all;
    for(auto& [model,need]:needs){
        need.states.insert(lowerPose);
        if(models.standAimHub>=0)need.states.insert(models.standAimHub);
        if(models.upperFallback>=0)need.states.insert(models.upperFallback);
        std::set<std::string> items=need.items;items.insert(std::string());
        for(const auto& item:items){
            for(int g=0;g<9;++g){
                need.states.insert(gaitState(states,bf::replay::gaitLowerStates(bf::replay::Gait(g)),item));
                need.states.insert(gaitState(states,bf::replay::gaitUpperStates(bf::replay::Gait(g)),item));
            }
            for(const char* action:{"Ub_Fire","Ub_LieFire","Ub_StandRaiseWeapon","Ub_CrouchRaiseWeapon","Ub_LieRaiseWeapon"})
                need.states.insert(itemState(states,action,item));
        }
        need.states.erase(-1);
        const int upperPose=std::max(0,models.standAimHub>=0?models.standAimHub:models.upperFallback);
        std::set<int> lowerSet,upperSet;
        for(const int s:need.states)(bf::replay::stateFitsMachine(states.states[size_t(s)].name,true)?lowerSet:upperSet).insert(s);
        closeStates(states,lowerSet,need.items,lowerPose);
        closeStates(states,upperSet,need.items,upperPose);
        all.insert(lowerSet.begin(),lowerSet.end());all.insert(upperSet.begin(),upperSet.end());
        // The log: what each state this model's soldiers take most shows.
        std::vector<std::pair<size_t,std::pair<int,int>>> most;
        for(const auto& [use,n]:need.uses)most.push_back({n,use});
        std::sort(most.begin(),most.end(),[](const auto& a,const auto& b){return a.first>b.first;});
        std::string line[2];size_t shown[2]={0,0},missing[2]={0,0};
        for(const auto& [n,use]:most){
            const int machine=use.first,number=use.second;
            const int state=recordedState(models,replay,number,machine==0,need.item);
            if(state<0){++missing[size_t(machine)];continue;}
            if(shown[size_t(machine)]>=12)continue;
            ++shown[size_t(machine)];
            line[size_t(machine)]+=(line[size_t(machine)].empty()?"":"; ")+describeState(states,state,need.item)+" ("+std::to_string(n)+")";
        }
        const auto& key=models.models[size_t(model)].key;
        if(most.empty())std::cout<<"[replay] soldier model "<<key<<": no states recorded; he stands, walks and runs by his speed"<<std::endl;
        else{
            std::cout<<"[replay] soldier model "<<key<<" (item "<<(need.item.empty()?"none":need.item)<<"): legs "<<line[0]
                <<(missing[0]?"; "+std::to_string(missing[0])+" recorded states not shown":"")<<std::endl;
            std::cout<<"[replay] soldier model "<<key<<": torso "<<line[1]
                <<(missing[1]?"; "+std::to_string(missing[1])+" recorded states not shown":"")<<std::endl;
        }
    }
    for(const int s:all){
        const auto& state=states.states[size_t(s)];
        if(state.clips.empty()||!state.clips.front().present)continue;
        auto& slot=models.clips[&state.clips.front()];
        if(slot)continue;
        slot=decodeClip(models,state.clips.front());
        if(slot->frames){++clips;bytes+=slot->values.size()*sizeof(float);}else ++failed;
    }
    const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
    std::cout<<"[replay] soldiers: "<<clips<<" clips read for "<<all.size()<<" states the recording can need ("<<bodies.size()<<" bodies, "
        <<records<<" state records), "<<double(bytes)/1048576.0<<" MB, in "<<seconds<<" s"<<(failed?", "+std::to_string(failed)+" could not be read":"")<<std::endl;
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

// The camera window (0.22.9): a vehicle's radius and Camera nodes, a soldier's held weapon's zoom.
float openbf42ReplayModelRadius(const OBRModels* models,int model){
    const auto* m=modelAt(models,model);
    return m?m->radius:0.f;
}
int openbf42ReplayModelCameraCount(const OBRModels* models,int model){
    const auto* m=modelAt(models,model);
    return m?int(m->cameras.size()):0;
}
void openbf42ReplayModelCamera(const OBRModels* models,int model,int camera,OBRModelCamera* out){
    if(!out)return;
    *out={0,0,0,0,0,0,0,0,1};
    const auto* m=modelAt(models,model);
    if(!m||camera<0||camera>=int(m->cameras.size()))return;
    const auto& c=m->cameras[size_t(camera)];
    *out={c.group,c.driver?1:0,c.x,c.y,c.z,c.q.x,c.q.y,c.q.z,c.q.w};
}
const char* openbf42ReplayModelCameraSeat(const OBRModels* models,int model,int camera){
    const auto* m=modelAt(models,model);
    return m&&camera>=0&&camera<int(m->cameras.size())?m->cameras[size_t(camera)].seat.c_str():"";
}
float openbf42ReplayModelZoomFov(const OBRModels* models,int model,int32_t item){
    const auto* m=modelAt(models,model);
    if(!m||!m->rig)return -1;
    const auto& rig=*m->rig;
    const int slot=bf::replay::heldSlot(item,rig.itemSlots,rig.mainSlot);
    const auto found=rig.itemZoomFov.find(slot);
    return found!=rig.itemZoomFov.end()&&std::isfinite(found->second)&&found->second>0?found->second:-1.f;
}
// Replay Table 0.22.9: the soldiers' skinning above, shared with the first-person arms (replay_viewmodel.mm), as is.
namespace obr {
void sharedAddMesh(SharedBatches& batches,const bf::Mesh& mesh,const bf::M4& world,bf::V3 scale){addMesh(batches,mesh,world,scale);}
void sharedAddSkinnedMesh(SharedBatches& batches,SharedJoints& joints,const bf::Mesh& loaded,const bf::TrackSkin& skin,
                          const bf::SkeletalPose& bind,bf::V3 scale,int still){
    const bf::SkinnedMesh skinned(loaded,skin,bind); // skinned at rest, as buildBody's body parts
    const std::function<int(const std::string&)> jointOf=[&](const std::string& n){return bind.find(n);};
    const auto frameOf=[](const std::string&)->bf::M4{return matrix_identity_float4x4;};
    addPosedMesh(batches,joints,skinned.mesh,loaded,scale,skinJoints(loaded,skin,jointOf,frameOf,still));
}
std::vector<OBRJointPose> sharedFitSkin(SharedBatches& batches,SharedJoints& joints,const bf::SkeletalPose& bind,const std::string& key){
    SkinnedSoldier out;out.batches=std::move(batches);out.joints=std::move(joints);
    out.rig=std::make_shared<SoldierRig>();
    out.rig->bones=bind.bones.size();out.rig->still=int(out.rig->bones); // no items: bones, then the still joint
    fitSoldierSkin(out,bind,key);
    batches=std::move(out.batches);joints=std::move(out.joints);
    return out.rig->bindJoints;
}
}
