// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.3): the level's static objects baked into one batch per texture and material
// state, in table metres, for RealityKit. Header-only and free of the engine's types so it is tested
// on any compiler; ios/replay_bridge.mm feeds it from the engine's Scene.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace bf::replay {
// sway (0.22.8): a swaying tree's parts, kept apart so only they carry the sway data and the swaying material.
// card (0.22.8): a tree's leaf cards (TreeMesh sprites), which the game turns to face the camera.
struct BatchKey {
    std::string texture;
    bool alphaTest=false;
    float alphaRef=0.5f;
    bool twoSided=false,transparent=false,sway=false,card=false;
    bool operator<(const BatchKey& o) const {
        return std::tie(texture,alphaTest,alphaRef,twoSided,transparent,sway,card)<std::tie(o.texture,o.alphaTest,o.alphaRef,o.twoSided,o.transparent,o.sway,o.card);
    }
};
// uv1s: each vertex's place in the lightmap atlas (0.22.6), 2 per vertex, image rows top first.
// sways (0.22.8): swayFloats per vertex in a sway or card batch (see TreeSwayIn), empty in the others.
// cards (0.22.8): a card batch's corner offsets, 2 per vertex (see VertexIn sx, sy), empty in the others.
struct StaticBatch {BatchKey key;std::vector<float> positions,normals,uvs,uv1s,sways,cards;std::vector<uint32_t> indices;};

// A swaying tree (0.22.8), as the game's TreeMesh sways it (tree_sway.hpp treeAmbientSway): in the tree's own model
// space it turns by two small angles, x = A dirX and z = A dirY with A = sin(2pi rate t + phase rate) x range degrees,
// rate = speed x primaryRate, faded out between 28 and 40 m from the camera (lodDistance 40, fadeFactor 0.7). For
// such angles a vertex p moves by x (0,-pz,py) + z (py,-px,0), which the placement then turns onto the map. Per vertex
// the batch keeps 8 floats: the move at the full range (table metres, 3), the rate in radians a second, the tree's
// origin (table metres, 3: the game measures the camera's distance to it) and the phase in radians; the material
// moves the vertex by sin(rate t + phase) x fade x that move. The wind's second wave (swayWindFactor) is left out:
// no retail or Desert Combat tree sets it.
struct TreeSwayIn {float dirX=0,dirY=0,rangeDegrees=0,primaryRate=.2f,phase=0,speed=1;};
constexpr int swayFloats=8;
// Each sway float's place (0.22.9): float k of a vertex goes to uv(2 + k/4), component x, y, z, w for k%4 (vision_replay.swift
// mesh()); RealityKit keeps uv2..uv7 as four floats, and the swaying material reads them with ND_texcoord_vector4
// (tests/replay_statics.cpp checks that graph's wiring). 0.22.8 used pairs (uv2..uv5) read as two floats: nothing swayed.
enum SwaySlot:int {swayMoveX,swayMoveY,swayMoveZ,swayRate,swayOriginX,swayOriginY,swayOriginZ,swayPhase};
constexpr int cardChannel=4; // a leaf card's corner offsets: uv4's x (right) and y (up)
constexpr float swayLodDistance=40,swayFadeFactor=.7f;
// Table metres: x - half, y - base, -(z - half). The terrain uses the same frame.
struct TableFrame {float half=0,base=0;};
// lu, lv: the vertex's place in its building's own lightmap (0..1), when it has one.
// sx, sy (0.22.8): a leaf card's corner, metres right and up of its centre (the game's sprite offset times the
// placement's x and y scale, viewer.mm sceneryVertices); the card's vertices all sit at the centre.
struct VertexIn {float px,py,pz,nx,ny,nz,u,v,lu=0,lv=0,sx=0,sy=0;};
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
// sway (0.22.8): the tree's sway, for a key with sway set (none: the part stands still in its sway batch).
inline void addStaticPart(std::map<BatchKey,StaticBatch>& batches,const BatchKey& key,const std::vector<VertexIn>& vertices,
                          const std::vector<uint32_t>& indices,const float (&m)[16],const TableFrame& frame,
                          const LightmapTile* lightmap=nullptr,const TreeSwayIn* sway=nullptr){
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
        // A leaf card stands at its corner facing the table's +z until the material turns it to the viewer
        // (0.22.8): drawn so where the material is refused, never collapsed to its centre.
        const float cx=key.card?v.sx:0,cy=key.card?v.sy:0;
        batch.positions.insert(batch.positions.end(),{x-frame.half+cx,y-frame.base+cy,-(z-frame.half)});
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
        if(key.card)batch.cards.insert(batch.cards.end(),{v.sx,v.sy});
        if(key.sway||key.card){ // a card keeps its tree's origin (its own sway is zero when the tree does not sway)
            float move[3]={0,0,0},rate=0,phase=0;
            if(sway){
                const float range=sway->rangeDegrees*.01745329238474369f; // the game's degrees to radians
                // dirX (0,-pz,py) + dirY (py,-px,0), in the tree's model space, then through the placement.
                const float lx=sway->dirY*v.py,ly=-sway->dirX*v.pz-sway->dirY*v.px,lz=sway->dirX*v.py;
                move[0]=(m[0]*lx+m[4]*ly+m[8]*lz)*range;
                move[1]=(m[1]*lx+m[5]*ly+m[9]*lz)*range;
                move[2]=-(m[2]*lx+m[6]*ly+m[10]*lz)*range;
                rate=6.2831854820251465f*sway->speed*sway->primaryRate;
                phase=sway->phase*sway->speed*sway->primaryRate;
            }
            batch.sways.insert(batch.sways.end(),{move[0],move[1],move[2],rate,m[12]-frame.half,m[13]-frame.base,-(m[14]-frame.half),phase});
        }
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

// ---- Building textures (0.22.8) ----
// 0.22.7 held every building texture to 512 px, so the HD Remaster's (2048 and 4096 px) looked no better than the
// originals (at most 512, one 1024). Measured on the retail and HD archives, a level's statics use 66 to 227
// textures: at 1024 px the HD ones would need 323 MB (Kharkov) to 1123 MB (Market Garden) with mipmaps, at 512 px
// 83 to 287 MB; the originals 33 to 131 MB at any cap. So each texture keeps its own size up to 1024 px while the
// level's total stays within 512 MB, the textures covering the most ground first; the rest keep 512 px (or less
// when that is their own size), as in 0.22.7.
constexpr uint64_t buildingTextureBudget=512ull<<20;
constexpr uint32_t buildingTextureMost=1024,buildingTextureFloor=512;
inline uint64_t textureCost(uint32_t width,uint32_t height){return uint64_t(width)*height*16/3;} // RGBA with mipmaps
// The side to decode a texture at, given its own (largest) side, what the textures before it took, and how many come
// after it (each costed at the floor, an upper bound, so the budget always holds them).
inline uint32_t buildingTextureSide(uint32_t own,uint64_t spent,size_t after,uint64_t budget=buildingTextureBudget){
    const uint32_t floor=std::min(own,buildingTextureFloor);
    const uint32_t side=std::min(own,buildingTextureMost);
    const uint64_t reserve=uint64_t(after)*textureCost(buildingTextureFloor,buildingTextureFloor);
    return side>floor&&spent+textureCost(side,side)+reserve>budget?floor:side;
}
// The batch's surface in square metres: which textures cover the most of the map.
inline double batchArea(const StaticBatch& batch){
    double area=0;
    const auto& p=batch.positions;const size_t n=p.size()/3;
    for(size_t t=0;t+2<batch.indices.size();t+=3){
        const uint32_t a=batch.indices[t],b=batch.indices[t+1],c=batch.indices[t+2];
        if(a>=n||b>=n||c>=n)continue;
        const double ux=p[b*3]-p[a*3],uy=p[b*3+1]-p[a*3+1],uz=p[b*3+2]-p[a*3+2];
        const double vx=p[c*3]-p[a*3],vy=p[c*3+1]-p[a*3+1],vz=p[c*3+2]-p[a*3+2];
        const double cx=uy*vz-uz*vy,cy=uz*vx-ux*vz,cz=ux*vy-uy*vx;
        area+=0.5*std::sqrt(cx*cx+cy*cy+cz*cz);
    }
    return area;
}

// ---- The ground (0.22.8) ----
// The game's colour map is one picture per terrain cell (the heightmap's side / 64 cells a side; 1024 px each in the
// retail files), drawn as colour x detail texture x 2. 0.22.7 squeezed every cell to 256 px (every fourth pixel) in one
// atlas, halved again past 2048 px: 1 m a pixel on a 2048 m map, 2 m on a 4096 m one, with no detail texture. Now the
// ground comes in chunks of cells, each with its own picture of at most groundChunkSide a side, every cell at the
// files' own size as far as the budget allows, and cells without a tile keep the game's flat green (one fill chunk).
constexpr uint64_t groundPixelBudget=4096ull*4096; // all the pictures together: 64 MB, 85 MB with their mipmaps
constexpr uint32_t groundChunkSide=2048,groundTileMost=2048,groundTileLeast=32;
constexpr uint8_t groundFill[4]={93,108,74,255};   // Terrain::textureAtlas's colour for a cell with no tile

// Cells [x0,x1) x [z0,z1); picture: drawn from the tiles (else the flat fill, its picture one pixel).
struct GroundChunk {uint32_t x0=0,z0=0,x1=0,z1=0;bool picture=false;};
struct GroundPlan {uint32_t tileSide=0;std::vector<GroundChunk> chunks;uint64_t pixels=0;};

inline uint32_t groundPowerOfTwo(uint32_t v){uint32_t p=1;while(p<v&&p<(1u<<30))p<<=1;return p;}

// present: cells x cells, row-major by z, non-zero where the files have the cell's tile. Picture chunks are blocks of
// groundChunkSide / side cells from the corner of the tiles' bounds, each shrunk to the cells it has tiles for; the
// cells no picture covers go to the fill as runs along x, a run the row before ends the same way grown instead.
inline std::vector<GroundChunk> groundChunks(uint32_t cells,const std::vector<uint8_t>& present,uint32_t side){
    std::vector<GroundChunk> out;
    if(cells==0||side==0||present.size()<size_t(cells)*cells)return out;
    uint32_t lowX=cells,lowZ=cells,highX=0,highZ=0;
    for(uint32_t z=0;z<cells;++z)for(uint32_t x=0;x<cells;++x)if(present[size_t(z)*cells+x]){
        lowX=std::min(lowX,x);lowZ=std::min(lowZ,z);highX=std::max(highX,x+1);highZ=std::max(highZ,z+1);
    }
    std::vector<uint8_t> covered(size_t(cells)*cells,0);
    const uint32_t block=std::max<uint32_t>(1,groundChunkSide/side);
    for(uint32_t bz=lowZ;bz<highZ;bz+=block)for(uint32_t bx=lowX;bx<highX;bx+=block){
        uint32_t x0=cells,z0=cells,x1=0,z1=0;
        for(uint32_t z=bz;z<std::min(highZ,bz+block);++z)for(uint32_t x=bx;x<std::min(highX,bx+block);++x)
            if(present[size_t(z)*cells+x]){x0=std::min(x0,x);z0=std::min(z0,z);x1=std::max(x1,x+1);z1=std::max(z1,z+1);}
        if(x1==0)continue;
        out.push_back({x0,z0,x1,z1,true});
        for(uint32_t z=z0;z<z1;++z)for(uint32_t x=x0;x<x1;++x)covered[size_t(z)*cells+x]=1;
    }
    const size_t pictures=out.size();
    for(uint32_t z=0;z<cells;++z)for(uint32_t x=0;x<cells;){
        if(covered[size_t(z)*cells+x]){++x;continue;}
        uint32_t end=x;
        while(end<cells&&!covered[size_t(z)*cells+end])++end;
        auto above=std::find_if(out.begin()+std::ptrdiff_t(pictures),out.end(),[&](const GroundChunk& c){return c.x0==x&&c.x1==end&&c.z1==z;});
        if(above!=out.end())above->z1=z+1;
        else out.push_back({x,z,end,z+1,false});
        x=end;
    }
    return out;
}

// The side each cell gets: the largest tile's (to a power of two, at most groundTileMost), halved until all the
// pictures fit the budget.
inline GroundPlan groundPlan(uint32_t cells,const std::vector<uint8_t>& present,uint32_t largestTile,uint64_t budget=groundPixelBudget){
    GroundPlan plan;
    uint32_t side=std::min(groundPowerOfTwo(std::max(largestTile,groundTileLeast)),groundTileMost);
    for(;;){
        plan.tileSide=side;plan.chunks=groundChunks(cells,present,side);plan.pixels=0;
        for(const auto& c:plan.chunks)if(c.picture)plan.pixels+=uint64_t(c.x1-c.x0)*side*(uint64_t(c.z1-c.z0)*side);
        if(plan.pixels<=budget||side<=groundTileLeast)return plan;
        side/=2;
    }
}

// A tile's picture (w x h RGBA) into a side x side square of dst (dstWidth pixels a row) at (x, y): averaged down,
// bilinear up (between texel centres, edges held), copied when it is already that size.
inline void placeTile(std::vector<uint8_t>& dst,uint32_t dstWidth,uint32_t x,uint32_t y,uint32_t side,
                      const uint8_t* src,uint32_t w,uint32_t h){
    if(!src||w==0||h==0||side==0||dstWidth==0)return;
    const size_t dstHeight=dst.size()/4/dstWidth;
    if(size_t(x)+side>dstWidth||size_t(y)+side>dstHeight)return;
    for(uint32_t py=0;py<side;++py){
        uint8_t* row=&dst[(size_t(y+py)*dstWidth+x)*4];
        if(w==side&&h==side){std::copy_n(src+size_t(py)*w*4,size_t(side)*4,row);continue;}
        for(uint32_t px=0;px<side;++px){
            uint8_t* out=row+size_t(px)*4;
            if(w>=side&&h>=side){
                const uint32_t sx0=uint32_t(uint64_t(px)*w/side),sx1=std::max(sx0+1,uint32_t(uint64_t(px+1)*w/side));
                const uint32_t sy0=uint32_t(uint64_t(py)*h/side),sy1=std::max(sy0+1,uint32_t(uint64_t(py+1)*h/side));
                const uint32_t n=(sx1-sx0)*(sy1-sy0);
                for(int c=0;c<4;++c){
                    uint32_t sum=0;
                    for(uint32_t sy=sy0;sy<sy1;++sy)for(uint32_t sx=sx0;sx<sx1;++sx)sum+=src[(size_t(sy)*w+sx)*4+c];
                    out[c]=uint8_t((sum+n/2)/n);
                }
            }else{
                const float fx=std::fmin(std::fmax((px+.5f)*w/side-.5f,0.f),float(w-1));
                const float fy=std::fmin(std::fmax((py+.5f)*h/side-.5f,0.f),float(h-1));
                const uint32_t ax=uint32_t(fx),ay=uint32_t(fy),bx=std::min(ax+1,w-1),by=std::min(ay+1,h-1);
                const float tx=fx-ax,ty=fy-ay;
                for(int c=0;c<4;++c){
                    const auto at=[&](uint32_t sx,uint32_t sy){return float(src[(size_t(sy)*w+sx)*4+c]);};
                    const float top=at(ax,ay)+(at(bx,ay)-at(ax,ay))*tx,bottom=at(ax,by)+(at(bx,by)-at(ax,by))*tx;
                    out[c]=uint8_t(std::lround(std::fmin(std::fmax(top+(bottom-top)*ty,0.f),255.f)));
                }
            }
        }
    }
}

// The ground's vertex grid: at least `requested` vertices a side over the whole map, with every cell's edge on a line.
inline uint32_t groundGridSide(uint32_t requested,uint32_t cells){
    uint32_t side=std::max<uint32_t>(requested,2);
    if(cells>0)while((side-1)%cells!=0)++side;
    return side;
}
inline uint32_t groundLine(uint32_t cell,uint32_t cells,uint32_t gridSide){
    return cells?uint32_t((uint64_t(cell)*(gridSide-1)+cells/2)/cells):0;
}

// A chunk's piece of the ground into batch, in table metres, from heights (gridSide x gridSide, row-major by z, BF
// metres over the whole map): uv0 across the chunk's picture (a fill piece: the middle of its one pixel), uv1 across the
// whole map for the detail texture; both with v down the image as the game's (the mesh flips them for RealityKit).
inline void addGroundPiece(StaticBatch& batch,const std::vector<float>& heights,uint32_t gridSide,float worldSize,
                           const TableFrame& frame,uint32_t cells,const GroundChunk& chunk){
    if(gridSide<2||cells==0||heights.size()<size_t(gridSide)*gridSide||!(worldSize>0))return;
    const uint32_t gx0=groundLine(chunk.x0,cells,gridSide),gx1=groundLine(chunk.x1,cells,gridSide);
    const uint32_t gz0=groundLine(chunk.z0,cells,gridSide),gz1=groundLine(chunk.z1,cells,gridSide);
    if(gx1<=gx0||gz1<=gz0||gx1>=gridSide||gz1>=gridSide)return;
    const float step=worldSize/float(gridSide-1),cell=worldSize/float(cells);
    const float left=chunk.x0*cell,top=chunk.z0*cell,across=(chunk.x1-chunk.x0)*cell,down=(chunk.z1-chunk.z0)*cell;
    const auto h=[&](int64_t x,int64_t z){
        x=std::clamp<int64_t>(x,0,gridSide-1);z=std::clamp<int64_t>(z,0,gridSide-1);
        return heights[size_t(z)*gridSide+size_t(x)];
    };
    const auto base=uint32_t(batch.positions.size()/3);
    const uint32_t row=gx1-gx0+1;
    for(uint32_t z=gz0;z<=gz1;++z)for(uint32_t x=gx0;x<=gx1;++x){
        const float bx=x*step,bz=z*step;
        batch.positions.insert(batch.positions.end(),{bx-frame.half,h(x,z)-frame.base,-(bz-frame.half)});
        // The slope by central differences; BF z runs against the table's.
        const float dx=(h(int64_t(x)+1,z)-h(int64_t(x)-1,z))/(2*step),dz=(h(x,int64_t(z)+1)-h(x,int64_t(z)-1))/(2*step);
        const float length=std::sqrt(dx*dx+1+dz*dz);
        batch.normals.insert(batch.normals.end(),{-dx/length,1/length,dz/length});
        if(chunk.picture)batch.uvs.insert(batch.uvs.end(),{(bx-left)/across,(bz-top)/down});
        else batch.uvs.insert(batch.uvs.end(),{.5f,.5f});
        batch.uv1s.insert(batch.uv1s.end(),{bx/worldSize,bz/worldSize});
    }
    for(uint32_t z=0;z<gz1-gz0;++z)for(uint32_t x=0;x<gx1-gx0;++x){
        const uint32_t a=base+z*row+x,b=a+1,c=a+row,d=c+1;
        batch.indices.insert(batch.indices.end(),{a,b,c,b,d,c}); // as 0.22.7's terrain: front faces up on the table
    }
}
}
