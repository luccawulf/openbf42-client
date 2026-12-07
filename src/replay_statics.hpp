// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.3): the level's static objects baked into one batch per texture and material
// state, in table metres, for RealityKit. Header-only and free of the engine's types so it is tested
// on any compiler; ios/replay_bridge.mm feeds it from the engine's Scene.
#pragma once
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace bf::replay {
struct BatchKey {
    std::string texture;
    bool alphaTest=false;
    float alphaRef=0.5f;
    bool twoSided=false,transparent=false;
    bool operator<(const BatchKey& o) const {
        return std::tie(texture,alphaTest,alphaRef,twoSided,transparent)<std::tie(o.texture,o.alphaTest,o.alphaRef,o.twoSided,o.transparent);
    }
};
// uv1s: each vertex's place in the lightmap atlas (0.22.6), 2 per vertex, image rows top first.
struct StaticBatch {BatchKey key;std::vector<float> positions,normals,uvs,uv1s;std::vector<uint32_t> indices;};
// Table metres: x - half, y - base, -(z - half). The terrain uses the same frame.
struct TableFrame {float half=0,base=0;};
// lu, lv: the vertex's place in its building's own lightmap (0..1), when it has one.
struct VertexIn {float px,py,pz,nx,ny,nz,u,v,lu=0,lv=0;};
// A building's tile in the lightmap atlas, in atlas fractions.
// texel: one atlas texel, so coordinates stay half a texel inside their tile and never sample a neighbour.
struct LightmapTile {float u0=0,v0=0,size=0,texel=0;};
// Where a vertex without a lightmap looks: inside tile 0, which is white (no darkening).
constexpr float lightmapWhite=.005f;

// The game lights a building with twice the palette colour of each shade (viewer.mm bakedLight). The
// palette is stored at half so light can brighten a texture; the atlas keeps it so (RGBA, colour kept),
// and the replay's material doubles it (0.22.7: 0.22.6 kept a grey level and lost colour and brightness).
inline std::vector<uint8_t> lightmapColours(const std::vector<uint8_t>& shades,const std::vector<uint8_t>& palette){
    std::vector<uint8_t> out(shades.size()*4,128);
    for(size_t i=0;i<shades.size();++i){
        out[i*4+3]=255;
        if(palette.size()<1024)continue;
        const uint8_t* c=&palette[size_t(shades[i])*4];
        out[i*4]=c[0];out[i*4+1]=c[1];out[i*4+2]=c[2];
    }
    return out;
}
// The buildings' lightmaps side by side in one RGBA picture, so all buildings of a texture stay one
// batch. Tile 0 is plain light (128, which the material doubles to 1) for buildings without a lightmap.
class LightmapAtlas {
    int across_,tile_;std::vector<uint8_t> pixels_;int next_=1;
public:
    LightmapAtlas(int across,int tile):across_(across),tile_(tile),pixels_(size_t(across*tile)*size_t(across*tile)*4,128){
        for(size_t i=3;i<pixels_.size();i+=4)pixels_[i]=255;
    }
    int side() const {return across_*tile_;}
    const std::vector<uint8_t>& pixels() const {return pixels_;}
    int used() const {return next_-1;}
    // Adds a square RGBA lightmap (srcSide x srcSide, top row first), down-sampled to one tile.
    std::optional<LightmapTile> add(const std::vector<uint8_t>& rgba,int srcSide){
        if(next_>=across_*across_||srcSide<=0||rgba.size()<size_t(srcSide)*srcSide*4)return std::nullopt;
        const int col=next_%across_,row=next_/across_;++next_;
        for(int y=0;y<tile_;++y)for(int x=0;x<tile_;++x){
            const uint8_t* q=&rgba[(size_t(y*srcSide/tile_)*srcSide+size_t(x*srcSide/tile_))*4];
            uint8_t* p=&pixels_[(size_t(row*tile_+y)*side()+size_t(col*tile_+x))*4];
            p[0]=q[0];p[1]=q[1];p[2]=q[2];p[3]=255;
        }
        const float s=float(side());
        return LightmapTile{col*tile_/s,row*tile_/s,tile_/s,1/s};
    }
};

// RealityKit cuts out by an opacity texture, not the colour's alpha: an RGBA picture whose colour is the
// alpha (opaque alpha 255). Empty when every pixel is opaque and nothing needs cutting out.
inline std::vector<uint8_t> alphaMask(const std::vector<uint8_t>& rgba){
    bool cut=false;
    for(size_t i=3;i<rgba.size();i+=4)if(rgba[i]!=255){cut=true;break;}
    if(!cut||rgba.size()%4)return {};
    std::vector<uint8_t> mask(rgba.size());
    for(size_t i=0;i+3<rgba.size();i+=4){mask[i]=mask[i+1]=mask[i+2]=rgba[i+3];mask[i+3]=255;}
    return mask;
}

// The Enhanced water's wave tile (src/water_tile.hpp: red and green hold the slope along u and v,
// -range..range) as a tangent-space normal map for RealityKit's water (0.22.6). Empty if not RGBA.
inline std::vector<uint8_t> waterNormals(const std::vector<uint8_t>& tile,float slopeRange){
    if(tile.empty()||tile.size()%4)return {};
    std::vector<uint8_t> out(tile.size());
    const auto byte=[](float v){return uint8_t(std::lround(std::fmin(std::fmax(v*.5f+.5f,0.f),1.f)*255.f));};
    for(size_t i=0;i<tile.size();i+=4){
        const float su=(tile[i]/255.f-.5f)*2*slopeRange,sv=(tile[i+1]/255.f-.5f)*2*slopeRange;
        const float length=std::sqrt(su*su+sv*sv+1);
        out[i]=byte(-su/length);out[i+1]=byte(-sv/length);out[i+2]=byte(1/length);out[i+3]=255;
    }
    return out;
}

// matrix: column-major 4x4 (m[c*4+r]) placing the part in BF world metres.
inline void addStaticPart(std::map<BatchKey,StaticBatch>& batches,const BatchKey& key,const std::vector<VertexIn>& vertices,
                          const std::vector<uint32_t>& indices,const float (&m)[16],const TableFrame& frame,
                          const LightmapTile* lightmap=nullptr){
    StaticBatch& batch=batches[key];
    batch.key=key;
    const auto base=uint32_t(batch.positions.size()/3);
    // Normals by the cofactor matrix (the inverse transpose times the determinant), so a stretched
    // placement keeps them perpendicular; a mirrored placement (negative determinant) is turned back.
    const float a=m[0],b=m[4],c=m[8],d=m[1],e=m[5],f=m[9],g=m[2],h=m[6],i=m[10];
    const float c00=e*i-f*h,c01=f*g-d*i,c02=d*h-e*g;
    const float c10=c*h-b*i,c11=a*i-c*g,c12=b*g-a*h;
    const float c20=b*f-c*e,c21=c*d-a*f,c22=a*e-b*d;
    const float det=a*c00+b*c01+c*c02;
    const float sign=det<0?-1.0f:1.0f;
    for(const auto& v:vertices){
        const float x=m[0]*v.px+m[4]*v.py+m[8]*v.pz+m[12];
        const float y=m[1]*v.px+m[5]*v.py+m[9]*v.pz+m[13];
        const float z=m[2]*v.px+m[6]*v.py+m[10]*v.pz+m[14];
        batch.positions.insert(batch.positions.end(),{x-frame.half,y-frame.base,-(z-frame.half)});
        float nx=(c00*v.nx+c01*v.ny+c02*v.nz)*sign,ny=(c10*v.nx+c11*v.ny+c12*v.nz)*sign,nz=(c20*v.nx+c21*v.ny+c22*v.nz)*sign;
        const float length=std::sqrt(nx*nx+ny*ny+nz*nz);
        if(length>1e-12f&&std::isfinite(length)){nx/=length;ny/=length;nz/=length;}else{nx=0;ny=1;nz=0;}
        batch.normals.insert(batch.normals.end(),{nx,ny,-nz});
        batch.uvs.insert(batch.uvs.end(),{v.u,v.v});
        if(lightmap){
            const auto inside=[&](float origin,float t){ // clamped as the game packs it, half a texel in from the tile's edge
                const float c=std::isfinite(t)?std::fmin(std::fmax(t,0.f),1.f):0.f;
                return origin+lightmap->texel*.5f+c*(lightmap->size-lightmap->texel);
            };
            batch.uv1s.insert(batch.uv1s.end(),{inside(lightmap->u0,v.lu),inside(lightmap->v0,v.lv)});
        }
        else batch.uv1s.insert(batch.uv1s.end(),{lightmapWhite,lightmapWhite});
    }
    // Flipping z mirrors the part, which turns each triangle's front face inward: reverse the order,
    // unless the placement itself is mirrored and has already turned it.
    const bool reverse=det>=0;
    const size_t count=vertices.size();
    for(size_t t=0;t+2<indices.size();t+=3){
        const uint32_t i0=indices[t],i1=indices[t+1],i2=indices[t+2];
        if(i0>=count||i1>=count||i2>=count)continue;
        if(reverse)batch.indices.insert(batch.indices.end(),{base+i0,base+i2,base+i1});
        else batch.indices.insert(batch.indices.end(),{base+i0,base+i1,base+i2});
    }
}
}
