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
#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
// The pure part of the model building, free of the engine's types so tests/replay_models_normals.cpp can
// check it on any compiler. C++ only: Swift reads this header as C and never sees it.
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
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
}
#endif
