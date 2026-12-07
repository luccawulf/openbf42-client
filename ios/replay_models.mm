// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.6): the soldiers' and vehicles' own models, built on the headset from the game files.
// See replay_models.h and docs/superpowers/specs/2026-12-07-replay-table-models-build-design.md.
// Vehicles come from the level's spawn templates at rest (highest detail only); soldiers are posed
// standing with the game's own clips and skinned on the CPU, with their kit's worn parts and main weapon.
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

struct OBRModels {
    struct Model {
        std::vector<bf::replay::StaticBatch> batches;
        std::vector<int> textures; // per batch: index into textures, -1 untextured
    };
    std::vector<Model> models;       // one per model key, in the recording's order
    std::vector<bf::Image> textures; // shared by every model
    std::vector<bf::Bytes> masks;    // per texture; empty when opaque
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

// The template among a level's vehicles: its spawn templates (both teams' alternatives of every spawner),
// then objects placed directly and weapon-made vehicles.
const bf::VehicleModel* findVehicle(const bf::VehicleModels& all,const std::string& name){
    if(const auto found=all.spawnTemplates.find(name);found!=all.spawnTemplates.end())return &found->second;
    for(const auto& model:all.vehicles)if(model.name==name)return &model;
    if(const auto found=all.weaponTargets.find(name);found!=all.weaponTargets.end())return &found->second;
    return nullptr;
}
// A vehicle at rest with its root at the origin, as viewer.mm draws a parked one: the highest level of
// detail, no destroyed, distance or cockpit alternatives, moving parts where they were built.
Batches vehicleBatches(const bf::VehicleModels& all,const bf::VehicleModel& declared){
    // Numbered alternatives (markings, kit on the hull) are picked when the game builds one: take the first.
    unsigned ordinal=0;
    bf::VehicleModel model=declared;
    try{model=bf::materializeVehicleVariants(declared,ordinal);}
    catch(const std::exception& e){std::cout<<"[replay] vehicle "<<declared.name<<": alternatives left as declared: "<<e.what()<<std::endl;}
    const bf::VehicleModelIndex index(model);
    Batches batches;
    auto place=[&](const std::string& mesh,const bf::M4& world,bf::V3 scale){
        if(mesh.empty())return;
        const auto found=all.meshes.find(mesh);
        if(found!=all.meshes.end())addMesh(batches,found->second,world,scale);
    };
    // node.model is relative to the root; the object stands at the origin (vehicle.world = identity).
    for(size_t ni=0;ni<model.nodes.size();++ni){
        const auto& node=model.nodes[ni];
        if(node.mesh.empty()||!node.initiallyVisible())continue;
        // Engine and distance selectors are drawn from their own levels below (viewer.mm does the same).
        bool hidden=false;
        for(const auto& visual:model.engineRender)if(index.contains(visual.lodNode,ni))hidden=true;
        for(const auto& visual:model.distanceRender)if(index.contains(visual.lodNode,ni))hidden=true;
        if(!hidden)place(node.mesh,node.model,node.meshScale);
    }
    for(const auto& visual:model.distanceRender){
        if(visual.levels.empty()||visual.lodNode>=model.nodes.size())continue;
        const auto& node=visual.levels.front(); // the nearest: the most detail
        if(node.initiallyVisible())place(node.mesh,bf::originalMatrixMultiply(node.relative,model.nodes[visual.lodNode].model),node.meshScale);
    }
    for(const auto& engine:model.engineRender){
        if(engine.levels.empty()||engine.lodNode>=model.nodes.size())continue;
        const auto& root=model.nodes[engine.lodNode].model;
        std::vector<bf::M4> poses; // level nodes are parent-first, their parents index this level
        for(const auto& node:engine.levels.front()){ // the engine at rest
            poses.push_back(bf::originalMatrixMultiply(node.relative,node.parent<0?root:poses.at(size_t(node.parent))));
            if(node.initiallyVisible())place(node.mesh,poses.back(),node.meshScale);
        }
    }
    return batches;
}

struct SoldierBody {bf::SkeletalPose pose;Batches batches;};

// Builds the models, sharing what several keys need: the level's vehicles (per mode, read once), each
// soldier body (posed once, then dressed in each kit), each kit's worn parts and each weapon.
class ModelBuilder {
    bf::Vfs& assets;
    struct VehicleSource {std::string mode;bool tried=false;std::unique_ptr<bf::VehicleModels> models;};
    std::vector<VehicleSource> vehicleSources;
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
public:
    ModelBuilder(bf::Vfs& files,const std::string& mode,std::vector<std::string> kitList):assets(files),kitNames(std::move(kitList)){
        vehicleSources.push_back({mode,false,nullptr});
        if(mode!="conquest")vehicleSources.push_back({"conquest",false,nullptr});
    }
    Batches vehicle(const std::string& name);
    Batches soldier(const std::string& name,const std::string& kit,const std::string& key);
};

Batches ModelBuilder::vehicle(const std::string& name){
    std::string looked;
    for(auto& source:vehicleSources){
        if(!source.tried){
            source.tried=true;
            try{source.models=std::make_unique<bf::VehicleModels>(bf::VehicleModels::load(assets,assets.levelPrefix(),source.mode,bf::ConquestCatalog{},true));}
            catch(const std::exception& e){std::cout<<"[replay] the "<<source.mode<<" vehicles could not be read: "<<e.what()<<std::endl;}
        }
        looked+=(looked.empty()?"":", ")+source.mode+(source.models?"":" (unreadable)");
        if(!source.models)continue;
        if(const auto* model=findVehicle(*source.models,name))return vehicleBatches(*source.models,*model);
    }
    throw std::runtime_error("not among the level's vehicles ("+looked+")");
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
        for(int i=0;i<count;++i){
            keys.emplace_back(openbf42ReplayModelKey(replay,i));parsed.push_back(bf::replay::parseModelKey(keys.back()));
            const auto& kit=parsed.back().kit;
            if(!kit.empty()&&std::find(kitNames.begin(),kitNames.end(),kit)==kitNames.end())kitNames.push_back(kit);
        }
        ModelBuilder builder(assets,modeFolder(modeDirectory),kitNames);
        std::vector<Batches> built(static_cast<size_t>(count));
        size_t vehicles=0,soldiers=0;
        // One key at a time: a model that cannot be built never stops the others.
        for(size_t i=0;i<size_t(count);++i){
            const auto& key=parsed[i];
            try{
                if(key.name.empty())throw std::runtime_error(key.kind==bf::replay::ModelKey::Kind::Unknown?"not a vehicle or soldier key":"names no template");
                built[i]=key.kind==bf::replay::ModelKey::Kind::Vehicle?builder.vehicle(key.name):builder.soldier(key.name,key.kit,keys[i]);
                if(built[i].empty())throw std::runtime_error("no geometry");
                ++(key.kind==bf::replay::ModelKey::Kind::Vehicle?vehicles:soldiers);
            }catch(const std::exception& e){built[i].clear();std::cout<<"[replay] model "<<keys[i]<<": "<<e.what()<<std::endl;}
            catch(...){built[i].clear();std::cout<<"[replay] model "<<keys[i]<<": failed"<<std::endl;}
        }

        // The batches and their textures, decoded once however many models share them.
        auto models=std::make_unique<OBRModels>();
        models->models.resize(size_t(count));
        std::map<std::string,int> textureIndex;size_t triangles=0,textureBytes=0;
        for(size_t i=0;i<built.size();++i)for(auto& [look,batch]:built[i]){
            if(batch.indices.empty())continue;
            int index=-1;
            if(!look.texture.empty()){
                const auto known=textureIndex.find(look.texture);
                if(known!=textureIndex.end())index=known->second;
                else{
                    try{
                        auto image=decodeTexture(assets,look.texture,512);
                        if(image.width&&image.height&&image.rgba.size()==size_t(image.width)*image.height*4){
                            models->masks.push_back(bf::replay::alphaMask(image.rgba));
                            textureBytes+=image.rgba.size()+models->masks.back().size();
                            models->textures.push_back(std::move(image));index=int(models->textures.size())-1;
                        }
                    }catch(const std::exception& e){std::cout<<"[replay] texture "<<look.texture<<": "<<e.what()<<std::endl;}
                    textureIndex.emplace(look.texture,index);
                }
            }
            triangles+=batch.indices.size()/3;
            models->models[i].textures.push_back(index);
            models->models[i].batches.push_back(std::move(batch));
        }
        std::cout<<"[replay] models: "<<vehicles+soldiers<<" of "<<count<<" built (vehicles "<<vehicles<<", soldiers "<<soldiers<<"), "
            <<triangles<<" triangles, "<<models->textures.size()<<" textures ("<<textureBytes/1048576<<" MB)"<<std::endl;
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
static const bf::replay::StaticBatch* batchAt(const OBRModels* models,int model,int batch){
    const auto* m=modelAt(models,model);
    return m&&batch>=0&&batch<int(m->batches.size())?&m->batches[size_t(batch)]:nullptr;
}
int openbf42ReplayModelsCount(const OBRModels* models){return models?int(models->models.size()):0;}
int openbf42ReplayModelBatchCount(const OBRModels* models,int model){const auto* m=modelAt(models,model);return m?int(m->batches.size()):0;}
void openbf42ReplayModelBatchInfo(const OBRModels* models,int model,int batch,OBRBatchInfo* info){
    const auto* b=batchAt(models,model,batch);
    if(!b||!info)return;
    *info={uint32_t(b->positions.size()/3),uint32_t(b->indices.size()),models->models[size_t(model)].textures[size_t(batch)],
        b->key.alphaTest?1:0,b->key.twoSided?1:0,b->key.transparent?1:0,b->key.alphaRef};
}
const float* openbf42ReplayModelBatchPositions(const OBRModels* models,int model,int batch){const auto* b=batchAt(models,model,batch);return b?b->positions.data():nullptr;}
const float* openbf42ReplayModelBatchNormals(const OBRModels* models,int model,int batch){const auto* b=batchAt(models,model,batch);return b?b->normals.data():nullptr;}
const float* openbf42ReplayModelBatchUVs(const OBRModels* models,int model,int batch){const auto* b=batchAt(models,model,batch);return b?b->uvs.data():nullptr;}
const uint32_t* openbf42ReplayModelBatchIndices(const OBRModels* models,int model,int batch){const auto* b=batchAt(models,model,batch);return b?b->indices.data():nullptr;}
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
