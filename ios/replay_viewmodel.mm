// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.9): the followed player's weapon in first person. See replay_viewmodel.h, src/replay_viewmodel.hpp
// and docs/superpowers/specs/2026-12-08-replay-table-0229-design.md, part 4.
//
// Built while the map loads, from the level's own files (a mount of its own, so nothing is shared with the models'
// posing on the main thread): for each soldier template the recording names, his first-person arms (the parts the game
// draws in first person, setIsFirstPersonPart 1, skinned to his skeleton as the third-person soldiers are, their skin's
// bind frames fitted the same way); for each kit item, the weapon at its highest detail, each part on a joint of its
// own so the weapon's own skeleton (its bolt, magazine, trigger) moves it. Posed each frame for the followed player as
// the engine poses its own first-person soldier (SoldierFirstPersonModel, SoldierArmedVisual): his upper-body state
// machine (the recording's states as the engine takes a networked soldier's; his shots start the fire states, a new
// item in hand raises it) run with the first-person clips (each state's second), blended at each state's own morph
// rate; the skeleton hung from the eye at soldierFirstPersonRoot; the weapon bound to its right hand, its own states
// (the upper state's setOtherState c_AsmWeaponState) run on its skeleton. A weapon with no first-person clips (or a
// template without first-person parts) shows its third-person mesh alone, at Skandia's place.
#import <Foundation/Foundation.h>
#include "replay_viewmodel.h"
#include "replay_viewmodel.hpp"
#include "animated_bundle_model.hpp"
#include "animation_profile.hpp"
#include "animation_script.hpp"
#include "dds.hpp"
#include "game_mods.hpp"
#include "handheld_model.hpp"
#include "menu_font.hpp"
#include "replay_statics.hpp"
#include "skeletal_animation.hpp"
#include "soldier_body_presentation.hpp"
#include "soldier_inventory.hpp"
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

namespace view=bf::replay::view;

struct OBRViewModels {
    // A rig as Swift builds it: its joints (no parents; places in the eye's frame, table handedness) and batches.
    struct Rig {
        int kind=0;std::string name;
        std::vector<std::string> jointNames;
        std::vector<OBRJointPose> bind,rest;
        std::vector<bf::replay::StaticBatch> batches;
        std::vector<int> textures;                  // per batch, -1 untextured
        std::vector<bf::replay::PartLight> lights;  // per batch
        std::vector<std::vector<uint16_t>> joints;  // per batch, 4 per vertex
        std::vector<std::vector<float>> weights;
        // For the near plane: some of its vertices, each as its joints' places for it (kept when the geometry goes).
        struct Probe {std::array<uint16_t,4> joint{};std::array<float,4> weight{};std::array<std::array<float,3>,4> local{};};
        std::vector<Probe> probe;
    };
    std::vector<Rig> rigs;
    std::vector<bf::Image> textures;std::vector<bf::Bytes> masks;
    std::unique_ptr<bf::Vfs> files;
    std::unique_ptr<bf::AnimationStates> states;
    std::unique_ptr<bf::SoldierInventoryCatalog> kits;
    // A soldier template's arms: its rig, its skeleton as authored (posing starts from it), the right hand, the
    // template's center1pHands and set1pFov.
    struct Arms {int rig=-1;bf::SkeletalPose skeleton;int hand=-1;bf::V3 center{-.12f,-1.56f,.1f};float fov=view::vanillaFirstPersonFov;};
    std::map<std::string,Arms> arms;            // by template, lower case
    // A kit item's weapon: its rig, the engine's model of it (posed each frame), each joint's node, each joint's place
    // relative to the weapon's own frame (the stand-in's pose), its zoom, whether it has first-person clips.
    struct Weapon {
        int rig=-1;std::string name;            // name: the item as its template spells it (its states end with it)
        std::unique_ptr<bf::HandheldModel> model;
        std::vector<size_t> nodes;std::vector<bf::M4> bare;
        view::ZoomParameters zoom;bool firstPerson=false;
        double fireSeconds=.35;                 // its standing fire state's first-person clip, once through
    };
    std::map<std::string,Weapon> weapons;       // by the kit's item name (as the kits key them)
    std::map<std::string,std::string> weaponByLower; // lower case -> that key, for the shots' names
    // Per model key of the recording: the soldier template and his kit's items (slot -> item), "" for other keys.
    struct Soldier {std::string name;std::map<int,std::string> items;int mainSlot=-1;};
    std::vector<Soldier> soldiers;
    // The engine's soldier states and two fresh machines in his default states (copied for a new body).
    std::optional<bf::AnimationInstance> lowerStart,upperStart;
    int standAimHub=-1,upperFallback=-1,stopDummy=-1;
    // The recording's state numbers to this install's (by the recording's own table when it has one).
    const OBRReplay* stateMapFor=nullptr;bool stateMapByName=false;
    std::vector<int> stateMap;std::vector<std::string> recordedNames;
    std::map<std::pair<int,std::string>,int> retargets;
    // Each soldier body's shots in time order, with the weapon fired.
    std::map<uint32_t,std::vector<std::pair<double,std::string>>> shots;
    // The first-person clips, decoded once (by path); those that could not be read.
    std::map<std::string,bf::BoneAnimation> clips;std::set<std::string> unreadable;
    std::chrono::steady_clock::time_point decodeWindow{};int decodes=0;
    // The followed soldier (one at a time), as the engine keeps its own first-person soldier.
    struct Motion {
        int32_t pid=-1;uint32_t object=0;double born=-2;std::string soldier;
        bool started=false,recorded=false;double t=0,now=-1;
        std::optional<bf::AnimationInstance> lower,upper;
        bf::AnimationRandomStream random{1};
        bf::SkeletalPose pose;bool sampled=false;
        int recordedLower=-1,recordedUpper=-1,gaitShown=-1;
        bf::replay::GaitFilter gait;
        std::string fired;                       // the weapon the last shot named
        view::FireHold hold;
        int heldShown=-1;std::string weaponShown;int weaponUpper=-1;
        view::ViewEase ease;
        int lastHidden=-1;std::string lastShown;
    } m;
    // Where the followed player is shown: his marker's kind and model, looked up when his object changes and twice a second.
    uint32_t markerObject=0;int markerKind=-1,markerModel=-1;double markerAt=-10;
    std::vector<OBRRider> riders;std::vector<OBRMarker> markers;
    std::set<std::string> said;
};

namespace {
using Rig=OBRViewModels::Rig;
void say(OBRViewModels& vm,const std::string& message){ // once each: posing runs every frame
    if(vm.said.size()<256&&vm.said.insert(message).second)std::cerr<<message<<std::endl;
}
std::string lowerCase(std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;}

// As replay_models.mm and replay_effects.mm: the level mounted from Documents/Data, the HD archives for this mount only.
std::filesystem::path documentsPath(){
    NSURL* documents=[NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    return std::filesystem::path(documents.fileSystemRepresentation);
}
void copyError(const std::string& message,char* error,int errorSize){
    if(!error||errorSize<=0)return;
    const size_t n=std::min(message.size(),size_t(errorSize-1));
    std::memcpy(error,message.data(),n);error[n]=0;
}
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
class TextureChoiceWhileMounting {
    bf::TextureArchiveChoice previous=bf::textureArchiveChoice();
public:
    explicit TextureChoiceWhileMounting(bool hd){bf::setTextureArchiveChoice({documentsPath()/"HD Textures",hd});}
    ~TextureChoiceWhileMounting(){bf::setTextureArchiveChoice(previous);}
    TextureChoiceWhileMounting(const TextureChoiceWhileMounting&)=delete;
    TextureChoiceWhileMounting& operator=(const TextureChoiceWhileMounting&)=delete;
};
bf::Image decodeTexture(bf::Vfs& assets,const std::string& path,uint32_t largestSide){
    const auto bytes=assets.read(path);
    if(path.size()>=4&&bf::canonical(path.substr(path.size()-4))==".tga"){
        auto image=bf::decodeMenuTGA(bytes);
        while(image.width>largestSide&&image.width%2==0&&image.height%2==0){ // halved by a box filter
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

// A BF matrix (the game's camera frame) as a joint in the eye's (table handedness).
OBRJointPose jointOf(const bf::M4& m){
    float c[16];
    for(int col=0;col<4;++col)for(int row=0;row<4;++row)c[col*4+row]=m.columns[col][row];
    return bf::replay::tableJoint(c);
}
const OBRJointPose identityJoint{0,0,0,0,0,0,1,1};
std::array<float,3> applyJoint(const OBRJointPose& j,const std::array<float,3>& local){
    const auto r=bf::replay::quatRotate({j.qx,j.qy,j.qz,j.qw},local);
    return {j.x+j.scale*r[0],j.y+j.scale*r[1],j.z+j.scale*r[2]};
}
std::array<float,3> unapplyJoint(const OBRJointPose& j,const std::array<float,3>& world){
    const float s=j.scale>1e-9f?j.scale:1.f;
    const auto r=bf::replay::quatRotate(bf::replay::quatConj({j.qx,j.qy,j.qz,j.qw}),{world[0]-j.x,world[1]-j.y,world[2]-j.z});
    return {r[0]/s,r[1]/s,r[2]/s};
}
bool finiteJoint(const OBRJointPose& j){
    return std::isfinite(j.x)&&std::isfinite(j.y)&&std::isfinite(j.z)&&std::isfinite(j.qx)&&std::isfinite(j.qy)&&
        std::isfinite(j.qz)&&std::isfinite(j.qw)&&std::isfinite(j.scale);
}

// Batches and their vertices' joints into a rig, with their textures (decoded once however many rigs share them).
class RigMaker {
    OBRViewModels& vm;bf::Vfs& assets;
    std::map<std::string,int> textureIndex;
public:
    size_t textureBytes=0;
    RigMaker(OBRViewModels& models,bf::Vfs& files):vm(models),assets(files){}
    int texture(const std::string& path){
        if(path.empty())return -1;
        if(const auto known=textureIndex.find(path);known!=textureIndex.end())return known->second;
        int index=-1;
        try{
            auto image=decodeTexture(assets,path,512);
            if(image.width&&image.height&&image.rgba.size()==size_t(image.width)*image.height*4){
                vm.masks.push_back(bf::replay::alphaMask(image.rgba));
                textureBytes+=image.rgba.size()+vm.masks.back().size();
                vm.textures.push_back(std::move(image));index=int(vm.textures.size())-1;
            }
        }catch(const std::exception& e){std::cout<<"[replay] viewmodel: texture "<<path<<": "<<e.what()<<std::endl;}
        textureIndex.emplace(path,index);
        return index;
    }
    // still: the joint of a vertex with no list (0 for a weapon's first part).
    void fill(Rig& rig,obr::SharedBatches& batches,obr::SharedJoints& joints,int still){
        for(auto& [look,batch]:batches){
            if(batch.indices.empty())continue;
            const auto [path,light]=bf::replay::splitPartLight(look.texture);
            rig.textures.push_back(texture(path));
            rig.lights.push_back(light);
            const size_t count=batch.positions.size()/3;
            auto list=joints[look];
            list.resize(count,bf::replay::vertexJoints({},still));
            std::vector<uint16_t> js;std::vector<float> ws;js.reserve(count*4);ws.reserve(count*4);
            for(const auto& v:list)for(size_t k=0;k<4;++k){js.push_back(v.joint[k]);ws.push_back(v.weight[k]);}
            rig.joints.push_back(std::move(js));rig.weights.push_back(std::move(ws));
            rig.batches.push_back(std::move(batch));
        }
        // The near plane's probe: up to 768 vertices spread over the rig, each in its joints' bind frames.
        size_t total=0;
        for(const auto& b:rig.batches)total+=b.positions.size()/3;
        const size_t every=std::max<size_t>(1,total/768);
        size_t at=0;
        for(size_t b=0;b<rig.batches.size();++b){
            const auto& positions=rig.batches[b].positions;
            for(size_t v=0;v*3+2<positions.size();++v,++at){
                if(at%every)continue;
                Rig::Probe p;
                const std::array<float,3> place{positions[v*3],positions[v*3+1],positions[v*3+2]};
                for(size_t k=0;k<4;++k){
                    const uint16_t j=rig.joints[b][v*4+k];
                    p.joint[k]=j;p.weight[k]=rig.weights[b][v*4+k];
                    p.local[k]=j<rig.bind.size()?unapplyJoint(rig.bind[j],place):place;
                }
                rig.probe.push_back(p);
            }
        }
    }
};

// The level's soldier states for the first person: the whole authored set, as the game builds it.
void prepareStates(OBRViewModels& vm,bf::Vfs& assets){
    try{
        auto armed=bf::loadArmedAnimations(assets);
        vm.states=std::make_unique<bf::AnimationStates>(std::move(armed.definitions));
        std::cout<<"[replay] viewmodel: "<<vm.states->states.size()<<" soldier animation states"<<std::endl;
    }catch(const std::exception& e){
        std::cout<<"[replay] viewmodel: the soldiers' animation states could not be read, so no arms (weapons alone): "<<e.what()<<std::endl;
        return;
    }
    const auto& states=*vm.states;
    const int lower=states.find("Lb_Stand"),upper=states.find("Ub_StandAim");
    vm.standAimHub=upper;vm.upperFallback=upper;vm.stopDummy=states.find("StopDummyState");
    if(upper<0||states.states[size_t(upper)].clips.empty())
        for(size_t i=0;i<states.states.size();++i){
            const auto name=lowerCase(states.states[i].name);
            if(name.size()>11&&name.compare(0,11,"ub_standaim")==0&&states.states[i].clips.size()>1){vm.upperFallback=int(i);break;}
        }
    try{
        vm.lowerStart.emplace(states,std::max(lower,0));
        vm.upperStart.emplace(*vm.lowerStart);
        vm.upperStart->reset(std::max(vm.upperFallback,0));
    }catch(const std::exception& e){
        vm.lowerStart.reset();vm.upperStart.reset();
        std::cout<<"[replay] viewmodel: the soldiers' animation states are unusable, so no arms: "<<e.what()<<std::endl;
    }
}

// A soldier template's first-person arms: the parts the game draws in first person (SoldierFirstPersonModel::
// setSpawnParts), skinned to his skeleton hung where the game hangs it from the eye with no hand offset, the skin's
// bind frames fitted as the third-person soldiers' are.
void buildArms(OBRViewModels& vm,RigMaker& maker,bf::Vfs& assets,const std::string& name){
    auto definition=bf::SoldierVisualDefinition::load(assets,name);
    OBRViewModels::Arms arms;
    arms.center=definition.center1pHands;
    if(definition.firstPersonFov>0&&std::isfinite(definition.firstPersonFov))arms.fov=definition.firstPersonFov;
    arms.skeleton=bf::decodeSkeleton(assets.read(definition.skeleton));
    auto bind=arms.skeleton;
    bind.transform(bf::soldierFirstPersonRoot(matrix_identity_float4x4,matrix_identity_float4x4,arms.center,bf::V3{0,0,0}));
    arms.hand=bind.find("Bip01 R Hand");
    if(arms.hand<0)throw std::runtime_error("the skeleton has no right hand");
    const int still=int(bind.bones.size());
    obr::SharedBatches batches;obr::SharedJoints joints;
    size_t parts=0;
    for(auto part:definition.parts)try{
        if(part.randomVariants){ // the first alternative, as the third-person body takes it
            unsigned ordinal=0;
            part.name=bf::soldierVariantName(part,ordinal);part.randomVariants=0;
            part=bf::resolveSoldierChildVisual(assets,std::move(part));
        }
        if(part.mesh.empty()||!bf::soldierVisualPartVisible(part,true,false,0))continue;
        if(!part.boundBone.empty()||!part.skeleton.empty())throw std::runtime_error("a skeleton of its own (the engine refuses it in first person)");
        const auto loaded=bf::loadVehicleMesh(assets,part.mesh);
        const auto skin=bf::decodeTrackSkin(assets.read(part.skin));
        obr::sharedAddSkinnedMesh(batches,joints,loaded,skin,bind,part.scale,still);
        ++parts;
    }catch(const std::exception& e){std::cout<<"[replay] viewmodel: arms of "<<name<<": part "<<part.name<<" left out: "<<e.what()<<std::endl;}
    if(batches.empty())throw std::runtime_error("no first-person parts");
    Rig rig;rig.kind=0;rig.name=name;
    rig.bind=obr::sharedFitSkin(batches,joints,bind,"1p arms "+name);
    for(size_t j=0;j<rig.bind.size();++j){
        rig.jointNames.push_back("j"+std::to_string(j));
        rig.rest.push_back(j<bind.bones.size()?jointOf(bind.world[j]):identityJoint);
    }
    maker.fill(rig,batches,joints,still);
    size_t triangles=0;
    for(const auto& b:rig.batches)triangles+=b.indices.size()/3;
    arms.rig=int(vm.rigs.size());
    std::cout<<"[replay] viewmodel: arms of "<<name<<" built: "<<parts<<" first-person parts, "<<triangles<<" triangles, "<<rig.bind.size()
        <<" joints; hands at "<<arms.center.x<<"/"<<arms.center.y<<"/"<<arms.center.z<<", 1p FOV "<<arms.fov<<std::endl;
    vm.rigs.push_back(std::move(rig));
    vm.arms[name]=std::move(arms);
}

// A kit item's weapon, as the third-person soldiers hold it (replay_models.mm addWeapons: its numbered parts' first
// alternatives, the highest detail of each LOD), each drawn part on a joint of its own.
void buildWeapon(OBRViewModels& vm,RigMaker& maker,bf::Vfs& assets,const std::string& item){
    const auto definition=vm.kits->items.find(item);
    if(definition==vm.kits->items.end())throw std::runtime_error("not read");
    const auto& d=definition->second;
    OBRViewModels::Weapon w;w.name=d.name;
    w.zoom.fieldOfView=d.zoom.fieldOfView;w.zoom.soldierFieldOfView=d.zoom.soldierFieldOfView;w.zoom.useScope=d.zoom.useScope;
    w.zoom.cameraPosition={d.cameraPosition.x,d.cameraPosition.y,d.cameraPosition.z};
    w.zoom.zoomPosition={d.zoomPosition.x,d.zoomPosition.y,d.zoomPosition.z};
    static const bf::AnimationStates none{};
    w.model=std::make_unique<bf::HandheldModel>(assets,bf::HandheldVisualDefinition::load(assets,d.name,d.source,vm.kits->geometryDeclarations),
        vm.states?*vm.states:none);
    std::map<std::string,std::string> chosen;
    for(const auto& group:w.model->definition.variants)if(!group.alternatives.empty())chosen[group.key]=group.alternatives.front().name;
    if(!chosen.empty())try{w.model->selectChildVariants(chosen);}
    catch(const std::exception& e){std::cout<<"[replay] viewmodel: weapon "<<item<<": alternatives left out: "<<e.what()<<std::endl;}
    w.model->update(matrix_identity_float4x4);
    const bf::M4 own=simd_inverse(w.model->transforms.at(0)); // the weapon's own frame: its main root's
    obr::SharedBatches batches;obr::SharedJoints joints;
    for(const auto& [node,mesh]:w.model->geometry){
        if(!w.model->nodeVisible(node,matrix_identity_float4x4,bf::V3{0,0,0},1.f,1.f,true,true))continue; // the highest detail
        const int joint=int(w.nodes.size());
        obr::sharedAddMesh(batches,mesh,matrix_identity_float4x4,w.model->definition.nodes.at(node).scale); // in its node's frame
        const auto rigid=bf::replay::vertexJoints({{joint,1.f}},joint);
        for(const auto& [look,batch]:batches){
            auto& list=joints[look];
            const size_t count=batch.positions.size()/3;
            if(list.size()<count)list.resize(count,rigid);
        }
        w.nodes.push_back(node);
        w.bare.push_back(simd_mul(own,w.model->transforms.at(node)));
    }
    if(w.nodes.empty())throw std::runtime_error("nothing to draw");
    // Its own state machine made now, stopped (making one checks the whole state table: not on the first shot).
    if(vm.states&&vm.stopDummy>=0)try{
        bf::AnimationRandomStream stream{7};
        w.model->setAnimationState(vm.stopDummy,[&stream]()->uint32_t{return stream.next();});
    }catch(const std::exception& e){std::cout<<"[replay] viewmodel: weapon "<<item<<": its own animation left out: "<<e.what()<<std::endl;}
    Rig rig;rig.kind=1;rig.name=item;
    const auto place=view::barePlace(w.zoom.cameraPosition);
    bf::M4 at=matrix_identity_float4x4;at.columns[3]=simd::float4{place[0],place[1],place[2],1};
    for(size_t j=0;j<w.nodes.size();++j){
        rig.jointNames.push_back("j"+std::to_string(j));
        rig.bind.push_back(identityJoint);
        rig.rest.push_back(jointOf(simd_mul(at,w.bare[j])));
    }
    maker.fill(rig,batches,joints,0);
    // First person when the arms have its clips: its standing aim's first-person clip (Ub_StandAim<item>'s second).
    std::string why;
    if(!vm.states||!vm.upperStart)why="no animation states";
    else{
        const int aim=vm.states->find("Ub_StandAim"+d.name);
        if(aim<0)why="no Ub_StandAim"+d.name;
        else if(vm.states->states[size_t(aim)].clips.size()<2||!vm.states->states[size_t(aim)].clips[1].present)why="Ub_StandAim"+d.name+" has no first-person clip";
        else w.firstPerson=true;
        if(const int fire=vm.states->find("Ub_Fire"+d.name);fire>=0&&vm.states->states[size_t(fire)].clips.size()>1){
            const float speed=std::fabs(vm.states->states[size_t(fire)].clips[1].speed);
            if(speed>1e-3f)w.fireSeconds=1.0/double(speed);
        }
    }
    size_t triangles=0;
    for(const auto& b:rig.batches)triangles+=b.indices.size()/3;
    w.rig=int(vm.rigs.size());
    std::cout<<"[replay] viewmodel: weapon "<<d.name<<" built: "<<w.nodes.size()<<" parts, "<<triangles<<" triangles; "
        <<(w.firstPerson?"in the first-person arms":"its third-person mesh alone at Skandia's place ("+why+")")<<std::endl;
    vm.rigs.push_back(std::move(rig));
    vm.weaponByLower[lowerCase(item)]=item;
    vm.weaponByLower[lowerCase(d.name)]=item;
    vm.weapons[item]=std::move(w);
}

// Each soldier body's shots in time order with the weapon fired (the recording's `f`, keyed by the firer).
void indexShots(OBRViewModels& vm,const OBRReplay* replay){
    const int count=replay?openbf42ReplayShotCount(replay):0;
    for(int i=0;i<count;++i){
        OBRShotInfo shot{};
        openbf42ReplayShotAt(replay,i,&shot);
        const char* weapon=openbf42ReplayShotWeapon(replay,i);
        vm.shots[shot.object].push_back({shot.t,weapon?weapon:""});
    }
    for(auto& [object,list]:vm.shots)std::stable_sort(list.begin(),list.end(),[](const auto& a,const auto& b){return a.first<b.first;});
}

// The first-person clips every item's own upper states play, read now (this is the loading task): at most two seconds.
void preloadClips(OBRViewModels& vm,bf::Vfs& assets){
    if(!vm.states)return;
    const auto started=std::chrono::steady_clock::now();
    std::set<std::string> items;
    for(const auto& [key,w]:vm.weapons)if(w.firstPerson)items.insert(lowerCase(w.name));
    size_t read=0,failed=0;
    for(const auto& state:vm.states->states){
        if(std::chrono::steady_clock::now()-started>std::chrono::seconds(2))break;
        if(state.clips.size()<2||!state.clips[1].present)continue;
        const auto name=lowerCase(state.name);
        if(name.rfind("ub_",0)!=0)continue;
        bool mine=false;
        for(const auto& item:items){
            const auto at=name.rfind(item);
            if(at==std::string::npos)continue;
            const auto tail=name.substr(at+item.size());
            if(std::all_of(tail.begin(),tail.end(),[](char c){return c>='0'&&c<='9';})){mine=true;break;}
        }
        if(!mine)continue;
        auto path=bf::canonical(state.clips[1].path);
        if(std::filesystem::path(path).extension()!=".baf")path+=".baf";
        if(vm.clips.count(path)||vm.unreadable.count(path))continue;
        try{vm.clips.emplace(path,bf::decodeBoneAnimation(assets.read(path)));++read;}
        catch(const std::exception&){vm.unreadable.insert(path);++failed;}
    }
    std::cout<<"[replay] viewmodel: "<<read<<" first-person clips read in "
        <<std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count()<<" s"<<(failed?", "+std::to_string(failed)+" could not be":"")<<std::endl;
}
}

OBRViewModels* openbf42ReplayLoadViewModels(const char* mod,const char* level,const char* modeDirectory,const OBRReplay* replay,int hd,char* error,int errorSize){
    (void)modeDirectory; // the soldiers and their kits are the mod's, read through the level's mount
    try{
        const auto started=std::chrono::steady_clock::now();
        const auto catalog=bf::GameModCatalog::discover(documentsPath()/"Data");
        const auto* found=findMod(catalog,mod?mod:"");
        if(!found)throw std::runtime_error(std::string("The mod ")+(mod?mod:"")+" is not installed on this device");
        const auto active=catalog.activate(found->id);
        const auto archive=findLevel(active,level?level:"");
        if(archive.empty())throw std::runtime_error(std::string("The map ")+(level?level:"")+" is not installed on this device");
        auto vm=std::make_unique<OBRViewModels>();
        vm->files=std::make_unique<bf::Vfs>();
        bf::Vfs& assets=*vm->files;
        {TextureChoiceWhileMounting choice(hd!=0);active.mountLevel(assets,archive);}
        // The soldier keys: their templates and kits.
        const int count=std::max(0,openbf42ReplayModelKeyCount(replay));
        std::vector<bf::replay::ModelKey> keys;std::vector<std::string> kitNames;std::set<std::string> templates;
        for(int i=0;i<count;++i){
            keys.push_back(bf::replay::parseModelKey(openbf42ReplayModelKey(replay,i)));
            if(keys.back().kind!=bf::replay::ModelKey::Kind::Soldier||keys.back().name.empty())continue;
            templates.insert(keys.back().name);
            const auto& kit=keys.back().kit;
            if(!kit.empty()&&std::find(kitNames.begin(),kitNames.end(),kit)==kitNames.end())kitNames.push_back(kit);
        }
        if(templates.empty()){
            std::cout<<"[replay] viewmodel: the recording names no soldier models, so no weapon in first person"<<std::endl;
            return vm.release();
        }
        prepareStates(*vm,assets);
        if(!kitNames.empty())try{vm->kits=std::make_unique<bf::SoldierInventoryCatalog>(bf::SoldierInventoryCatalog::load(assets,kitNames));}
        catch(const std::exception& e){std::cout<<"[replay] viewmodel: the kits could not be read, so no weapons: "<<e.what()<<std::endl;}
        RigMaker maker(*vm,assets);
        // One rig a template, one a kit item: each pair the recording uses is an arms rig and a weapon rig.
        if(vm->states&&vm->upperStart)for(const auto& name:templates)try{buildArms(*vm,maker,assets,name);}
            catch(const std::exception& e){std::cout<<"[replay] viewmodel: arms of "<<name<<" not built ("<<e.what()<<"): his weapons show alone at Skandia's place"<<std::endl;}
        std::set<std::string> items;
        if(vm->kits)for(const auto& kit:kitNames){
            const auto k=vm->kits->kits.find(kit);
            if(k==vm->kits->kits.end()){std::cout<<"[replay] viewmodel: the kit "<<kit<<" is not read: its soldiers show no weapon"<<std::endl;continue;}
            for(const auto& [slot,item]:k->second.items)items.insert(item);
        }
        for(const auto& item:items)try{buildWeapon(*vm,maker,assets,item);}
            catch(const std::exception& e){std::cout<<"[replay] viewmodel: weapon "<<item<<" not built: "<<e.what()<<std::endl;}
        // Each model key's soldier: his template and kit items, and the item he holds when the recording does not say.
        vm->soldiers.resize(keys.size());
        for(size_t i=0;i<keys.size();++i){
            if(keys[i].kind!=bf::replay::ModelKey::Kind::Soldier)continue;
            auto& s=vm->soldiers[i];s.name=keys[i].name;
            if(!vm->kits)continue;
            const auto k=vm->kits->kits.find(keys[i].kit);
            if(k==vm->kits->kits.end())continue;
            s.items=k->second.items;
            if(k->second.items.count(3))s.mainSlot=3; // pickupRetained ends by selecting slot 3, the main weapon
            else for(const int slot:k->second.priority)if(k->second.items.count(slot)){s.mainSlot=slot;break;}
        }
        indexShots(*vm,replay);
        preloadClips(*vm,assets);
        size_t firstPerson=0;
        for(const auto& [key,w]:vm->weapons)if(w.firstPerson)++firstPerson;
        std::cout<<"[replay] viewmodel: "<<vm->arms.size()<<" of "<<templates.size()<<" soldier templates with arms, "<<vm->weapons.size()<<" of "
            <<items.size()<<" weapons ("<<firstPerson<<" in first person), "<<vm->textures.size()<<" textures ("<<maker.textureBytes/1048576<<" MB), in "
            <<std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count()<<" s"<<std::endl;
        return vm.release();
    }catch(const std::exception& e){
        std::cout<<"[replay] viewmodel: nothing built: "<<e.what()<<std::endl;
        copyError(e.what(),error,errorSize);return nullptr;
    }catch(...){
        std::cout<<"[replay] viewmodel: nothing built"<<std::endl;
        copyError("The first-person weapons could not be built",error,errorSize);return nullptr;
    }
}
void openbf42ReplayFreeViewModels(OBRViewModels* models){delete models;}

static const Rig* rigAt(const OBRViewModels* vm,int rig){return vm&&rig>=0&&rig<int(vm->rigs.size())?&vm->rigs[size_t(rig)]:nullptr;}
static const bf::replay::StaticBatch* viewBatch(const OBRViewModels* vm,int rig,int batch){
    const auto* r=rigAt(vm,rig);
    return r&&batch>=0&&batch<int(r->batches.size())?&r->batches[size_t(batch)]:nullptr;
}
int openbf42ReplayViewRigCount(const OBRViewModels* models){return models?int(models->rigs.size()):0;}
void openbf42ReplayViewRigInfo(const OBRViewModels* models,int rig,OBRViewRigInfo* info){
    const auto* r=rigAt(models,rig);
    if(!r||!info)return;
    *info={r->kind,int32_t(r->jointNames.size()),int32_t(r->batches.size())};
}
const char* openbf42ReplayViewRigName(const OBRViewModels* models,int rig){const auto* r=rigAt(models,rig);return r?r->name.c_str():"";}
const char* openbf42ReplayViewJointName(const OBRViewModels* models,int rig,int joint){
    const auto* r=rigAt(models,rig);
    return r&&joint>=0&&joint<int(r->jointNames.size())?r->jointNames[size_t(joint)].c_str():"";
}
void openbf42ReplayViewJointInfo(const OBRViewModels* models,int rig,int joint,OBRJointPose* bind,OBRJointPose* rest){
    const auto* r=rigAt(models,rig);
    if(!r||joint<0||joint>=int(r->jointNames.size()))return;
    if(bind)*bind=r->bind[size_t(joint)];
    if(rest)*rest=r->rest[size_t(joint)];
}
void openbf42ReplayViewBatchInfo(const OBRViewModels* models,int rig,int batch,OBRBatchInfo* info){
    const auto* b=viewBatch(models,rig,batch);
    if(!b||!info)return;
    *info={uint32_t(b->positions.size()/3),uint32_t(b->indices.size()),models->rigs[size_t(rig)].textures[size_t(batch)],
        b->key.alphaTest?1:0,b->key.twoSided?1:0,b->key.transparent?1:0,b->key.alphaRef};
}
void openbf42ReplayViewBatchLight(const OBRViewModels* models,int rig,int batch,OBRBatchLight* light){
    if(!light)return;
    *light={1,1,1,1,1};
    const auto* r=rigAt(models,rig);
    if(!r||batch<0||batch>=int(r->lights.size()))return;
    const auto& l=r->lights[size_t(batch)];
    *light={l.lit?1:0,l.depthWrite?1:0,l.diffuse[0],l.diffuse[1],l.diffuse[2]};
}
const float* openbf42ReplayViewBatchPositions(const OBRViewModels* models,int rig,int batch){const auto* b=viewBatch(models,rig,batch);return b?b->positions.data():nullptr;}
const float* openbf42ReplayViewBatchNormals(const OBRViewModels* models,int rig,int batch){const auto* b=viewBatch(models,rig,batch);return b?b->normals.data():nullptr;}
const float* openbf42ReplayViewBatchUVs(const OBRViewModels* models,int rig,int batch){const auto* b=viewBatch(models,rig,batch);return b?b->uvs.data():nullptr;}
const uint32_t* openbf42ReplayViewBatchIndices(const OBRViewModels* models,int rig,int batch){const auto* b=viewBatch(models,rig,batch);return b?b->indices.data():nullptr;}
const uint16_t* openbf42ReplayViewBatchJoints(const OBRViewModels* models,int rig,int batch){
    const auto* r=rigAt(models,rig);
    return r&&batch>=0&&batch<int(r->joints.size())&&!r->joints[size_t(batch)].empty()?r->joints[size_t(batch)].data():nullptr;
}
const float* openbf42ReplayViewBatchWeights(const OBRViewModels* models,int rig,int batch){
    const auto* r=rigAt(models,rig);
    return r&&batch>=0&&batch<int(r->weights.size())&&!r->weights[size_t(batch)].empty()?r->weights[size_t(batch)].data():nullptr;
}
int openbf42ReplayViewTextureCount(const OBRViewModels* models){return models?int(models->textures.size()):0;}
const uint8_t* openbf42ReplayViewTexture(const OBRViewModels* models,int texture,uint32_t* width,uint32_t* height){
    if(!models||texture<0||texture>=int(models->textures.size()))return nullptr;
    const auto& image=models->textures[size_t(texture)];
    if(width)*width=image.width;
    if(height)*height=image.height;
    return image.rgba.empty()?nullptr:image.rgba.data();
}
const uint8_t* openbf42ReplayViewTextureMask(const OBRViewModels* models,int texture,uint32_t* width,uint32_t* height){
    if(!models||texture<0||texture>=int(models->masks.size())||models->masks[size_t(texture)].empty())return nullptr;
    const auto& image=models->textures[size_t(texture)];
    if(width)*width=image.width;
    if(height)*height=image.height;
    return models->masks[size_t(texture)].data();
}
void openbf42ReplayViewReleaseGeometry(OBRViewModels* models){
    if(!models)return;
    for(auto& rig:models->rigs){
        std::vector<bf::replay::StaticBatch>().swap(rig.batches);std::vector<int>().swap(rig.textures);
        std::vector<bf::replay::PartLight>().swap(rig.lights);
        std::vector<std::vector<uint16_t>>().swap(rig.joints);std::vector<std::vector<float>>().swap(rig.weights);
    }
    for(auto& image:models->textures)bf::Bytes().swap(image.rgba);
    std::vector<bf::Bytes>().swap(models->masks);
}
const char* openbf42ReplayViewHiddenName(int hidden){return view::hiddenName(view::Hidden(hidden));}
void openbf42ReplayViewModelForget(OBRViewModels* models){
    if(!models)return;
    models->m=OBRViewModels::Motion{};
    models->markerObject=0;models->markerKind=models->markerModel=-1;models->markerAt=-10;
}

namespace {
// The install's state for one of the recording's numbers (as replay_models.mm recordedState): by the recording's own
// table when it has one (a state this install lacks: the same action with the item in hand), else the number itself
// when it fits the machine.
int recordedState(OBRViewModels& vm,const OBRReplay* replay,int number,bool lowerMachine,const std::string& item){
    if(vm.stateMapFor!=replay){
        vm.stateMapFor=replay;vm.stateMap.clear();vm.retargets.clear();vm.recordedNames.clear();
        const int count=std::max(0,openbf42ReplayAnimationStateCount(replay));
        vm.stateMapByName=count>0;
        if(count>0){
            vm.recordedNames.resize(size_t(count));
            for(int i=0;i<count;++i){const char* name=openbf42ReplayAnimationStateName(replay,i);vm.recordedNames[size_t(i)]=name?name:"";}
            std::vector<std::string> ours;ours.reserve(vm.states->states.size());
            for(const auto& s:vm.states->states)ours.push_back(s.name);
            vm.stateMap=bf::replay::mapStateNames(vm.recordedNames,ours);
        }
    }
    if(number<0)return -1;
    if(vm.stateMapByName){
        if(size_t(number)>=vm.stateMap.size())return -1;
        if(const int state=vm.stateMap[size_t(number)];state>=0)return state;
        const auto key=std::make_pair(number,item);
        if(const auto known=vm.retargets.find(key);known!=vm.retargets.end())return known->second;
        const auto& name=vm.recordedNames[size_t(number)];
        const auto& states=*vm.states;
        const auto target=name.empty()?std::string():bf::replay::retargetState(name,item,[&states](const std::string& n){return states.find(n)>=0;});
        const int state=target.empty()?-1:states.find(target);
        if(vm.retargets.size()<4096)vm.retargets.emplace(key,state);
        return state;
    }
    if(size_t(number)>=vm.states->states.size())return -1;
    return bf::replay::stateFitsMachine(vm.states->states[size_t(number)].name,lowerMachine)?number:-1;
}
// A hub with no clip of its own (Ub_StandAim) stays only when the item has its own state with clips.
int playableUpper(OBRViewModels& vm,int state,const std::string& item){
    if(state<0||size_t(state)>=vm.states->states.size())return state;
    const auto& hub=vm.states->states[size_t(state)];
    if(!hub.clips.empty())return state;
    if(!item.empty())if(const int own=vm.states->find(hub.name+item);own>=0&&!vm.states->states[size_t(own)].clips.empty())return state;
    return vm.upperFallback>=0?vm.upperFallback:state;
}
int itemState(const bf::AnimationStates& states,const std::string& name){
    const int id=states.find(name);
    return id>=0&&!states.states[size_t(id)].clips.empty()?id:-1;
}
int gaitState(const bf::AnimationStates& states,const std::vector<const char*>& names,const std::string& item){
    for(const char* name:names){
        if(!item.empty())if(const int id=states.find(std::string(name)+item);id>=0)return id;
        if(const int id=states.find(std::string(name));id>=0)return id;
    }
    return -1;
}
// A machine settled into `state` as if it had run `elapsed` seconds (a seek, or a soldier first seen).
void settle(bf::AnimationInstance& machine,int state,double elapsed,const bf::AnimationRandom& random,const std::string& item,unsigned selector){
    if(state<0)return;
    machine.setCurrent(state);
    machine.update(0.f,selector,random,item);
    machine.blend=1;
    const float seconds=float(std::clamp(elapsed,0.0,60.0));
    if(seconds>0)machine.update(seconds,selector,random,item);
}
// A first-person clip, decoded once; one not foreseen is read now, at most two a frame (the arms keep their pose meanwhile).
const bf::BoneAnimation* clipFor(OBRViewModels& vm,const bf::AnimationClip& clip){
    auto path=bf::canonical(clip.path);
    if(std::filesystem::path(path).extension()!=".baf")path+=".baf";
    if(const auto found=vm.clips.find(path);found!=vm.clips.end())return &found->second;
    if(vm.unreadable.count(path)||!vm.files)return nullptr;
    const auto now=std::chrono::steady_clock::now();
    if(now-vm.decodeWindow>std::chrono::milliseconds(11)){vm.decodeWindow=now;vm.decodes=0;}
    if(vm.decodes>=2)return nullptr;
    ++vm.decodes;
    try{return &vm.clips.emplace(path,bf::decodeBoneAnimation(vm.files->read(path))).first->second;}
    catch(const std::exception& e){vm.unreadable.insert(path);say(vm,"[replay] viewmodel: the clip "+path+" could not be read: "+e.what());}
    return nullptr;
}
// The upper machine's first-person clips on the arms' skeleton (SoldierFirstPersonModel::apply): the one fading out,
// then the current one. True when a clip was applied.
bool applyFirstPerson(OBRViewModels& vm,bf::SkeletalPose& pose,const bf::AnimationInstance& machine){
    if(!machine.canSample(1))return false;
    if(const auto* previous=machine.previousAnimationClip())
        if(const auto* clip=clipFor(vm,*previous))clip->apply(pose,machine.previousPhase,1.f-machine.blend,previous->loop);
    const auto* active=machine.activeClip();
    if(!active)return false;
    const auto* clip=clipFor(vm,*active);
    if(!clip)return false;
    clip->apply(pose,machine.phase,machine.blend,active->loop);
    return true;
}
// A soldier's speed along his heading and to his right (BF's object z and x) at t, over half a second (replay_models.mm).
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
// The rig's nearest vertex the game's first-person pass shows, posed by `joints` (the eye's frame).
void probe(const Rig& rig,const OBRJointPose* joints,int count,view::NearestVisible& nearest){
    for(const auto& p:rig.probe){
        std::array<float,3> at{0,0,0};float total=0;
        for(size_t k=0;k<4;++k){
            if(!(p.weight[k]>0)||p.joint[k]>=count)continue;
            const auto q=applyJoint(joints[p.joint[k]],p.local[k]);
            for(size_t c=0;c<3;++c)at[c]+=p.weight[k]*q[c];
            total+=p.weight[k];
        }
        if(total>0)nearest.add(at[0]/total,at[1]/total,at[2]/total);
    }
}

// One frame for the followed player (openbf42ReplayViewModelPose).
int poseView(OBRViewModels& vm,const OBRReplay* replay,int32_t pid,double t,double now,float worldFov,bool visible,float nearPlane,
             OBRViewFrame& frame,OBRJointPose* armsOut,int maxArms,OBRJointPose* weaponOut,int maxWeapon){
    view::HideInput hide;hide.asked=visible;
    auto& m=vm.m;
    const auto finish=[&](view::Hidden h){
        frame.hidden=int(h);
        if(int(h)!=m.lastHidden){
            m.lastHidden=int(h);
            if(h!=view::Hidden::Shown&&h!=view::Hidden::NotAsked)say(vm,std::string("[replay] viewmodel: hidden: ")+view::hiddenName(h));
        }
        return 0;
    };
    // Where he is: the object he is drawn on, and whether that is a soldier of his own.
    if(vm.riders.size()<256)vm.riders.resize(256);
    const int riders=std::clamp(openbf42ReplayRiders(replay,t,vm.riders.data(),int(vm.riders.size())),0,int(vm.riders.size()));
    uint32_t object=0;bool present=false;
    for(int i=0;i<riders;++i)if(vm.riders[size_t(i)].pid==pid){object=vm.riders[size_t(i)].object;present=true;break;}
    if(!present){hide.present=false;return finish(view::hiddenBy(hide));}
    if(object!=vm.markerObject||std::fabs(now-vm.markerAt)>.5||t<m.t-1||t>m.t+1){
        vm.markerObject=object;vm.markerAt=now;vm.markerKind=vm.markerModel=-1;
        if(vm.markers.size()<1024)vm.markers.resize(1024);
        const int n=std::clamp(openbf42ReplayMarkers(replay,t,vm.markers.data(),int(vm.markers.size())),0,int(vm.markers.size()));
        for(int i=0;i<n;++i)if(vm.markers[size_t(i)].object==object){vm.markerKind=vm.markers[size_t(i)].kind;vm.markerModel=vm.markers[size_t(i)].model;break;}
    }
    if(vm.markerKind<0){hide.present=false;return finish(view::hiddenBy(hide));}
    const bool soldierKey=vm.markerModel>=0&&size_t(vm.markerModel)<vm.soldiers.size()&&!vm.soldiers[size_t(vm.markerModel)].name.empty();
    if(vm.markerKind!=0||!soldierKey){hide.onFoot=vm.markerKind==0;hide.rig=false;return finish(view::hiddenBy(hide));}
    const auto& soldier=vm.soldiers[size_t(vm.markerModel)];
    OBRSoldierState st{};
    const bool recorded=openbf42ReplaySoldierStateAt(replay,object,t,&st)!=0;
    // Another body (a new life, another player), or his first frame: starts afresh, at once in its pose.
    if(m.pid!=pid||m.object!=object||m.soldier!=soldier.name||(recorded&&m.born!=st.born)){
        const auto ease=m.ease;const bool samePlayer=m.pid==pid;
        m=OBRViewModels::Motion{};
        m.pid=pid;m.object=object;m.soldier=soldier.name;m.born=recorded?st.born:-1;
        m.random.seed=object*2654435761u+12345u;
        if(samePlayer)m.ease=ease;
    }
    const bool seek=!m.started||t<m.t||t-m.t>1;
    const float dt=seek?0.f:float(t-m.t);
    const double since=m.t;
    m.started=true;m.t=t;
    const double realDt=m.now<0?0:std::clamp(now-m.now,0.0,1.0);
    m.now=now;
    auto& stream=m.random;
    const bf::AnimationRandom random=[&stream]()->uint32_t{return stream.next();};
    // His shots since the last frame; on a seek, the last one before t names the item.
    bool shot=false;std::string shotWeapon;
    if(const auto list=vm.shots.find(object);list!=vm.shots.end()){
        const auto& shots=list->second;
        const auto upTo=std::upper_bound(shots.begin(),shots.end(),t,[](double v,const std::pair<double,std::string>& s){return v<s.first;});
        if(seek){
            m.fired.clear();m.hold.clear();
            if(upTo!=shots.begin()&&t-std::prev(upTo)->first<30)m.fired=std::prev(upTo)->second;
        }else{
            const auto from=std::upper_bound(shots.begin(),shots.end(),since,[](double v,const std::pair<double,std::string>& s){return v<s.first;});
            for(auto it=from;it!=upTo;++it){shot=true;if(!it->second.empty())shotWeapon=it->second;}
            if(!shotWeapon.empty())m.fired=shotWeapon;
        }
    }
    // The item in hand: the recorded slot's when the kit has it, else what his last shot fired, else the main weapon.
    std::vector<int> slots;for(const auto& [slot,name]:soldier.items)slots.push_back(slot);
    const int held=recorded?bf::replay::heldSlot(st.item,slots,soldier.mainSlot):soldier.mainSlot;
    std::string itemKey;
    if(const auto named=soldier.items.find(held);named!=soldier.items.end()&&(recorded&&std::find(slots.begin(),slots.end(),st.item)!=slots.end()))itemKey=named->second;
    else if(!m.fired.empty())if(const auto byShot=vm.weaponByLower.find(lowerCase(m.fired));byShot!=vm.weaponByLower.end())itemKey=byShot->second;
    if(itemKey.empty())if(const auto named=soldier.items.find(held);named!=soldier.items.end())itemKey=named->second;
    const auto weaponIt=vm.weapons.find(itemKey);
    auto* weapon=weaponIt!=vm.weapons.end()?&weaponIt->second:nullptr;
    const auto armsIt=vm.arms.find(soldier.name);
    const auto* arms=armsIt!=vm.arms.end()?&armsIt->second:nullptr;
    const bool firstPerson=weapon&&weapon->firstPerson&&weapon->model&&arms&&vm.states&&vm.lowerStart&&vm.upperStart;
    const std::string item=weapon?weapon->name:std::string();
    // The zoom (the recording's bit), reported even while hidden so the window's lens can follow it.
    const bool zoomBit=recorded&&(st.bits&view::zoomBit);
    const auto zoom=weapon?view::zoomTargets(weapon->zoom,zoomBit):view::ZoomTargets{};
    frame.zoomed=zoomBit?1:0;
    frame.zoomFov=zoom.zoomed?zoom.fieldOfView*180/view::pi:-1;
    hide.bits=recorded?st.bits:0;hide.scope=zoom.scope;hide.rig=weapon!=nullptr;
    // The recorded states' flags (swimming, a ladder, the weapon put away), whatever is drawn.
    int lower=-1,upper=-1;
    if(recorded&&vm.states){lower=recordedState(vm,replay,st.lower,true,item);upper=recordedState(vm,replay,st.upper,false,item);}
    if(lower>=0)hide.lowerFlags=vm.states->states[size_t(lower)].flags;
    if(upper>=0)hide.upperFlags=vm.states->states[size_t(upper)].flags;
    if(!visible){m.started=false;return finish(view::hiddenBy(hide));} // posed afresh when shown again
    if(weapon&&m.weaponShown!=itemKey){ // a new item in hand: its own states stopped, the torso's sent again
        if(weapon->model&&vm.stopDummy>=0)try{weapon->model->setAnimationState(vm.stopDummy,random);}catch(const std::exception&){}
        m.weaponUpper=-1;
    }
    // The arms' animation (first person only): the engine's upper machine with the first-person clips.
    if(firstPerson){
        const auto& states=*vm.states;
        if(!m.lower)m.lower.emplace(*vm.lowerStart);
        if(!m.upper)m.upper.emplace(*vm.upperStart);
        if(m.pose.bones.empty()||m.pose.bones.size()!=arms->skeleton.bones.size()){m.pose=arms->skeleton;m.sampled=false;}
        const bool driven=lower>=0||upper>=0;
        if(driven)upper=playableUpper(vm,upper,item);
        const int upperPose=playableUpper(vm,vm.standAimHub,item);
        if(upperPose>=0)m.upper->defaultState=upperPose;
        bool upperSet=false;
        if(driven){
            if(seek||!m.recorded){
                m.lower.emplace(*vm.lowerStart);m.upper.emplace(*vm.upperStart);
                if(upperPose>=0)m.upper->defaultState=upperPose;
                settle(*m.lower,lower,t-st.lowerSince,random,item,58);
                m.upper->synchronizedPhase=m.lower->phase;
                // A torso the recording does not name stands with the item in hand (not the machine's first weapon's aim).
                settle(*m.upper,upper>=0?upper:upperPose,upper>=0?t-st.upperSince:0,random,item,1);
                upperSet=true;
            }else{
                if(lower>=0&&lower!=m.recordedLower)m.lower->setCurrent(lower);
                if(upper>=0&&upper!=m.recordedUpper){m.upper->setCurrent(upper);upperSet=true;}
            }
            m.recordedLower=lower;m.recordedUpper=upper;m.gaitShown=-1;
        }else{
            // No states: stand, walk or run by his speed, as the third-person soldiers do.
            float forward=0,right=0;
            if(!soldierMotion(replay,object,t,forward,right))forward=right=0;
            if(seek)m.gait=bf::replay::GaitFilter{};
            const int gait=std::clamp(m.gait.update(int(bf::replay::gaitFor(forward,right)),t,.15),0,8);
            const bool change=seek||m.recorded||gait!=m.gaitShown; // the states looked up only then (by name, through the table)
            const int lowerState=change?gaitState(states,bf::replay::gaitLowerStates(bf::replay::Gait(gait)),item):-1;
            const int upperShown=change?playableUpper(vm,gaitState(states,bf::replay::gaitUpperStates(bf::replay::Gait(gait)),item),item):-1;
            if(seek||m.recorded){
                m.lower.emplace(*vm.lowerStart);m.upper.emplace(*vm.upperStart);
                if(upperPose>=0)m.upper->defaultState=upperPose;
                settle(*m.lower,lowerState,0,random,item,58);
                m.upper->synchronizedPhase=m.lower->phase;
                settle(*m.upper,upperShown>=0?upperShown:upperPose,0,random,item,1);
                upperSet=true;
            }else if(gait!=m.gaitShown){
                if(lowerState>=0)m.lower->setCurrent(lowerState);
                if(upperShown>=0){m.upper->setCurrent(upperShown);upperSet=true;}
            }
            m.gaitShown=gait;m.recordedLower=m.recordedUpper=-1;
        }
        m.recorded=driven;
        // What the hands do where the recording's states miss it (as the third-person soldiers, 0.22.8): a shot fires
        // (Ub_Fire<item>, lying Ub_LieFire<item>) until the burst's last shot is past; a new item in hand is raised.
        const uint32_t flags=m.lower->flags();
        const bool lying=(flags&64)!=0,crouching=(flags&32)!=0;
        const auto currentName=[&]()->std::string{return m.upper->current>=0?states.states[size_t(m.upper->current)].name:std::string();};
        if(shot&&!seek){
            const std::string fired=shotWeapon.empty()?item:(vm.weaponByLower.count(lowerCase(shotWeapon))?vm.weapons[vm.weaponByLower[lowerCase(shotWeapon)]].name:shotWeapon);
            if(!bf::replay::firingState(currentName())){
                int fire=itemState(states,view::fireStateName(lying,fired));
                if(fire<0)fire=itemState(states,view::fireStateName(lying,item));
                if(fire>=0){
                    m.upper->setCurrent(fire);
                    const auto& clips=states.states[size_t(fire)].clips;
                    const float speed=clips.size()>1?std::fabs(clips[1].speed):clips.empty()?1.f:std::fabs(clips.front().speed);
                    m.hold.shot(t,true,speed>1e-3f?1.0/double(speed):weapon->fireSeconds);
                }
            }else m.hold.shot(t,false,0);
        }else if(!seek&&!upperSet&&m.heldShown>=0&&held!=m.heldShown){
            const int raise=itemState(states,view::raiseStateName(lying,crouching,item));
            if(raise>=0)m.upper->setCurrent(raise);
        }
        m.heldShown=held;
        if(m.hold.until>=0&&!m.hold.holds(t)){m.hold.clear();m.recordedUpper=-1;m.gaitShown=-1;} // the recorded torso again next frame
        // The clocks, as advanceSoldierBodyClocks runs them for a first-person soldier: the legs' (no clip of theirs is
        // drawn), then the torso's with its first-person clips.
        if(m.lower->current>=0)m.lower->update(dt,58,random,item);
        if(m.upper->current>=0){m.upper->synchronizedPhase=m.lower->phase;m.upper->update(dt,1,random,item);}
        if(applyFirstPerson(vm,m.pose,*m.upper))m.sampled=true;
        hide.upperFlags|=m.upper->flags();hide.lowerFlags|=m.lower->flags();
        // The weapon's own states (the torso state's c_AsmWeaponState; a state with none stops it), on its skeleton.
        if(m.upper->current!=m.weaponUpper&&m.upper->current>=0){
            m.weaponUpper=m.upper->current;
            const auto& command=states.states[size_t(m.upper->current)].weaponState;
            const int target=command.empty()?-1:states.find(command);
            try{
                if(target>=0)weapon->model->setAnimationState(target,random);
                else if(vm.stopDummy>=0)weapon->model->setAnimationState(vm.stopDummy,random);
            }catch(const std::exception& e){say(vm,"[replay] viewmodel: weapon "+item+": its state "+command+" left out: "+e.what());}
        }
        weapon->model->advance(dt,random);
        // Log what the arms play, once each.
        if(m.upper->current>=0){
            const auto& state=states.states[size_t(m.upper->current)];
            const auto family=view::armsFamily(state.name,item);
            if(family!=view::Family::None){
                std::string clip=state.clips.size()>1?state.clips[1].path:std::string("no first-person clip");
                if(const auto slash=clip.find_last_of("/\\");slash!=std::string::npos)clip=clip.substr(slash+1);
                say(vm,std::string("[replay] viewmodel: ")+item+" "+view::familyName(family)+": "+state.name+" = "+clip);
            }
        }
    }else{m.lower.reset();m.upper.reset();m.recorded=false;}
    m.weaponShown=weapon?itemKey:std::string();
    hide.posed=!firstPerson||m.sampled;
    // The hip and zoom, in real time.
    m.ease.step(zoom.offset,zoom.fovModifier,realDt);
    const auto hidden=view::hiddenBy(hide);
    if(hidden!=view::Hidden::Shown)return finish(hidden);
    // The joints: the arms' skeleton hung from the eye (soldierFirstPersonRoot with the eased hand offset), the weapon
    // bound to its right hand; or the stand-in weapon at Skandia's place plus the eased hand offset.
    const Rig* armsRig=firstPerson?&vm.rigs[size_t(arms->rig)]:nullptr;
    const auto& weaponRig=vm.rigs[size_t(weapon->rig)];
    const int armsCount=armsRig?int(std::min(armsRig->jointNames.size(),size_t(std::max(maxArms,0)))):0;
    const int weaponCount=int(std::min(weaponRig.jointNames.size(),size_t(std::max(maxWeapon,0))));
    if(armsRig&&(!armsOut||armsCount<int(armsRig->jointNames.size())))return finish(view::Hidden::NoRig);
    if(!weaponOut||weaponCount<int(weaponRig.jointNames.size()))return finish(view::Hidden::NoRig);
    const bf::V3 handOffset{m.ease.offset[0],m.ease.offset[1],m.ease.offset[2]};
    float lens=0;
    if(firstPerson){
        m.pose.transform(bf::soldierFirstPersonRoot(matrix_identity_float4x4,matrix_identity_float4x4,arms->center,handOffset));
        const size_t bones=m.pose.world.size();
        for(int j=0;j<armsCount;++j)armsOut[j]=size_t(j)<bones?jointOf(m.pose.world[size_t(j)]):identityJoint;
        weapon->model->update(m.pose.world.at(size_t(arms->hand)));
        for(int j=0;j<weaponCount;++j)weaponOut[j]=jointOf(weapon->model->transforms.at(weapon->nodes[size_t(j)]));
        lens=arms->fov*m.ease.fovModifier;
        frame.arms=arms->rig;
    }else{
        const auto place=view::barePlace(m.ease.offset);
        bf::M4 at=matrix_identity_float4x4;at.columns[3]=simd::float4{place[0],place[1],place[2],1};
        for(int j=0;j<weaponCount;++j)weaponOut[j]=jointOf(simd_mul(at,weapon->bare[size_t(j)]));
        lens=view::radians(worldFov)*m.ease.fovModifier; // Skandia's viewer draws the stand-in with the world's lens
        frame.arms=-1;
    }
    for(int j=0;j<armsCount;++j)if(!finiteJoint(armsOut[j]))throw std::runtime_error("an arms joint is not a number");
    for(int j=0;j<weaponCount;++j)if(!finiteJoint(weaponOut[j]))throw std::runtime_error("a weapon joint is not a number");
    frame.weapon=weapon->rig;
    // The lens: the game's first-person FOV through the window's, then out past the near plane.
    view::NearestVisible nearest;nearest.tanHalf=std::tan(std::clamp(lens,.01f,3.f)/2);
    if(armsRig)probe(*armsRig,armsOut,armsCount,nearest);
    probe(weaponRig,weaponOut,weaponCount,nearest);
    const float across=view::fovScale(view::radians(worldFov),lens),along=view::nearScale(nearest.nearest,nearPlane>0?nearPlane:view::eyeNear);
    frame.scaleAcross=across*along;frame.scaleAlong=along;frame.fov1p=lens;frame.nearest=nearest.nearest;
    frame.shown=1;
    const std::string shownNow=soldier.name+" "+item+(firstPerson?" in first person":" alone");
    if(shownNow!=m.lastShown){
        m.lastShown=shownNow;
        say(vm,"[replay] viewmodel: "+soldier.name+" holds "+item+": "+(firstPerson?"the first-person arms and weapon":"the third-person weapon at Skandia's place")
            +" (stretched "+std::to_string(across)+" across the view, "+std::to_string(along)+" out from the eye)");
    }
    finish(view::Hidden::Shown);
    return 1;
}
}

int openbf42ReplayViewModelPose(OBRViewModels* models,const OBRReplay* replay,int32_t pid,double t,double now,float worldFov,int visible,
                                float nearPlane,OBRViewFrame* frame,OBRJointPose* arms,int maxArms,OBRJointPose* weapon,int maxWeapon){
    if(!frame)return 0;
    *frame={0,int(view::Hidden::Nobody),-1,-1,0,1,1,view::vanillaFirstPersonFov,-1,INFINITY};
    if(!models||!replay||!std::isfinite(t)||!std::isfinite(now))return 0;
    if(!std::isfinite(worldFov)||!(worldFov>1)||!(worldFov<179))worldFov=57.2958f;
    try{return poseView(*models,replay,pid,t,now,worldFov,visible!=0,nearPlane,*frame,arms,maxArms,weapon,maxWeapon);}
    catch(const std::exception& e){
        say(*models,std::string("[replay] viewmodel: a pose failed, the arms start afresh (")+e.what()+")");
        models->m=OBRViewModels::Motion{};
        frame->shown=0;frame->hidden=int(view::Hidden::NoPose);
        return 0;
    }
}
