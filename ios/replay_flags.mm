// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.9): the game's own Conquest flags (replay_flags.h), built while the models are
// (openbf42ReplayLoadModels) from the level's control point templates, as conquest_flag.cpp draws them: the pole is
// the ControlPoint's own tree, its first child an AnimatedBundle whose mesh the holding team chooses
// (ControlPoint::setTeamGeometry), skinned to its skeleton and posed by its animation state. Here the flag's skin goes
// to the GPU as a soldier's does (each vertex on its skin's bone, placed where that bone puts it at rest), and its
// bones are posed each frame by the game's clips through the bundle's own clock (src/replay_flags.hpp).
#import <Foundation/Foundation.h>
#include "replay_flags.h"
#include "replay_flags.hpp"
#include "animation_script.hpp"
#include "collision_transform.hpp"
#include "dds.hpp"
#include "menu_font.hpp"
#include "replay_statics.hpp"
#include "skeletal_animation.hpp"
#include "vehicle_model.hpp"
#include "vehicle_tracks.hpp"
#include <iostream>
#include <set>

struct OBRFlagModels {
    // A pole (rigid, skeleton -1) or a flag (skinned to the look's skeleton): one batch per texture and material state.
    struct Part {
        int skeleton=-1;
        std::vector<bf::replay::StaticBatch> batches;
        std::vector<int> textures;                     // per batch: index into textures, -1 untextured
        std::vector<bf::replay::PartLight> lights;     // per batch: how its shader lights it
        std::vector<std::vector<uint16_t>> joints;     // per batch, 4 per vertex (a flag's)
        std::vector<std::vector<float>> weights;
        std::vector<std::string> jointNames;           // the skeleton's bones, then the still joint
        std::vector<OBRJointPose> bind;                // where each joint was when the vertices were placed
    };
    struct Cloth {int part=-1;OBRFlagPlace place{};};
    struct Look {std::string name;int pole=-1,skeleton=-1,start=-1;std::string state;std::map<int,Cloth> cloths;};
    struct Skeleton {std::string path;bf::SkeletalPose bind;};
    // A clip as BoneAnimation::apply reads it, decoded once: per frame, per channel, the rotation (x, y, z, w) then
    // the translation.
    struct Clip {unsigned frames=0;std::vector<std::string> bones;std::vector<float> values;};
    struct Wave {int look=-1;bf::replay::FlagWave wave;bf::replay::FlagRandom random;bf::SkeletalPose pose;};
    std::vector<Part> parts;
    std::vector<Look> looks;
    std::vector<Skeleton> skeletons;
    bf::replay::FlagStates states;
    std::vector<Clip> clips;                                // per state of `states`
    std::map<std::pair<int,int>,std::vector<int>> clipBones; // (state, skeleton): each channel's bone, -1 none
    std::vector<bf::replay::FlagPlacement> placements;
    std::vector<int> placementLook;                         // per placement: its look, -1 none
    int firstLook=-1;
    std::vector<bf::Image> textures;
    std::vector<bf::Bytes> masks;
    std::map<uint32_t,Wave> waves;                          // per recorded flag
    std::set<std::string> said;
};

namespace {
using Batches=std::map<bf::replay::BatchKey,bf::replay::StaticBatch>;
void say(OBRFlagModels& flags,const std::string& message){ // once each: posing runs every frame
    if(flags.said.size()<64&&flags.said.insert(message).second)std::cout<<message<<std::endl;
}
float finite(float x){return std::isfinite(x)?x:0.f;}
// As replay_models.mm: DDS decoded at most largestSide; a TGA halved until it fits.
bf::Image decodeTexture(bf::Vfs& files,const std::string& path,uint32_t largestSide){
    const auto bytes=files.read(path);
    if(path.size()>=4&&bf::canonical(path.substr(path.size()-4))==".tga"){
        auto image=bf::decodeMenuTGA(bytes);
        while(image.width>largestSide&&image.width%2==0&&image.height%2==0){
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
// The batch a mesh part goes into, as the models' (replay_models.mm batchKey), with how its shader lights it.
bf::replay::BatchKey batchKey(const bf::MeshPart& part,bool twoSided){
    bf::replay::BatchKey key;key.alphaTest=part.alphaTest&&!part.texture.empty();
    key.alphaRef=part.alphaTestRef;key.twoSided=part.twoSided||twoSided;key.transparent=part.transparent;
    bf::replay::PartLight light;light.lit=part.lighting&&!part.defaultShader;light.depthWrite=part.depthWrite;
    light.diffuse={part.materialDiffuse.x,part.materialDiffuse.y,part.materialDiffuse.z};
    key.texture=bf::replay::withPartLight(part.texture,light);
    return key;
}
// A rigid mesh placed relative to the control point (world: its node's matrix, scale: its geometry's), in the
// table's handedness, as the models' addMesh.
void addRigid(Batches& batches,const bf::Mesh& mesh,const bf::M4& world,bf::V3 scale){
    float m[16];
    for(int c=0;c<4;++c)for(int r=0;r<4;++r)m[c*4+r]=world.columns[c][r]*(c<3?scale[c]:1.f);
    std::vector<bf::replay::VertexIn> vertices;
    for(const auto& part:mesh.parts){
        if(part.indices.empty()||part.vertices.empty())continue;
        vertices.clear();vertices.reserve(part.vertices.size());
        for(const auto& v:part.vertices)
            vertices.push_back({v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z,finite(v.uv.x),finite(v.uv.y)});
        bf::replay::addStaticPart(batches,batchKey(part,false),vertices,part.indices,m,bf::replay::TableFrame{0,0});
    }
}
OBRJointPose tableOf(const bf::M4& w){
    float c[16];
    for(int col=0;col<4;++col)for(int row=0;row<4;++row)c[col*4+row]=w.columns[col][row];
    return bf::replay::tableJoint(c);
}
bool finiteJoint(const OBRJointPose& j){
    return std::isfinite(j.x)&&std::isfinite(j.y)&&std::isfinite(j.z)&&std::isfinite(j.qx)&&std::isfinite(j.qy)&&
        std::isfinite(j.qz)&&std::isfinite(j.qw)&&std::isfinite(j.scale);
}

// Builds the flags from the level's control point templates.
class FlagBuilder {
    bf::Vfs& files;
    const bf::VehicleModels& all;
    OBRFlagModels& out;
    std::map<std::string,int> poleParts,clothParts,skeletonIndex,textureIndex;
public:
    FlagBuilder(bf::Vfs& f,const bf::VehicleModels& v,OBRFlagModels& o):files(f),all(v),out(o){}
    int texture(const std::string& path){
        if(path.empty())return -1;
        if(const auto known=textureIndex.find(path);known!=textureIndex.end())return known->second;
        int index=-1;
        try{
            auto image=decodeTexture(files,path,512);
            if(image.width&&image.height&&image.rgba.size()==size_t(image.width)*image.height*4){
                out.masks.push_back(bf::replay::alphaMask(image.rgba));
                out.textures.push_back(std::move(image));index=int(out.textures.size())-1;
            }
        }catch(const std::exception& e){std::cout<<"[replay] flags: texture "<<path<<": "<<e.what()<<std::endl;}
        textureIndex.emplace(path,index);
        return index;
    }
    // Batches into a part: their textures and how they are lit.
    int addPart(OBRFlagModels::Part part,Batches& batches,std::map<bf::replay::BatchKey,std::vector<bf::replay::VertexJoints>>* joints){
        for(auto& [key,batch]:batches){
            if(batch.indices.empty())continue;
            const auto [path,light]=bf::replay::splitPartLight(key.texture);
            part.textures.push_back(texture(path));
            part.lights.push_back(light);
            if(joints){
                const auto& list=(*joints)[key];
                std::vector<uint16_t> j;std::vector<float> w;j.reserve(list.size()*4);w.reserve(list.size()*4);
                for(const auto& v:list)for(int k=0;k<4;++k){j.push_back(v.joint[size_t(k)]);w.push_back(v.weight[size_t(k)]);}
                part.joints.push_back(std::move(j));part.weights.push_back(std::move(w));
            }
            part.batches.push_back(std::move(batch));
        }
        if(part.batches.empty())return -1;
        out.parts.push_back(std::move(part));
        return int(out.parts.size())-1;
    }
    int skeleton(const std::string& path){
        if(const auto known=skeletonIndex.find(path);known!=skeletonIndex.end())return known->second;
        int index=-1;
        try{
            OBRFlagModels::Skeleton s;s.path=path;s.bind=bf::decodeSkeleton(files.read(path)); // its world at rest, computed
            out.skeletons.push_back(std::move(s));index=int(out.skeletons.size())-1;
        }catch(const std::exception& e){std::cout<<"[replay] flags: the skeleton "<<path<<" could not be read: "<<e.what()<<std::endl;}
        skeletonIndex.emplace(path,index);
        return index;
    }
    // The pole: every node with a mesh but the flag and what hangs from it, placed on the control point.
    int pole(const bf::VehicleModel& model,int flagNode){
        auto underFlag=[&](size_t n){
            for(int at=int(n);at>=0;at=model.nodes[size_t(at)].parent)if(at==flagNode)return true;
            return false;
        };
        std::string signature;
        std::vector<size_t> nodes;
        for(size_t n=0;n<model.nodes.size();++n){
            const auto& node=model.nodes[n];
            if(node.mesh.empty()||!node.initiallyVisible()||underFlag(n))continue;
            if(node.type=="animatedbundle"){std::cout<<"[replay] flags: "<<model.name<<": "<<node.name<<" (another animated bundle) left out"<<std::endl;continue;}
            if(!all.meshes.count(node.mesh))continue;
            nodes.push_back(n);
            char place[320];
            std::snprintf(place,sizeof place,"|%g %g %g %g %g %g %g %g %g %g %g %g %g %g %g",node.model.columns[0].x,node.model.columns[0].y,node.model.columns[0].z,
                          node.model.columns[1].x,node.model.columns[1].y,node.model.columns[1].z,node.model.columns[2].x,node.model.columns[2].y,node.model.columns[2].z,
                          node.model.columns[3].x,node.model.columns[3].y,node.model.columns[3].z,node.meshScale.x,node.meshScale.y,node.meshScale.z);
            signature+=node.mesh+place;
        }
        if(nodes.empty())return -1;
        if(const auto known=poleParts.find(signature);known!=poleParts.end())return known->second;
        Batches batches;
        for(const size_t n:nodes){const auto& node=model.nodes[n];addRigid(batches,all.meshes.at(node.mesh),node.model,node.meshScale);}
        const int part=addPart({},batches,nullptr);
        poleParts.emplace(signature,part);
        return part;
    }
    // A team's flag: its mesh skinned to the skeleton (an animated mesh), or the mesh as it is (a StandardMesh, which
    // the game draws unskinned: AnimatedBundle::setGeometry keeps its skeleton only for an animated one).
    int cloth(const bf::VehicleNode& geometry,int skeletonAt){
        const auto found=all.meshes.find(geometry.mesh);
        if(found==all.meshes.end())throw std::runtime_error("its mesh "+geometry.mesh+" was not read");
        const bf::Mesh& mesh=found->second;
        const bool skinned=!geometry.standardGeometryFile&&!geometry.animatedSkin.empty()&&skeletonAt>=0;
        const std::string key=geometry.mesh+"|"+(skinned?geometry.animatedSkin+"|"+out.skeletons[size_t(skeletonAt)].path:std::string("rigid"));
        if(const auto known=clothParts.find(key);known!=clothParts.end())return known->second;
        Batches batches;
        int part=-1;
        if(!skinned){
            addRigid(batches,mesh,matrix_identity_float4x4,bf::V3{1,1,1});
            part=addPart({},batches,nullptr);
        }else{
            const auto skin=bf::decodeTrackSkin(files.read(geometry.animatedSkin));
            const auto& bind=out.skeletons[size_t(skeletonAt)].bind;
            const auto matches=bf::matchTrackSkin(mesh,skin);
            // SkinnedMesh: each skin bone by name on the skeleton.
            std::vector<int> bones;
            for(const auto& name:skin.boneNames){
                const int b=bind.find(name);
                if(b<0)throw std::runtime_error("its skin's bone "+name+" is not on the skeleton");
                bones.push_back(b);
            }
            const int still=int(bind.bones.size());
            OBRFlagModels::Part made;made.skeleton=skeletonAt;
            for(size_t j=0;j<=size_t(still);++j)made.jointNames.push_back("j"+std::to_string(j));
            for(const auto& w:bind.world)made.bind.push_back(tableOf(w));
            made.bind.push_back(OBRJointPose{0,0,0,0,0,0,1,1});
            // Each vertex on its skin's bones (SkinnedMesh::update: the weighted sum of each bone's world times the
            // vertex's place on it; one bone moves it whole), placed where they put it at rest, so the GPU's
            // joint x inverse bind gives the same place for any pose. A vertex its skin does not reach keeps its
            // place, on the still joint. The normals stay the mesh's (the game's skin moves positions only), turned
            // with their bone on the GPU. The flag is drawn from both sides (its shader is two-sided).
            std::map<bf::replay::BatchKey,std::vector<bf::replay::VertexJoints>> joints;
            size_t reached=0,missed=0;
            for(size_t p=0;p<mesh.parts.size();++p){
                const auto& source=mesh.parts[p];
                if(source.indices.empty()||source.vertices.empty())continue;
                const auto key=batchKey(source,true);
                auto& batch=batches[key];batch.key=key;
                auto& list=joints[key];
                const auto base=uint32_t(batch.positions.size()/3);
                for(size_t v=0;v<source.vertices.size();++v){
                    const auto& vertex=source.vertices[v];
                    bf::V3 at=vertex.position;
                    std::vector<std::pair<int,float>> influences;
                    const int match=p<matches.size()&&v<matches[p].size()?matches[p][v]:-1;
                    if(match>=0&&size_t(match)<skin.vertices.size()&&!skin.vertices[size_t(match)].influences.empty()){
                        const auto& hung=skin.vertices[size_t(match)].influences;
                        at=bf::V3{0,0,0};
                        for(const auto& i:hung){
                            const int b=bones.at(i.bone);
                            const float w=hung.size()==1?1.f:i.weight;
                            at+=bf::originalTransformPoint(bind.world.at(size_t(b)),i.local)*w;
                            influences.push_back({b,w});
                        }
                        ++reached;
                    }else ++missed;
                    list.push_back(bf::replay::vertexJoints(influences,still));
                    batch.positions.insert(batch.positions.end(),{at.x,at.y,-at.z});
                    batch.normals.insert(batch.normals.end(),{vertex.normal.x,vertex.normal.y,-vertex.normal.z});
                    batch.uvs.insert(batch.uvs.end(),{finite(vertex.uv.x),finite(vertex.uv.y)});
                }
                // z turned round mirrors the mesh: each triangle's order turns round with it.
                const size_t count=source.vertices.size();
                for(size_t t=0;t+2<source.indices.size();t+=3){
                    const uint32_t i0=source.indices[t],i1=source.indices[t+1],i2=source.indices[t+2];
                    if(i0>=count||i1>=count||i2>=count)continue;
                    batch.indices.insert(batch.indices.end(),{base+i0,base+i2,base+i1});
                }
            }
            if(!reached)throw std::runtime_error("its skin reaches none of its vertices");
            if(missed)std::cout<<"[replay] flags: "<<geometry.mesh<<": "<<missed<<" vertices its skin does not reach stay put"<<std::endl;
            part=addPart(std::move(made),batches,&joints);
        }
        clothParts.emplace(key,part);
        return part;
    }
};

// The flag's states from the game's table: those the looks start in and what they lead to (idles, return and done
// states), numbered among themselves. False when a look's state is not in the table.
bool statesFrom(const bf::AnimationStates& table,OBRFlagModels& flags){
    std::map<int,int> index;std::vector<int> order;
    auto add=[&](int s){
        if(s<0||size_t(s)>=table.states.size())return -1;
        if(const auto found=index.find(s);found!=index.end())return found->second;
        index[s]=int(order.size());order.push_back(s);return int(order.size())-1;
    };
    for(auto& look:flags.looks){
        if(look.state.empty())continue;
        const int s=table.find(look.state);
        if(s<0)return false;
        add(s);
    }
    for(size_t i=0;i<order.size();++i){ // order grows as it is walked
        const auto& s=table.states[size_t(order[i])];
        for(const int idle:s.idleStates)add(idle);
        if(s.returnState>=0&&s.returnState!=65535)add(s.returnState);
        if(s.doneState>=0&&s.doneState!=65535)add(s.doneState);
    }
    bf::replay::FlagStates out;
    for(const int id:order){
        const auto& s=table.states[size_t(id)];
        bf::replay::FlagState f;f.name=s.name;
        if(!s.clips.empty()&&s.clips.front().present){f.clip=s.clips.front().path;f.speed=s.clips.front().speed;f.loop=s.clips.front().loop;}
        f.morph=s.morph;f.randomStart=s.randomizeLoop;
        for(const int idle:s.idleStates)if(index.count(idle))f.idles.push_back(index[idle]);
        f.returns=s.returnState>=0&&s.returnState!=65535&&index.count(s.returnState)?index[s.returnState]:-1;
        f.done=s.doneState==65535?bf::replay::doneDefault:s.doneState>=0&&index.count(s.doneState)?index[s.doneState]:-2;
        out.states.push_back(std::move(f));
    }
    for(auto& look:flags.looks)look.start=look.state.empty()?-1:index[table.find(look.state)];
    flags.states=std::move(out);
    return true;
}

// Each state's clip, decoded once; a clip that cannot be read leaves its state without one (as the game's table
// leaves out a missing file), so the clock passes on through it.
void readClips(bf::Vfs& files,OBRFlagModels& flags){
    flags.clips.assign(flags.states.states.size(),{});
    for(size_t i=0;i<flags.states.states.size();++i){
        auto& state=flags.states.states[i];
        if(state.clip.empty())continue;
        try{
            auto path=bf::canonical(state.clip);
            if(path.size()<4||path.compare(path.size()-4,4,".baf")!=0)path+=".baf";
            const auto animation=bf::decodeBoneAnimation(files.read(path));
            auto& clip=flags.clips[i];
            const size_t channels=animation.channels.size();
            for(const auto& c:animation.channels)clip.bones.push_back(c.bone);
            clip.values.resize(size_t(animation.frameCount)*channels*7);
            for(unsigned f=0;f<animation.frameCount;++f)for(size_t c=0;c<channels;++c)for(unsigned k=0;k<7;++k)
                clip.values[(size_t(f)*channels+c)*7+k]=animation.value(c,f,k);
            clip.frames=animation.frameCount;
        }catch(const std::exception& e){
            std::cout<<"[replay] flags: the clip "<<state.clip<<" could not be read ("<<e.what()<<"); "<<state.name<<" passes on"<<std::endl;
            state.clip.clear();flags.clips[i]=OBRFlagModels::Clip{};
        }
    }
}

// BoneAnimation::apply on a decoded clip (as replay_models.mm applyClip): the same frames, interpolation and weight,
// with the engine's own quaternion functions.
void applyClip(OBRFlagModels& flags,int state,int skeleton,bf::SkeletalPose& pose,float phase,float weight,bool loop){
    const auto& clip=flags.clips.at(size_t(state));
    if(!clip.frames||clip.bones.empty())return;
    if(!std::isfinite(phase)||!std::isfinite(weight))throw std::runtime_error("Nonfinite bone animation phase or weight");
    auto& bones=flags.clipBones[{state,skeleton}];
    if(bones.size()!=clip.bones.size()){bones.clear();for(const auto& name:clip.bones)bones.push_back(pose.find(name));}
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
    auto interpolate=[](bf::V3 a,bf::V3 b,float t){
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

bool recordingHasFlags(const OBRReplay* replay){
    if(!replay)return false;
    OBRFlag some[4];
    const double end=openbf42ReplayDuration(replay);
    for(const double t:{end,end/2,0.0})if(openbf42ReplayFlags(replay,t,some,4)>0)return true;
    return false;
}
}

OBRFlagModels* obr::buildFlags(bf::Vfs& files,const OBRReplay* replay,const std::function<const bf::VehicleModels*(std::string&)>& controlPoints,
                               const bf::AnimationStates* known){
    if(!recordingHasFlags(replay))return nullptr;
    std::string folder;
    const auto* all=controlPoints(folder);
    if(!all){std::cout<<"[replay] flags: the level's control points could not be read (see the vehicles' line); the 0.22.8 pole and cloth"<<std::endl;return nullptr;}
    if(all->controlPoints.empty()){std::cout<<"[replay] flags: the level declares no control point template; the 0.22.8 pole and cloth"<<std::endl;return nullptr;}
    auto flags=std::make_unique<OBRFlagModels>();
    FlagBuilder builder(files,*all,*flags);
    std::map<std::string,int> lookOf;
    std::vector<std::string> broken;
    for(const auto& [name,render]:all->controlPoints){ // conquest_flag.cpp, one template at a time
        try{
            const auto& model=render.model;
            if(model.nodes.empty())throw std::runtime_error("no nodes");
            OBRFlagModels::Look look;look.name=name;
            // ControlPoint::setTeamGeometry replaces only its first child, and only an AnimatedBundle's mesh; any
            // other first child stays as it is, part of the pole.
            const bool animated=model.nodes.size()>1&&model.nodes[1].type=="animatedbundle";
            look.pole=builder.pole(model,animated?1:-1);
            if(animated){
                const auto& flag=model.nodes[1];
                const auto skeleton=flag.properties.find("createskeleton"),state=flag.properties.find("setanimationstate");
                if(skeleton==flag.properties.end())throw std::runtime_error("its flag "+flag.name+" has no skeleton");
                look.skeleton=builder.skeleton(bf::canonical(skeleton->second));
                if(look.skeleton<0)throw std::runtime_error("its flag's skeleton could not be read");
                if(state!=flag.properties.end())look.state=state->second;
                // Where the flag hangs on the pole (node 1's place on the control point, 0/8.2/0 in the retail files).
                const auto at=tableOf(flag.model);
                for(const auto& [team,geometry]:render.teamGeometry){
                    if(geometry.mesh.empty())continue; // setGeometry(""): that team shows no flag
                    OBRFlagModels::Cloth cloth;
                    cloth.part=builder.cloth(geometry,look.skeleton);
                    if(cloth.part<0)throw std::runtime_error("team "+std::to_string(team)+"'s flag "+geometry.mesh+" has nothing to draw");
                    cloth.place={at.x,at.y,at.z,at.qx,at.qy,at.qz,at.qw,geometry.meshScale.x*at.scale,geometry.meshScale.y*at.scale,geometry.meshScale.z*at.scale};
                    look.cloths[team]=cloth;
                }
            }
            if(look.pole<0&&look.cloths.empty())throw std::runtime_error("nothing to draw");
            lookOf[name]=int(flags->looks.size());
            flags->looks.push_back(std::move(look));
        }catch(const std::exception& e){broken.push_back(name+" ("+e.what()+")");}
    }
    for(const auto& why:broken)std::cout<<"[replay] flags: the template "<<why<<" is left out"<<std::endl;
    if(flags->looks.empty()){std::cout<<"[replay] flags: no control point template could be built; the 0.22.8 pole and cloth"<<std::endl;return nullptr;}

    // The flag's states: the soldiers' table when it has them, else the game's script, else the retail values.
    std::string from;
    if(known&&statesFrom(*known,*flags))from="the game's table";
    else{
        try{
            const auto table=bf::loadArmedAnimations(files);
            if(statesFrom(table.definitions,*flags))from="the game's table (read for the flags)";
        }catch(const std::exception& e){std::cout<<"[replay] flags: the animation states could not be read: "<<e.what()<<std::endl;}
    }
    if(from.empty()){
        flags->states=bf::replay::defaultFlagStates();
        for(auto& look:flags->looks)look.start=look.state.empty()?-1:0;
        from="the retail values (FlagBlow not in this install's table)";
    }
    readClips(files,*flags);

    // Where the level places each template: the mode's ControlPoints.con, else Conquest's.
    std::string placedFrom;
    for(const auto& mode:{folder,std::string("conquest")}){
        const auto path=bf::canonical(files.levelPrefix()+"/"+mode+"/controlpoints.con");
        if(!files.contains(path))continue;
        try{flags->placements=bf::replay::controlPointPlacements(files.text(path));placedFrom=path;break;}
        catch(const std::exception&){}
    }
    for(const auto& p:flags->placements){
        const auto found=lookOf.find(p.name);
        flags->placementLook.push_back(found!=lookOf.end()?found->second:-1);
        if(flags->firstLook<0&&found!=lookOf.end())flags->firstLook=found->second;
    }
    if(flags->firstLook<0)flags->firstLook=0;

    size_t triangles=0,skinned=0;
    for(const auto& part:flags->parts){
        for(const auto& b:part.batches)triangles+=b.indices.size()/3;
        if(part.skeleton>=0)++skinned;
    }
    std::string waves;
    for(const auto& s:flags->states.states)waves+=(waves.empty()?"":", ")+s.name+(s.clip.empty()?" (no clip)":"")+(s.loop?"":" once");
    std::cout<<"[replay] flags: "<<flags->looks.size()<<" templates ("<<flags->parts.size()<<" parts, "<<skinned<<" skinned flags, "<<triangles
        <<" triangles, "<<flags->textures.size()<<" textures), "<<flags->placements.size()<<" placed by "<<(placedFrom.empty()?"no ControlPoints.con":placedFrom)
        <<"; first "<<flags->looks[size_t(flags->firstLook)].name<<"; waving by "<<waves<<" from "<<from<<std::endl;
    return flags.release();
}
void obr::freeFlags(OBRFlagModels* flags){delete flags;}

static const OBRFlagModels::Part* flagPart(const OBRFlagModels* flags,int part){
    return flags&&part>=0&&part<int(flags->parts.size())?&flags->parts[size_t(part)]:nullptr;
}
static const bf::replay::StaticBatch* flagBatch(const OBRFlagModels* flags,int part,int batch){
    const auto* p=flagPart(flags,part);
    return p&&batch>=0&&batch<int(p->batches.size())?&p->batches[size_t(batch)]:nullptr;
}
int openbf42ReplayFlagLookCount(const OBRFlagModels* flags){return flags?int(flags->looks.size()):0;}
int openbf42ReplayFlagLookAt(const OBRFlagModels* flags,float x,float,float z){
    if(!flags||flags->looks.empty())return -1;
    const int at=bf::replay::placementAt(flags->placements,x,z,bf::replay::flagPlacementReach,[&](const bf::replay::FlagPlacement& p){
        return flags->placementLook[size_t(&p-flags->placements.data())]>=0;
    });
    return at>=0?flags->placementLook[size_t(at)]:flags->firstLook;
}
const char* openbf42ReplayFlagLookName(const OBRFlagModels* flags,int look){
    return flags&&look>=0&&look<int(flags->looks.size())?flags->looks[size_t(look)].name.c_str():"";
}
int openbf42ReplayFlagLookPole(const OBRFlagModels* flags,int look){
    return flags&&look>=0&&look<int(flags->looks.size())?flags->looks[size_t(look)].pole:-1;
}
int openbf42ReplayFlagLookCloth(const OBRFlagModels* flags,int look,int team,OBRFlagPlace* place){
    if(!flags||look<0||look>=int(flags->looks.size()))return -1;
    const auto& cloths=flags->looks[size_t(look)].cloths;
    std::map<int,int> parts;
    for(const auto& [t,c]:cloths)parts[t]=c.part;
    const int part=bf::replay::clothForTeam(parts,team);
    if(part>=0&&place)*place=cloths.at(team).place;
    return part;
}
int openbf42ReplayFlagPartCount(const OBRFlagModels* flags){return flags?int(flags->parts.size()):0;}
int openbf42ReplayFlagPartBatchCount(const OBRFlagModels* flags,int part){const auto* p=flagPart(flags,part);return p?int(p->batches.size()):0;}
void openbf42ReplayFlagPartBatchInfo(const OBRFlagModels* flags,int part,int batch,OBRBatchInfo* info){
    const auto* b=flagBatch(flags,part,batch);
    if(!b||!info)return;
    *info={uint32_t(b->positions.size()/3),uint32_t(b->indices.size()),flagPart(flags,part)->textures[size_t(batch)],
        b->key.alphaTest?1:0,b->key.twoSided?1:0,b->key.transparent?1:0,b->key.alphaRef};
}
void openbf42ReplayFlagPartBatchLight(const OBRFlagModels* flags,int part,int batch,OBRBatchLight* light){
    if(!light)return;
    *light={1,1,1,1,1};
    const auto* p=flagPart(flags,part);
    if(!p||batch<0||batch>=int(p->lights.size()))return;
    const auto& l=p->lights[size_t(batch)];
    *light={l.lit?1:0,l.depthWrite?1:0,l.diffuse[0],l.diffuse[1],l.diffuse[2]};
}
const float* openbf42ReplayFlagPartBatchPositions(const OBRFlagModels* flags,int part,int batch){const auto* b=flagBatch(flags,part,batch);return b?b->positions.data():nullptr;}
const float* openbf42ReplayFlagPartBatchNormals(const OBRFlagModels* flags,int part,int batch){const auto* b=flagBatch(flags,part,batch);return b?b->normals.data():nullptr;}
const float* openbf42ReplayFlagPartBatchUVs(const OBRFlagModels* flags,int part,int batch){const auto* b=flagBatch(flags,part,batch);return b?b->uvs.data():nullptr;}
const uint32_t* openbf42ReplayFlagPartBatchIndices(const OBRFlagModels* flags,int part,int batch){const auto* b=flagBatch(flags,part,batch);return b?b->indices.data():nullptr;}
int openbf42ReplayFlagPartJointCount(const OBRFlagModels* flags,int part){const auto* p=flagPart(flags,part);return p?int(p->jointNames.size()):0;}
const char* openbf42ReplayFlagPartJointName(const OBRFlagModels* flags,int part,int joint){
    const auto* p=flagPart(flags,part);
    return p&&joint>=0&&joint<int(p->jointNames.size())?p->jointNames[size_t(joint)].c_str():"";
}
void openbf42ReplayFlagPartJointInfo(const OBRFlagModels* flags,int part,int joint,OBRJointPose* bind,OBRJointPose* rest){
    const auto* p=flagPart(flags,part);
    if(!p||joint<0||joint>=int(p->bind.size()))return;
    if(bind)*bind=p->bind[size_t(joint)];
    if(rest)*rest=p->bind[size_t(joint)]; // shown until the first pose: the skeleton at rest
}
const uint16_t* openbf42ReplayFlagPartBatchJoints(const OBRFlagModels* flags,int part,int batch){
    const auto* p=flagPart(flags,part);
    return p&&batch>=0&&batch<int(p->joints.size())&&!p->joints[size_t(batch)].empty()?p->joints[size_t(batch)].data():nullptr;
}
const float* openbf42ReplayFlagPartBatchWeights(const OBRFlagModels* flags,int part,int batch){
    const auto* p=flagPart(flags,part);
    return p&&batch>=0&&batch<int(p->weights.size())&&!p->weights[size_t(batch)].empty()?p->weights[size_t(batch)].data():nullptr;
}
int openbf42ReplayFlagTextureCount(const OBRFlagModels* flags){return flags?int(flags->textures.size()):0;}
const uint8_t* openbf42ReplayFlagTexture(const OBRFlagModels* flags,int texture,uint32_t* width,uint32_t* height){
    if(!flags||texture<0||texture>=int(flags->textures.size()))return nullptr;
    const auto& image=flags->textures[size_t(texture)];
    if(image.rgba.empty())return nullptr;
    if(width)*width=image.width;
    if(height)*height=image.height;
    return image.rgba.data();
}
const uint8_t* openbf42ReplayFlagTextureMask(const OBRFlagModels* flags,int texture,uint32_t* width,uint32_t* height){
    if(!flags||texture<0||texture>=int(flags->masks.size())||flags->masks[size_t(texture)].empty())return nullptr;
    const auto& image=flags->textures[size_t(texture)];
    if(width)*width=image.width;
    if(height)*height=image.height;
    return flags->masks[size_t(texture)].data();
}
void openbf42ReplayFlagsReleaseGeometry(OBRFlagModels* flags){
    if(!flags)return;
    for(auto& part:flags->parts){
        std::vector<bf::replay::StaticBatch>().swap(part.batches);
        std::vector<std::vector<uint16_t>>().swap(part.joints);std::vector<std::vector<float>>().swap(part.weights);
    }
    for(auto& image:flags->textures)bf::Bytes().swap(image.rgba);
    std::vector<bf::Bytes>().swap(flags->masks);
}

int openbf42ReplayFlagPose(OBRFlagModels* flags,uint32_t id,int look,float seconds,OBRJointPose* out,int max){
    if(!flags||!out||max<=0||look<0||look>=int(flags->looks.size()))return 0;
    const auto& l=flags->looks[size_t(look)];
    if(l.skeleton<0)return 0;
    const auto& bind=flags->skeletons[size_t(l.skeleton)].bind;
    const int count=int(std::min(bind.bones.size()+1,size_t(max)));
    auto& w=flags->waves[id];
    if(w.look!=look){ // a new flag, or another template on this one: from the skeleton's rest, on its own clock
        w=OBRFlagModels::Wave{};w.look=look;w.pose=bind;w.random.seed=bf::replay::flagSeed(id);
        if(l.start>=0)w.wave.reset(l.start);
    }
    try{
        if(l.start>=0){
            // ConquestFlagModel::updateVisual: the clock, then its clips on the pose the skeleton kept.
            w.wave.advance(flags->states,std::isfinite(seconds)?std::clamp(seconds,0.f,.25f):0.f,w.random);
            bf::replay::FlagSample samples[2];
            const int n=w.wave.samples(flags->states,samples);
            for(int i=0;i<n;++i)applyClip(*flags,samples[i].state,l.skeleton,w.pose,samples[i].phase,samples[i].weight,samples[i].loop);
        }else say(*flags,"[replay] flags: "+l.name+" names no animation state it can play; its flag hangs still");
        w.pose.transform();
        for(int j=0;j<count;++j){
            out[j]=size_t(j)<bind.bones.size()?tableOf(w.pose.world.at(size_t(j))):OBRJointPose{0,0,0,0,0,0,1,1};
            if(!finiteJoint(out[j]))throw std::runtime_error("a joint is not a number");
        }
        return count;
    }catch(const std::exception& e){
        say(*flags,std::string("[replay] flags: a pose failed, the flag starts over (")+e.what()+")");
        flags->waves.erase(id);
    }
    for(int j=0;j<count;++j)out[j]=size_t(j)<bind.bones.size()?tableOf(bind.world.at(size_t(j))):OBRJointPose{0,0,0,0,0,0,1,1};
    return count;
}
