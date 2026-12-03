// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_tracks.hpp"
#include "frame_share.hpp"
#include "binary.hpp"
#include <algorithm>
#include <array>
#include <sstream>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
V3 readVector(Reader& r){const float x=r.f32(),y=r.f32(),z=r.f32();return {x,y,z};}
std::string boneName(Reader& r) {
    const size_t n=r.u16();demand(n>0&&n<=256,"Invalid animation bone name length");r.need(n);
    std::string name(r.bytes.begin()+r.p,r.bytes.begin()+r.p+n);r.p+=n;
    demand(name.back()=='\0',"Animation bone name is not terminated");name.pop_back();
    demand(name.find('\0')==std::string::npos,"Embedded animation bone name terminator");
    while(!name.empty()&&name.back()==' ')name.pop_back();return canonical(name);
}
unsigned vertexHash(V3 p) {
    // VertexHashTable::hashValue 0x85d6b0: fmuls 10, fctiwz, sum, &4095.
    std::array<int32_t,3> q{};
    for(unsigned i=0;i<3;++i){float v=p[i]*10.f;demand(std::isfinite(v)&&double(v)>=INT32_MIN&&double(v)<2147483648.,"Track vertex hash out of range");q[i]=int32_t(v);}
    return unsigned(uint32_t(q[0])+uint32_t(q[1])+uint32_t(q[2]))&4095u;
}
V2 speed(const VehicleNode& node) {
    auto it=node.properties.find("setanimatedtexturespeed");if(it==node.properties.end())return {0,0};
    auto text=it->second;std::replace(text.begin(),text.end(),'/',' ');std::istringstream in(text);float x,y;std::string rest;
    demand(bool(in>>x>>y)&&!(in>>rest)&&std::isfinite(x)&&std::isfinite(y),"Invalid animated texture speed");return {x,y};
}
}
std::vector<TrackBone> decodeTrackSkeleton(const Bytes& bytes) {
    Reader r{bytes};demand(r.u32()==1,"Track skeleton requires recovered matrix version 1");const auto count=r.count(32767);
    demand(count>0,"Empty track skeleton");std::vector<TrackBone> out;out.reserve(count);
    for(uint32_t i=0;i<count;++i) {
        TrackBone bone;bone.name=boneName(r);demand(r.u16()==0xffff,"Track skeleton contains an unrecovered parented bone");
        // Skeleton::Skeleton 0x3b7b4c loads twelve little-endian floats and
        // transposes the serialized 3x4 rows to its native matrix layout.
        for(unsigned row=0;row<3;++row)for(unsigned col=0;col<4;++col) {
            float value=r.f32();if(col==3)bone.translation[row]=value;
            else demand(value==(row==col?1.f:0.f),"Track skeleton contains an unrecovered rotating bone");
        }
        for(const auto& old:out)demand(old.name!=bone.name,"Duplicate track skeleton bone");out.push_back(std::move(bone));
    }
    demand(r.p==bytes.size(),"Trailing track skeleton data");return out;
}
TrackSkin decodeTrackSkin(const Bytes& bytes) {
    Reader r{bytes};const auto version=r.u32();demand(version==1||version==2,"Unsupported skin version");const auto count=r.count(32767);
    TrackSkin out;out.vertices.reserve(count);
    for(uint32_t i=0;i<count;++i) {
        TrackSkinVertex vertex;vertex.position=readVector(r);const auto countInfluences=r.u8();demand(countInfluences>0,"Skin vertex has no bone");
        std::vector<TrackInfluence> discarded;
        bool full=false;
        for(unsigned j=0;j<countInfluences;++j) {
            TrackInfluence influence;influence.bone=r.u16();influence.weight=r.f32();influence.local=readVector(r);
            if(full)continue;
            // Skin constructor 0x3bbc74..0x3bbe84 retains >=.01 in descending
            // weight order, stops collecting after four, then keeps two.
            if(influence.weight>=.01f) {
                auto at=std::find_if(vertex.influences.begin(),vertex.influences.end(),[&](const auto& old){return old.weight<influence.weight;});
                vertex.influences.insert(at,influence);full=vertex.influences.size()>3;
            }else discarded.push_back(influence);
        }
        if(vertex.influences.empty()) {
            for(auto influence:discarded){influence.weight=1.f/float(countInfluences);vertex.influences.push_back(influence);if(vertex.influences.size()>3)break;}
        }
        if(vertex.influences.size()>2){vertex.influences.resize(2);vertex.influences[0].weight=1.f-vertex.influences[1].weight;}
        out.vertices.push_back(std::move(vertex));
    }
    const auto bones=r.u16();for(unsigned i=0;i<bones;++i)out.boneNames.push_back(boneName(r));
    demand(r.p==bytes.size(),"Trailing track skin data");
    for(const auto& vertex:out.vertices)for(const auto& influence:vertex.influences)demand(influence.bone<out.boneNames.size(),"Skin bone index out of range");
    return out;
}
std::vector<std::vector<int>> matchTrackSkin(const Mesh& mesh,const TrackSkin& skin) {
    std::array<std::vector<int>,4096> buckets;
    for(size_t i=0;i<skin.vertices.size();++i)buckets[vertexHash(skin.vertices[i].position)].push_back(int(i));
    std::vector<std::vector<int>> out;
    for(const auto& part:mesh.parts) {
        out.emplace_back();auto& matches=out.back();matches.reserve(part.vertices.size());
        for(const auto& vertex:part.vertices) {
            const auto h=vertexHash(vertex.position);int match=-1;
            for(const unsigned bucket:{h,(h+4095u)&4095u,(h+1u)&4095u}) {
                for(int candidate:buckets[bucket]) {
                    auto d=vertex.position-skin.vertices[size_t(candidate)].position;
                    // 0x81b250: y*y then fmadd(x,x,...) then fmadd(z,z,...).
                    float squared=std::fma(d.z,d.z,std::fma(d.x,d.x,d.y*d.y));
                    if(squared<0x1.5798ecp-27f){match=candidate;break;} // bits 0x322bcc76.
                }
                if(match>=0)break;
            }
            matches.push_back(match);
        }
    }
    return out;
}
VehicleTrackMesh::VehicleTrackMesh(Vfs& assets,const VehicleModel& model,size_t index,const Mesh& source):node(index),mesh(source) {
    const auto& n=model.nodes.at(node);demand(n.type=="animatedbundle"&&!n.animatedSkin.empty(),"Expected an authored AnimatedBundle track mesh");
    demand(n.properties.count("createskeleton")!=0,"Track has no authored skeleton");
    demand(!n.properties.count("setanimationstate")&&!n.properties.count("addskeletonik")&&!n.properties.count("useskeletonpartasmain"),"Unsupported state-machine or IK track path");
    bones=decodeTrackSkeleton(assets.read(canonical(n.properties.at("createskeleton"))));skin=decodeTrackSkin(assets.read(n.animatedSkin));textureSpeed=speed(n);
    // 0xc6aa4..0xc6abc skips every child override on a count mismatch.
    // Skinning still transforms the authored skeleton and the texture scrolls.
    if(n.animationBoneNodes.size()==bones.size()) {
        for(size_t child:n.animationBoneNodes)demand(child<model.nodes.size()&&model.nodes[child].parent==int(node),"Track bone is not a direct child");
        children=n.animationBoneNodes;
    }
    for(auto& vertex:skin.vertices)for(auto& influence:vertex.influences) {
        const auto& name=skin.boneNames.at(influence.bone);auto found=std::find_if(bones.begin(),bones.end(),[&](const auto& b){return b.name==name;});
        demand(found!=bones.end(),"Track skin bone is missing from skeleton");influence.bone=uint16_t(found-bones.begin());
    }
    matches=matchTrackSkin(mesh,skin);
    for(size_t p=0;p<mesh.parts.size();++p) {
        baseUv.emplace_back();for(size_t v=0;v<mesh.parts[p].vertices.size();++v) {
            if(matches[p][v]>=0)++matchedVertices;else ++unmatchedVertices;
            baseUv.back().push_back(mesh.parts[p].vertices[v].uv);
        }
    }
    demand(matchedVertices>0,"No track skin vertices matched original geometry");updatePose(model);
}
void VehicleTrackMesh::updatePose(const VehicleModel& model) {
    updatePose([&](size_t child){return model.nodes.at(child).relative;});
}
void VehicleTrackMesh::updatePose(const LocalTransform& local) {
    // AnimatedBundle::updateAnimations 0xc6b4c..0xc6bf8 explicitly replaces
    // the wheel basis with identity. useAsBone/origin offsets affect authored
    // skeleton/skin construction, not this runtime child-translation copy.
    for(size_t i=0;i<children.size();++i)bones[i].translation=local(children[i]).columns[3].xyz;
    for(size_t p=0;p<mesh.parts.size();++p)for(size_t v=0;v<mesh.parts[p].vertices.size();++v) {
        const int match=matches[p][v];if(match<0)continue;
        const auto& influences=skin.vertices[size_t(match)].influences;V3 position={0,0,0};
        if(influences.size()==1)position=influences[0].local+bones[influences[0].bone].translation;
        else for(auto i=influences.rbegin();i!=influences.rend();++i) {
            const auto value=i->local+bones[i->bone].translation;
            for(unsigned axis=0;axis<3;++axis)position[axis]=std::fma(value[axis],i->weight,position[axis]);
        }
        mesh.parts[p].vertices[v].position=position;
    }
}
void VehicleTrackMesh::update(const VehicleModel& model,float differentialRpm,float ratio) {
    update([&](size_t child){return model.nodes.at(child).relative;},differentialRpm,ratio);
}
void advanceAnimatedTextureOffset(V2& offset,V2 speed,float differentialRpm,float ratio) {
    demand(std::isfinite(differentialRpm)&&std::isfinite(ratio),"Nonfinite track engine state");
    // 0xc6a14 fmuls, then 0xc6a2c/4c fmadds. No dt, modulo, speed clamp.
    const float engineSpeed=frameStep(differentialRpm*ratio);
    offset.x=std::fma(engineSpeed,speed.x,offset.x);
    offset.y=std::fma(engineSpeed,speed.y,offset.y);
}
void VehicleTrackMesh::update(const LocalTransform& local,float differentialRpm,float ratio) {
    advanceAnimatedTextureOffset(textureOffset,textureSpeed,differentialRpm,ratio);
    updatePose(local);
    // AnimatedMesh::realDraw 0x2fb648/0x2fb7b0 reads only translation X,
    // subtracting it from U (the hardware path also negates that value).
    // The authored second speed is accumulated but does not move V here.
    for(size_t p=0;p<mesh.parts.size();++p)for(size_t v=0;v<mesh.parts[p].vertices.size();++v)mesh.parts[p].vertices[v].uv={baseUv[p][v].x-textureOffset.x,baseUv[p][v].y};
    ++visualUpdates;
}
}
