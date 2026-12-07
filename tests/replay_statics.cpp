// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's merging of static mesh parts into per-texture batches in table metres.
#include "replay_statics.hpp"
#include <cmath>
#include <cstdio>
#include <map>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-4){return std::fabs(a-b)<e;}

using namespace bf::replay;

static const float identity[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

static std::vector<VertexIn> triangle(){
    return {{0,0,0, 0,0,1, 0,0},{1,0,0, 0,0,1, 1,0},{0,1,0, 0,0,1, 0,1}};
}

int main(){
    const TableFrame flat{0,0};
    { // two_instances_one_batch
        std::map<BatchKey,StaticBatch> batches;BatchKey key;key.texture="texture/wall.dds";
        const float moved[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, 10,0,0,1};
        addStaticPart(batches,key,triangle(),{0,1,2},identity,flat);
        addStaticPart(batches,key,triangle(),{0,1,2},moved,flat);
        check(batches.size()==1,"one batch for one key");
        const auto& b=batches.begin()->second;
        check(b.positions.size()==18&&b.normals.size()==18&&b.uvs.size()==12,"six vertices");
        check(b.indices.size()==6&&b.indices[3]==3,"second instance's indices are offset");
    }
    { // table_frame
        std::map<BatchKey,StaticBatch> batches;
        addStaticPart(batches,BatchKey{},{{10,5,20, 0,1,0, 0,0}},{},identity,TableFrame{512,2});
        const auto& p=batches.begin()->second.positions;
        check(p.size()==3&&near(p[0],-502)&&near(p[1],3)&&near(p[2],492),"table metres");
    }
    { // winding_reversed
        std::map<BatchKey,StaticBatch> batches;
        addStaticPart(batches,BatchKey{},triangle(),{0,1,2},identity,flat);
        const auto& i=batches.begin()->second.indices;
        check(i.size()==3&&i[0]==0&&i[1]==2&&i[2]==1,"winding reversed by the z flip");
    }
    { // normals_normalised
        std::map<BatchKey,StaticBatch> batches;
        const float stretched[16]={2,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        addStaticPart(batches,BatchKey{},{{0,0,0, 0.6f,0,0.8f, 0,0}},{},stretched,flat);
        const auto& n=batches.begin()->second.normals;
        const double length=std::sqrt(double(n[0])*n[0]+double(n[1])*n[1]+double(n[2])*n[2]);
        check(near(length,1),"normal stays unit length");
        check(n[2]<0,"normal's z is flipped");
    }
    { // translation_applied
        std::map<BatchKey,StaticBatch> batches;
        const float placed[16]={0,0,-1,0, 0,1,0,0, 1,0,0,0, 100,7,200,1}; // 90° about y, then moved
        addStaticPart(batches,BatchKey{},{{1,0,0, 1,0,0, 0,0}},{},placed,flat);
        const auto& p=batches.begin()->second.positions;
        check(near(p[0],100)&&near(p[1],7)&&near(p[2],-199),"rotation and translation");
    }
    { // keys_split_batches
        std::map<BatchKey,StaticBatch> batches;BatchKey a,b;a.texture=b.texture="texture/tree.dds";b.alphaTest=true;
        addStaticPart(batches,a,triangle(),{0,1,2},identity,flat);
        addStaticPart(batches,b,triangle(),{0,1,2},identity,flat);
        check(batches.size()==2,"alpha-tested parts get their own batch");
    }
    { // bad_index_skipped
        std::map<BatchKey,StaticBatch> batches;
        addStaticPart(batches,BatchKey{},triangle(),{0,1,2, 0,1,9, 2,1},identity,flat);
        const auto& b=batches.begin()->second;
        check(b.indices.size()==3,"a triangle with a bad index and a short tail are dropped");
    }
    { // mirrored_placement_keeps_winding: a mirrored placement has already turned the faces once
        std::map<BatchKey,StaticBatch> batches;
        const float mirrored[16]={-1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        addStaticPart(batches,BatchKey{},triangle(),{0,1,2},mirrored,flat);
        const auto& i=batches.begin()->second.indices;
        check(i.size()==3&&i[0]==0&&i[1]==1&&i[2]==2,"mirrored placement keeps its order");
    }
    { // flags_carry_over
        std::map<BatchKey,StaticBatch> batches;BatchKey key;key.texture="texture/glass.dds";key.twoSided=true;key.transparent=true;key.alphaRef=0.3f;
        addStaticPart(batches,key,triangle(),{0,1,2},identity,flat);
        const auto& k=batches.begin()->second.key;
        check(k.twoSided&&k.transparent&&k.alphaRef==0.3f&&k.texture=="texture/glass.dds","material state carries over");
    }
    { // water_normals: the Enhanced water's wave tile (slopes in red and green) as a tangent-space normal map
        const std::vector<uint8_t> flat={128,128,128,128};
        const auto n=waterNormals(flat,0.4f);
        check(n.size()==4&&n[0]>=126&&n[0]<=129&&n[1]>=126&&n[1]<=129&&n[2]==255&&n[3]==255,"flat water points straight up");
        const std::vector<uint8_t> rising={255,128,0,0}; // the full slope along u, none along v
        const auto r=waterNormals(rising,0.4f);
        const double nx=r[0]/127.5-1,nz=r[2]/127.5-1;
        check(r[0]<128&&std::fabs(nx/nz+0.4*(255/127.5-1))<0.03,"a rising slope tips the normal back along u");
        check(waterNormals({1,2,3},0.4f).empty(),"not RGBA: nothing");
    }
    { // lightmaps (0.22.6): the game's palette shades as light, packed into one atlas, reached through uv1
        std::vector<uint8_t> palette(1024,0);
        for(int i=0;i<256;++i){palette[i*4]=palette[i*4+1]=palette[i*4+2]=uint8_t(i/2);palette[i*4+3]=255;} // stored at half, as the game's
        const std::vector<uint8_t> shades={0,254,128,64};
        const auto light=lightLevels(shades,palette);
        check(light.size()==4&&light[0]==0&&light[1]==254&&light[2]==128&&light[3]==64,"twice the palette colour, as the game lights a building");
        std::vector<uint8_t> bright(1024,0);for(int i=0;i<256;++i){bright[i*4]=bright[i*4+1]=bright[i*4+2]=200;}
        check(lightLevels({7},bright)[0]==255,"brighter than full light is clamped");
        LightmapAtlas atlas(4,8); // 8-texel tiles, 4 across: tile 0 is white
        check(atlas.side()==32&&atlas.pixels()[0]==255&&atlas.pixels()[1]==255,"tile 0 is white");
        const std::vector<uint8_t> dark(16*16,10);
        const auto tile=atlas.add(dark,16);
        check(tile.has_value()&&near(tile->u0,8.0/32)&&near(tile->v0,0)&&near(tile->size,8.0/32),"the next tile");
        check(atlas.pixels()[(0*32+8)*4]==10,"the shade is copied, down-sampled");
        for(int i=0;i<14;++i)atlas.add(dark,16);
        check(!atlas.add(dark,16).has_value(),"a full atlas says no");
        std::map<BatchKey,StaticBatch> batches;
        std::vector<VertexIn> v=triangle();v[1].lu=1;v[1].lv=0.5f;
        addStaticPart(batches,BatchKey{},v,{0,1,2},identity,flat,&*tile);
        const auto& uv1=batches.begin()->second.uv1s;
        const float t=tile->texel;
        check(uv1.size()==6&&near(uv1[2],tile->u0+tile->size-t*0.5f)&&near(uv1[3],tile->v0+t*0.5f+(tile->size-t)*0.5f),"uv1 inside the building's tile, half a texel in");
        std::map<BatchKey,StaticBatch> wild;std::vector<VertexIn> far=triangle();far[0].lu=-3;far[0].lv=7;
        addStaticPart(wild,BatchKey{},far,{0,1,2},identity,flat,&*tile);
        const auto& w=wild.begin()->second.uv1s;
        check(near(w[0],tile->u0+t*0.5f)&&near(w[1],tile->v0+tile->size-t*0.5f),"out-of-range coordinates are clamped to the tile");
        std::map<BatchKey,StaticBatch> plain;
        addStaticPart(plain,BatchKey{},triangle(),{0,1,2},identity,flat);
        const auto& white=plain.begin()->second.uv1s;
        check(white.size()==6&&white[0]<0.125f&&white[1]<0.125f&&white[0]>0&&white[1]>0,"no lightmap: inside the white tile");
    }
    { // alpha_mask
        const std::vector<uint8_t> opaque={10,20,30,255, 40,50,60,255};
        check(alphaMask(opaque).empty(),"an opaque texture needs no mask");
        const std::vector<uint8_t> cut={10,20,30,255, 40,50,60,0};
        const auto mask=alphaMask(cut);
        check(mask.size()==8&&mask[0]==255&&mask[1]==255&&mask[2]==255&&mask[4]==0&&mask[7]==255,"mask holds the alpha in its colour");
    }
    if(failures){std::printf("replay_statics: %d failed\n",failures);return 1;}
    std::printf("replay_statics: all passed\n");return 0;
}
