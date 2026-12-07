// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.6): the soldiers' and vehicles' own models, built on the headset from the game files
// imported into Documents/Data (nothing from the game ships with the app). One model per model key of the
// recording (openbf42ReplayModelKey); vision_replay_models.swift makes each into a prototype entity that
// the markers clone. Design: docs/superpowers/specs/2026-12-07-replay-table-models-build-design.md.
#pragma once
#include <stdint.h>
#include "replay_bridge.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct OBRModels OBRModels;
// Builds every model the recording's keys need from the level, with the HD texture archives when hd != 0
// (the game's own Original/HD choice is put back as soon as the level is mounted).
// modeDirectory: the level's game-mode folder ("conquest", "ctf", "objectivemode", "coop"...); its vehicles
// are looked for first, then Conquest's. Returns NULL with a message in error only when the level cannot be
// mounted at all; a key whose model could not be built has 0 batches.
OBRModels* openbf42ReplayLoadModels(const char* mod,const char* level,const char* modeDirectory,const OBRReplay* replay,int hd,char* error,int errorSize);
// The models, in the recording's key order (== openbf42ReplayModelKeyCount). True scale (metres), the
// object's origin at 0 (a vehicle's root, a soldier's feet), in the table's right-handed frame
// (BF x, y, -z, as the buildings), one batch per texture and material state.
// 0.22.7: a model is a tree of groups (below); these batch functions read its group 0, the object itself.
int openbf42ReplayModelsCount(const OBRModels* models);
int openbf42ReplayModelBatchCount(const OBRModels* models,int model);
void openbf42ReplayModelBatchInfo(const OBRModels* models,int model,int batch,OBRBatchInfo* info); // texture: index below, -1 none
const float* openbf42ReplayModelBatchPositions(const OBRModels* models,int model,int batch); // 3 per vertex
const float* openbf42ReplayModelBatchNormals(const OBRModels* models,int model,int batch);   // 3 per vertex
const float* openbf42ReplayModelBatchUVs(const OBRModels* models,int model,int batch);       // 2 per vertex
const uint32_t* openbf42ReplayModelBatchIndices(const OBRModels* models,int model,int batch);
// The textures, shared by every model; 512 at most on a side.
int openbf42ReplayModelsTextureCount(const OBRModels* models);
const uint8_t* openbf42ReplayModelsTexture(const OBRModels* models,int texture,uint32_t* width,uint32_t* height);     // RGBA
// Its cut-out mask (colour = alpha), or NULL when the texture is opaque throughout.
const uint8_t* openbf42ReplayModelsTextureMask(const OBRModels* models,int texture,uint32_t* width,uint32_t* height);
void openbf42ReplayFreeModels(OBRModels* models);

// Moving parts (0.22.7). A model's groups, parents before children: group 0 is the object itself (a soldier
// has only it); then one per RotationalBundle (kind 1: turrets, guns, mounts, turned as the recording's `j`
// says), per wheel (kind 2: a Spring with a mesh, turned by the object's speed; radius in metres) and per level
// of detail of each propeller (kind 3: shown while minRevs < |revs| <= maxRevs of its engine, turned by the
// revs). parent: the group it hangs from (-1 for group 0); x, y, z, qx..qw: where it rests relative to its
// parent, in the table's frame; its batches are in its own frame. name: the node's template, lower case.
typedef struct {int32_t parent,kind,engine,batchCount;float x,y,z,qx,qy,qz,qw,radius,minRevs,maxRevs;} OBRModelGroup;
int openbf42ReplayModelGroupCount(const OBRModels* models,int model); // 0 for a model that was not built
void openbf42ReplayModelGroupInfo(const OBRModels* models,int model,int group,OBRModelGroup* info);
const char* openbf42ReplayModelGroupName(const OBRModels* models,int model,int group); // "" when unknown
void openbf42ReplayModelGroupBatchInfo(const OBRModels* models,int model,int group,int batch,OBRBatchInfo* info);
const float* openbf42ReplayModelGroupBatchPositions(const OBRModels* models,int model,int group,int batch); // 3 per vertex
const float* openbf42ReplayModelGroupBatchNormals(const OBRModels* models,int model,int group,int batch);   // 3 per vertex
const float* openbf42ReplayModelGroupBatchUVs(const OBRModels* models,int model,int group,int batch);       // 2 per vertex
const uint32_t* openbf42ReplayModelGroupBatchIndices(const OBRModels* models,int model,int group,int batch);
// Frees the batches and textures once the prototypes are made; the groups stay for openbf42ReplayModelPose.
void openbf42ReplayModelsReleaseGeometry(OBRModels* models);
// A drawn vehicle's groups at t, once a frame (t moving on while playing; a seek only pauses the wheels and
// propellers for a frame): out[g] is group g's rotation relative to its parent group in the table's frame,
// and visible 0 for a propeller level not shown at the revs. Recorded part rotations where the recording has
// them, else the rest pose; wheels rolled by the object's speed along its heading, propellers turned by the
// engine's revs or, without them, its speed. Returns how many groups were written (at most max).
typedef struct {float qx,qy,qz,qw;int32_t visible;} OBRGroupPose;
int openbf42ReplayModelPose(OBRModels* models,const OBRReplay* replay,int model,uint32_t object,double t,OBRGroupPose* out,int max);

// Used by replay_models.mm, implemented in replay_bridge.mm (they read the recording): a root object's moving
// parts at t (Recording::partsAt: the template as recorded, where it sits on the root and its rotation
// relative to the root, both BF's) and its engines' revs (Recording::revsAt; returns 0 when none recorded).
typedef struct {int32_t id;char name[64];float x,y,z,qx,qy,qz,qw;int32_t placed,valid;} OBRPartPose;
int openbf42ReplayPartsAt(const OBRReplay* replay,uint32_t root,double t,OBRPartPose* out,int max);
int openbf42ReplayRevsAt(const OBRReplay* replay,uint32_t root,double t,float* revs);
#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
// The pure part of the model building, free of the engine's types so tests/replay_models_normals.cpp can
// check it on any compiler. C++ only: Swift reads this header as C and never sees it.
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace bf::replay {
// A model key as the recording lists it: "vehicle:<template>" or "soldier:<template>:<kit>" (the kit may be
// empty). Anything else is Unknown. Names are lower-cased, as the game's templates are looked up.
struct ModelKey {
    enum class Kind {Unknown,Vehicle,Soldier};
    Kind kind=Kind::Unknown;
    std::string name,kit;
};
inline ModelKey parseModelKey(const std::string& key){
    auto lower=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;};
    ModelKey out;
    if(key.rfind("vehicle:",0)==0){out.kind=ModelKey::Kind::Vehicle;out.name=lower(key.substr(8));}
    else if(key.rfind("soldier:",0)==0){
        const auto rest=key.substr(8);const auto colon=rest.find(':');
        out.kind=ModelKey::Kind::Soldier;out.name=lower(rest.substr(0,colon));
        if(colon!=std::string::npos)out.kit=lower(rest.substr(colon+1));
    }
    return out;
}

// Whether a mesh's triangles, in their stored order by the right-hand rule, face the way its own normals
// point. Asked of the mesh as loaded, so the posed normals below can face the same way as the game's.
// positions and normals: 3 floats per vertex; indices: 3 per triangle (out-of-range ones are skipped).
inline bool trianglesFollowNormals(const std::vector<float>& positions,const std::vector<float>& normals,const std::vector<uint32_t>& indices){
    if(normals.size()!=positions.size())return true;
    const size_t count=positions.size()/3;
    double agreement=0;
    for(size_t t=0;t+2<indices.size();t+=3){
        const size_t a=indices[t],b=indices[t+1],c=indices[t+2];
        if(a>=count||b>=count||c>=count)continue;
        double e1[3],e2[3],n[3];
        for(int k=0;k<3;++k){e1[k]=double(positions[b*3+k])-positions[a*3+k];e2[k]=double(positions[c*3+k])-positions[a*3+k];}
        const double cross[3]={e1[1]*e2[2]-e1[2]*e2[1],e1[2]*e2[0]-e1[0]*e2[2],e1[0]*e2[1]-e1[1]*e2[0]};
        for(int k=0;k<3;++k)n[k]=double(normals[a*3+k])+normals[b*3+k]+normals[c*3+k];
        const double dot=cross[0]*n[0]+cross[1]*n[1]+cross[2]*n[2];
        if(std::isfinite(dot))agreement+=dot; // big triangles count most
    }
    return agreement>=0;
}

// Normals for a mesh whose positions were moved: the game skins a soldier's positions only, so its normals
// are made again from the posed triangles. Each vertex takes the sum of its triangles' normals, each as long
// as its triangle is big, so large faces count most. Vertices at the same place whose original normals agree
// (one smooth surface, split only for its texture coordinates) share their sums, so those seams do not show;
// a hard edge (original normals apart) keeps its own. flip turns the triangles' facing round (when
// trianglesFollowNormals said no). A vertex with nothing to go on keeps its original normal, or points up.
inline std::vector<float> posedNormals(const std::vector<float>& positions,const std::vector<float>& originalNormals,
                                       const std::vector<uint32_t>& indices,bool flip=false){
    const size_t count=positions.size()/3;
    std::vector<double> sum(count*3,0.0);
    for(size_t t=0;t+2<indices.size();t+=3){
        const size_t a=indices[t],b=indices[t+1],c=indices[t+2];
        if(a>=count||b>=count||c>=count)continue;
        double e1[3],e2[3];
        for(int k=0;k<3;++k){e1[k]=double(positions[b*3+k])-positions[a*3+k];e2[k]=double(positions[c*3+k])-positions[a*3+k];}
        double n[3]={e1[1]*e2[2]-e1[2]*e2[1],e1[2]*e2[0]-e1[0]*e2[2],e1[0]*e2[1]-e1[1]*e2[0]};
        if(!std::isfinite(n[0])||!std::isfinite(n[1])||!std::isfinite(n[2]))continue;
        if(flip)for(auto& x:n)x=-x;
        for(const size_t v:{a,b,c})for(int k=0;k<3;++k)sum[v*3+k]+=n[k];
    }
    const bool haveOriginal=originalNormals.size()==positions.size();
    // The original normal at unit length, or false when there is none worth using.
    auto original=[&](size_t v,double (&n)[3]){
        if(!haveOriginal)return false;
        for(int k=0;k<3;++k)n[k]=originalNormals[v*3+k];
        const double length=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
        if(!(length>1e-12)||!std::isfinite(length))return false;
        for(auto& x:n)x/=length;
        return true;
    };
    auto sameSurface=[&](size_t v,size_t w){
        double a[3],b[3];
        return original(v,a)&&original(w,b)&&a[0]*b[0]+a[1]*b[1]+a[2]*b[2]>0.95;
    };
    // Vertices by their exact place (-0 and +0 are one place).
    std::map<std::array<uint32_t,3>,std::vector<size_t>> places;
    for(size_t v=0;v<count;++v){
        std::array<uint32_t,3> place{};
        for(int k=0;k<3;++k){float f=positions[v*3+k];if(f==0)f=0;std::memcpy(&place[size_t(k)],&f,sizeof f);}
        places[place].push_back(v);
    }
    std::vector<float> out(count*3);
    for(const auto& entry:places){
        const auto& members=entry.second;
        for(const size_t v:members){
            double n[3]={0,0,0};
            for(const size_t w:members)if(w==v||sameSurface(v,w))for(int k=0;k<3;++k)n[k]+=sum[w*3+k];
            const double length=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
            if(length>1e-12&&std::isfinite(length))for(int k=0;k<3;++k)n[k]/=length;
            else if(!original(v,n)){n[0]=0;n[1]=1;n[2]=0;}
            for(int k=0;k<3;++k)out[v*3+k]=float(n[k]);
        }
    }
    return out;
}

// Moving parts (0.22.7) ---------------------------------------------------------------------------------
enum class GroupKind:int {Fixed=0,Turret=1,Wheel=2,Propeller=3};
// Quaternions as simd_quatf has them: x, y, z the vector part, Hamilton products, q v q* turning vectors.
struct Quat {float x=0,y=0,z=0,w=1;};
inline Quat quatMul(Quat a,Quat b){
    return {a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
            a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
inline Quat quatConj(Quat q){return {-q.x,-q.y,-q.z,q.w};}
inline Quat quatNormalized(Quat q){
    const float n=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
    if(!(n>1e-12f)||!std::isfinite(n))return {};
    return {q.x/n,q.y/n,q.z/n,q.w/n};
}
inline Quat quatAxisAngle(std::array<float,3> axis,float angle){
    const float n=std::sqrt(axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2]);
    if(!(n>1e-12f)||!std::isfinite(n)||!std::isfinite(angle))return {};
    const float s=std::sin(angle/2)/n;
    return {axis[0]*s,axis[1]*s,axis[2]*s,std::cos(angle/2)};
}
inline std::array<float,3> quatRotate(Quat q,std::array<float,3> v){
    // v + 2w (u x v) + 2 u x (u x v)
    const float cx=q.y*v[2]-q.z*v[1],cy=q.z*v[0]-q.x*v[2],cz=q.x*v[1]-q.y*v[0];
    const float dx=q.y*cz-q.z*cy,dy=q.z*cx-q.x*cz,dz=q.x*cy-q.y*cx;
    return {v[0]+2*(q.w*cx+dx),v[1]+2*(q.w*cy+dy),v[2]+2*(q.w*cz+dz)};
}
// A rotation from its basis: the columns are where x, y and z go.
inline Quat quatFromBasis(std::array<float,3> c0,std::array<float,3> c1,std::array<float,3> c2){
    const float m00=c0[0],m10=c0[1],m20=c0[2],m01=c1[0],m11=c1[1],m21=c1[2],m02=c2[0],m12=c2[1],m22=c2[2];
    const float trace=m00+m11+m22;
    Quat q;
    if(trace>0){const float s=std::sqrt(trace+1)*2;q={(m21-m12)/s,(m02-m20)/s,(m10-m01)/s,s/4};}
    else if(m00>m11&&m00>m22){const float s=std::sqrt(1+m00-m11-m22)*2;q={s/4,(m01+m10)/s,(m02+m20)/s,(m21-m12)/s};}
    else if(m11>m22){const float s=std::sqrt(1+m11-m00-m22)*2;q={(m01+m10)/s,s/4,(m12+m21)/s,(m02-m20)/s};}
    else{const float s=std::sqrt(1+m22-m00-m11)*2;q={(m02+m20)/s,(m12+m21)/s,s/4,(m10-m01)/s};}
    return quatNormalized(q);
}
// BF's rotation (its left-handed frame) in the table's, z flipped: as the markers' orientation.
inline Quat tableQuat(float qx,float qy,float qz,float qw){return quatNormalized({-qx,-qy,qz,qw});}

// The engine's propeller law (PhysicsEngine::updatePhysics; vehicle_engine_visuals.cpp, Skandia's
// engine-spin.js): the shown level turns about its own z by revs x 400 degrees a 30 Hz tick below 0.08 revs,
// revs x 20 from there.
inline float propellerDegreesPerSecond(float revs){
    if(!std::isfinite(revs))return 0;
    return 30.f*revs*(std::fabs(revs)<.08f?400.f:20.f);
}
// Revs when the recording has no `g`: an engine at work while the object moves (m/s).
inline float revsFromSpeed(float speed){return std::isfinite(speed)&&speed>=.5f?std::min(1.f,.3f+speed/40.f):0.f;}
// A clone's turning between frames: the wheels' travel along its heading (metres) and the propellers' angle
// (degrees). A jump back or of more than a second (a seek) moves nothing for that frame.
struct PartMotion {
    bool started=false;double t=0,travel=0,spin=0;
    void advance(double now,float forwardSpeed,float revs){
        double dt=started?now-t:0;
        t=now;started=true;
        if(!(dt>0)||dt>1)dt=0;
        if(std::isfinite(forwardSpeed))travel+=double(forwardSpeed)*dt;
        spin=std::fmod(spin+double(propellerDegreesPerSecond(revs))*dt,360.0);
    }
};

// A group as posing needs it (parents before children): its kind, rest rotation relative to its parent (table
// frame), a wheel's radius, a propeller level's revs window.
struct PoseGroup {int parent=-1;GroupKind kind=GroupKind::Fixed;Quat rest;float radius=.5f,minRevs=-1,maxRevs=FLT_MAX;};
struct GroupPose {Quat local;bool visible=true;};
// Each group's rotation relative to its parent: recorded[g] (its rotation relative to the root, table frame)
// where the recording has one, else its rest; a wheel rolls -travel/radius about the root's x (forward is -z on
// the table), a propeller level turns spin radians about its own z and shows only inside its revs window.
inline void poseGroups(const std::vector<PoseGroup>& groups,const std::vector<std::pair<bool,Quat>>& recorded,
                       double travel,float spin,float revs,std::vector<GroupPose>& out){
    out.assign(groups.size(),GroupPose{});
    std::vector<Quat> inRoot(groups.size());
    const float speed=std::isfinite(revs)?std::fabs(revs):0.f;
    for(size_t g=0;g<groups.size();++g){
        const auto& group=groups[g];
        const int p=group.parent>=0&&size_t(group.parent)<g?group.parent:-1;
        const Quat parent=p>=0?inRoot[size_t(p)]:Quat{};
        Quat q=g<recorded.size()&&recorded[g].first?recorded[g].second:quatMul(parent,group.rest);
        if(group.kind==GroupKind::Wheel){
            const double radius=std::max(group.radius,.05f);
            const float angle=float(-std::fmod(travel/radius,2*3.14159265358979323846));
            q=quatMul(q,quatAxisAngle(quatRotate(quatConj(q),{1,0,0}),angle));
        }else if(group.kind==GroupKind::Propeller){
            q=quatMul(q,quatAxisAngle({0,0,1},spin));
            out[g].visible=speed>group.minRevs&&speed<=group.maxRevs;
        }
        inRoot[g]=quatNormalized(q);
        out[g].local=quatNormalized(quatMul(quatConj(parent),inRoot[g]));
    }
}

// Which group each recorded part turns, as Skandia's viewer matches them (replay-kinematics.js
// matchJointNodes): by name, case aside; among a name's several groups (a ship's identical guns) each placed
// part takes the nearest to where the recording puts it, closest pair first and each group once; a part with
// no place takes the name's next free group in model order. Only groups that turn take one. -1: none.
struct PartSeen {std::string name;bool placed=false;float x=0,y=0,z=0;};
struct GroupPlace {std::string name;bool turns=false;float x=0,y=0,z=0;};
inline std::vector<int> matchParts(const std::vector<PartSeen>& parts,const std::vector<GroupPlace>& groups){
    auto lower=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;};
    std::vector<std::string> names;names.reserve(groups.size());
    for(const auto& g:groups)names.push_back(lower(g.name));
    std::vector<int> out(parts.size(),-1);
    std::vector<char> taken(groups.size(),0);
    struct Pair {double distance;size_t part,group;};
    std::vector<Pair> pairs;
    for(size_t p=0;p<parts.size();++p){
        if(!parts[p].placed)continue;
        const auto name=lower(parts[p].name);
        for(size_t g=0;g<groups.size();++g)if(groups[g].turns&&names[g]==name){
            const double dx=double(groups[g].x)-parts[p].x,dy=double(groups[g].y)-parts[p].y,dz=double(groups[g].z)-parts[p].z;
            pairs.push_back({std::sqrt(dx*dx+dy*dy+dz*dz),p,g});
        }
    }
    std::stable_sort(pairs.begin(),pairs.end(),[](const Pair& a,const Pair& b){return a.distance<b.distance;});
    for(const auto& pair:pairs){
        if(out[pair.part]>=0||taken[pair.group])continue;
        out[pair.part]=int(pair.group);taken[pair.group]=1;
    }
    for(size_t p=0;p<parts.size();++p){
        if(out[p]>=0)continue;
        const auto name=lower(parts[p].name);
        for(size_t g=0;g<groups.size();++g)if(groups[g].turns&&!taken[g]&&names[g]==name){out[p]=int(g);taken[g]=1;break;}
    }
    return out;
}

// For replay_bridge.mm's openbf42ReplayPartsAt: Recording::partsAt's answer into the C array.
template<class Parts> int copyPartPoses(const Parts& parts,OBRPartPose* out,int max){
    int n=0;
    for(const auto& p:parts){
        if(!out||n>=max)break;
        OBRPartPose& o=out[n++];
        std::memset(&o,0,sizeof o);
        o.id=p.id;
        std::memcpy(o.name,p.name.data(),std::min(p.name.size(),sizeof o.name-1));
        o.x=p.x;o.y=p.y;o.z=p.z;o.qx=p.qx;o.qy=p.qy;o.qz=p.qz;o.qw=p.qw;
        o.placed=p.placed?1:0;o.valid=p.valid?1:0;
    }
    return n;
}
}
#endif
