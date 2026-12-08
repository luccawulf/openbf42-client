// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's merging of static mesh parts into per-texture batches in table metres.
#include "replay_statics.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-4){return std::fabs(a-b)<e;}

using namespace bf::replay;

static const float identity[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

// The source of an app file, from the repository's root (where the tests run).
static std::string source(const char* path){
    std::ifstream in(path,std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>());
}
// In a shader graph's USDA text: what feeds node's input, as "Node.output" ("" when it is not connected there).
static std::string feeds(const std::string& text,const std::string& node,const std::string& input){
    const auto at=text.find("def Shader \""+node+"\"");
    if(at==std::string::npos)return "";
    const auto end=text.find("def Shader",at+10);
    const auto block=text.substr(at,end==std::string::npos?std::string::npos:end-at);
    const auto line=block.find("inputs:"+input+".connect = <");
    if(line==std::string::npos)return "";
    const auto start=block.find('/',block.find('<',line))+1,stop=block.find('>',line);
    std::string target=block.substr(start,stop-start); // "Sep4.outputs:outx"
    const auto dot=target.find(".outputs:");
    return dot==std::string::npos?target:target.substr(0,dot)+"."+target.substr(dot+9);
}
// Where the mesh puts sway float k (SwaySlot): uv(2 + k/4), component k%4, read by the graph's Sep<n> node (0.22.9).
static std::string slot(int k){static const char* parts[]={".outx",".outy",".outz",".outw"};return "Sep"+std::to_string(2+k/4)+parts[k%4];}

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
        const auto light=lightmapColours(shades,palette);
        check(light.size()==16&&light[0]==0&&light[4]==127&&light[8]==64&&light[12]==32&&light[15]==255,
              "the palette's own colours, kept at half as the game stores them (the material doubles them)");
        LightmapAtlas atlas(4,8); // 8-texel tiles, 4 across: tile 0 is plain light (128, doubled to 1)
        check(atlas.side()==32&&atlas.pixels()[0]==128&&atlas.pixels()[1]==128&&atlas.pixels()[3]==255,"tile 0 is plain light");
        const std::vector<uint8_t> dark(16*16*4,10);
        const auto tile=atlas.add(dark,16);
        check(tile.has_value()&&near(tile->u0,8.0/32)&&near(tile->v0,0)&&near(tile->size,8.0/32),"the next tile");
        check(atlas.pixels()[(0*32+8)*4]==10&&atlas.pixels()[(0*32+8)*4+3]==255,"the colour is copied, down-sampled");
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
    { // tree_sway (0.22.8): the stored move is the game's small-angle sway, through the placement, z flipped
        // The retail sway matrix (tree_sway.hpp treeAmbientSway's columns), here without simd.
        const auto retail=[](float x,float z,const float p[3],float out[3]){
            const float sx=std::sin(x),cx=std::cos(x),sz=std::sin(z),cz=std::cos(z);
            const float c0[3]={cz,-sz,0};
            float c1[3],c2[3];
            for(int i=0;i<3;++i)c1[i]=c0[i]*(sz*cx)+(i==1?cz*cx:0)+(i==2?sx:0);
            for(int i=0;i<3;++i)c2[i]=c0[i]*(-sz*sx)+c1[i]*(-cz*sx)+(i==2?cx:0);
            for(int i=0;i<3;++i)out[i]=c0[i]*p[0]+c1[i]*p[1]+c2[i]*p[2]-p[i];
        };
        // A tree turned 90 degrees about y, made 2x taller, at (100, 7, 200) on a map whose table frame is (512, 2).
        const float placed[16]={0,0,-1,0, 0,2,0,0, 1,0,0,0, 100,7,200,1};
        TreeSwayIn sway;sway.dirX=.6f;sway.dirY=.8f;sway.rangeDegrees=1.1f;sway.primaryRate=.2f;sway.phase=1.5f;sway.speed=1.2f;
        BatchKey key;key.texture="texture/pine.dds";key.sway=true;
        std::map<BatchKey,StaticBatch> batches;
        addStaticPart(batches,key,{{1,10,2, 0,1,0, 0,0}},{},placed,TableFrame{512,2},nullptr,&sway);
        const auto& s=batches.begin()->second.sways;
        check(s.size()==size_t(swayFloats),"eight sway floats a vertex");
        // At the top of the wave (A = range) the exact retail move, placed and z-flipped, against the stored one (the
        // top's second-order drop, a centimetre on a 20 m tree, is not kept).
        const float range=1.1f*0.0174532924f,local[3]={1,10,2};
        float d[3];retail(range*sway.dirX,range*sway.dirY,local,d);
        const float world[3]={placed[0]*d[0]+placed[4]*d[1]+placed[8]*d[2],placed[1]*d[0]+placed[5]*d[1]+placed[9]*d[2],
                              placed[2]*d[0]+placed[6]*d[1]+placed[10]*d[2]};
        const double size=std::sqrt(double(world[0])*world[0]+double(world[1])*world[1]+double(world[2])*world[2]);
        check(size>0.15&&near(s[0],world[0],0.02)&&near(s[1],world[1],0.02)&&near(s[2],-world[2],0.02),"the small-angle move matches the game's sway");
        check(near(s[3],6.2831855*1.2*0.2)&&near(s[7],1.5*1.2*0.2),"the rate and phase of the game's oscillator");
        check(near(s[4],100-512)&&near(s[5],7-2)&&near(s[6],-(200-512)),"the tree's origin in table metres");
        std::map<BatchKey,StaticBatch> still;
        addStaticPart(still,BatchKey{},{{1,10,2, 0,1,0, 0,0}},{},placed,TableFrame{512,2},nullptr,&sway);
        check(still.begin()->second.sways.empty(),"a key without sway keeps no sway data");
        BatchKey swayKey;swayKey.sway=true;BatchKey plainKey;
        check(plainKey<swayKey||swayKey<plainKey,"swaying parts get their own batch");
    }
    { // leaf_cards (0.22.8): a card stands at its corner, keeps its offsets and its tree's origin
        BatchKey key;key.texture="texture/pine_leaves.dds";key.card=true;key.alphaTest=true;
        std::map<BatchKey,StaticBatch> batches;
        const float placed[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, 100,7,200,1};
        VertexIn corner{0,10,0, 0,1,0, 0,0};corner.sx=-1.5f;corner.sy=2;
        addStaticPart(batches,key,{corner},{},placed,TableFrame{512,2},nullptr,nullptr);
        const auto& b=batches.begin()->second;
        check(b.positions.size()==3&&near(b.positions[0],100-512-1.5)&&near(b.positions[1],10+7-2+2)&&near(b.positions[2],-(200-512)),
              "a card's corner stands beside its centre, facing the table's +z");
        check(b.cards.size()==2&&near(b.cards[0],-1.5)&&near(b.cards[1],2),"its offsets kept for the material");
        check(b.sways.size()==size_t(swayFloats)&&near(b.sways[0],0)&&near(b.sways[3],0)&&near(b.sways[4],100-512)&&near(b.sways[6],-(200-512)),
              "a card of a tree that does not sway: no move, its tree's origin");
        TreeSwayIn sway;sway.dirX=1;sway.rangeDegrees=1.1f;
        std::map<BatchKey,StaticBatch> swaying;BatchKey both=key;both.sway=true;
        addStaticPart(swaying,both,{corner},{},placed,TableFrame{512,2},nullptr,&sway);
        const auto& sw=swaying.begin()->second.sways;
        check(near(sw[2],-10*1.1*0.0174532924,1e-4)&&sw[3]>0,"a swaying card moves with its centre, not its corner");
        std::map<BatchKey,StaticBatch> plain;
        addStaticPart(plain,BatchKey{},{corner},{},placed,TableFrame{512,2});
        check(near(plain.begin()->second.positions[0],100-512)&&plain.begin()->second.cards.empty(),"offsets mean nothing outside a card batch");
    }
    { // sway_wiring (0.22.8): the swaying material reads each sway float from the channel the mesh writes it to
        const auto graph=source("ios/vision_replay_material.swift");
        check(!graph.empty(),"the material's source is found (run the test from the repository's root)");
        check(feeds(graph,"Move","in1")==slot(swayMoveX)&&feeds(graph,"Move","in2")==slot(swayMoveY)&&feeds(graph,"Move","in3")==slot(swayMoveZ),
              "Move is built from the move's x, y, z");
        check(feeds(graph,"Pivot","in1")==slot(swayOriginX)&&feeds(graph,"Pivot","in2")==slot(swayOriginY)&&feeds(graph,"Pivot","in3")==slot(swayOriginZ),
              "Pivot is built from the origin's x, y, z (0.22.8's first build read x, z, y: no tree near the eye swayed)");
        check(feeds(graph,"Turn","in1")==slot(swayRate)&&feeds(graph,"Angle","in2")==slot(swayPhase),"the rate and the phase");
        const std::string card="Sep"+std::to_string(cardChannel);
        check(feeds(graph,"Corner","in1")==card+".outx"&&feeds(graph,"Corner","in2")==card+".outy","the card's corner from its channel");
        const auto offset=feeds(graph,"Modifier","modelPositionOffset");
        check(offset.find("Total")!=std::string::npos&&offset.find("Push")!=std::string::npos,"the geometry modifier takes the cards' Total, else the sway's Push");
        const auto table=source("ios/vision_replay.swift");
        check(table.find("out[o + 10 + k] = sways[8 * v + k]")!=std::string::npos&&table.find("semantic: .uv2, format: .float4, offset: 40")!=std::string::npos&&
              table.find("semantic: .uv3, format: .float4, offset: 56")!=std::string::npos,
              "the mesh writes sway float k at uv(2 + k/4), four floats a channel");
        check(table.find("semantic: .uv4, format: .float4, offset: 72")!=std::string::npos&&table.find("out[o + 18] = cards[2 * v]; out[o + 19] = cards[2 * v + 1]")!=std::string::npos,
              "and the card's corner at uv4");
        // 0.22.9: RealityKit's uv2..uv7 are four floats (its UV2..UV7 geomprops are vector4), read only by ND_texcoord_vector4.
        const auto channel=graph.find("def Shader \"UV\\(i)\""); // the loop that makes UV2..UV4
        check(channel!=std::string::npos&&graph.find("ND_texcoord_vector4",channel)<graph.find("def Shader",channel+10),
              "the sway's channels are read as four floats");
        check(graph.find("ND_separate2_vector2")==std::string::npos,"no channel is read as a pair");
    }
    { // building_textures (0.22.8): up to 1024 px while the level's budget holds, the most-seen first
        check(buildingTextureSide(4096,0,0)==1024&&buildingTextureSide(512,0,0)==512&&buildingTextureSide(256,0,0)==256,"own size up to 1024");
        check(buildingTextureSide(4096,buildingTextureBudget-textureCost(512,512),0)==512,"a full budget keeps 512");
        check(buildingTextureSide(4096,0,400)==512,"400 more to come at 512 leave no room for 1024");
        check(buildingTextureSide(2048,100ull<<20,100)==1024,"room for 1024 with 100 still to come");
        check(buildingTextureSide(300,buildingTextureBudget,10)==300,"a small texture keeps its own size");
        uint64_t spent=0;const size_t n=227; // Market Garden's statics in the HD Remaster: all big
        for(size_t i=0;i<n;++i){const auto side=buildingTextureSide(4096,spent,n-1-i);spent+=textureCost(side,side);}
        check(spent<=buildingTextureBudget&&spent>buildingTextureBudget-(8ull<<20),"227 big textures fill the budget, never past it");
        StaticBatch quad;quad.positions={0,0,0, 2,0,0, 2,0,3, 0,0,3};quad.indices={0,1,2, 0,2,3, 0,1,9};
        check(near(batchArea(quad),6),"a 2 x 3 m quad covers 6 square metres");
    }
    { // ground_plan (0.22.8): chunks of cells at the tiles' own size, within the budget
        const std::vector<uint8_t> all8(64,1);
        const auto p8=groundPlan(8,all8,1024); // a 2048 m map: 64 tiles of 1024 px
        check(p8.tileSide==512&&p8.pixels==64ull*512*512&&p8.chunks.size()==4,"64 retail tiles: 512 px each in four 2048 pictures");
        const std::vector<uint8_t> all4(16,1);
        const auto p4=groundPlan(4,all4,1024); // a 1024 m map: 16 tiles
        check(p4.tileSide==1024&&p4.chunks.size()==4&&p4.chunks[0].x1-p4.chunks[0].x0==2,"16 retail tiles keep their 1024 px");
        std::vector<uint8_t> midway(256,0); // a 4096 m map, 16 x 16 cells, its tiles a 4 x 4 crop at 6 (texOffset 6)
        for(uint32_t z=6;z<10;++z)for(uint32_t x=6;x<10;++x)midway[z*16+x]=1;
        const auto pm=groundPlan(16,midway,1024);
        int pictures=0;std::vector<int> hits(256,0);
        for(const auto& c:pm.chunks){
            pictures+=c.picture?1:0;
            for(uint32_t z=c.z0;z<c.z1;++z)for(uint32_t x=c.x0;x<c.x1;++x)++hits[z*16+x];
            if(c.picture)check(c.x0>=6&&c.x1<=10&&c.z0>=6&&c.z1<=10,"a picture only where there are tiles");
        }
        check(pm.tileSide==1024&&pictures==4,"a cropped 4096 m map keeps 1024 px a cell (0.22.7: 128)");
        check(std::all_of(hits.begin(),hits.end(),[](int n){return n==1;}),"every cell in exactly one chunk");
        check(pm.chunks.size()==4+4,"the fill around the crop merges into four rectangles");
        const std::vector<uint8_t> all16(256,1);
        check(groundPlan(16,all16,512).tileSide==256,"256 tiles share the budget at 256 px");
        const auto none=groundPlan(4,std::vector<uint8_t>(16,0),1024);
        check(none.chunks.size()==1&&!none.chunks[0].picture&&none.chunks[0].x1==4&&none.chunks[0].z1==4&&none.pixels==0,"no tiles: one flat fill");
        std::vector<uint8_t> holes(64,1);holes[0]=0;holes[63]=0; // corners missing: still inside the pictures, filled green
        const auto ph=groundPlan(8,holes,1024);
        check(ph.tileSide==512,"missing cells inside the tiles' bounds cost no more side");
        check(groundPlan(1,{1},4096).tileSide==groundTileMost,"a tile bigger than 2048 is kept at 2048 at most");
        check(groundPlan(4,all4,4096).tileSide==1024,"and the budget still holds");
    }
    { // place_tile: copied, averaged down, bilinear up
        std::vector<uint8_t> dst(4*4*4,0);
        const uint8_t one[4]={10,20,30,255};
        placeTile(dst,4,1,1,2,one,1,1); // one pixel up to 2 x 2
        check(dst[(1*4+1)*4]==10&&dst[(2*4+2)*4+1]==20&&dst[0]==0,"a one-pixel tile fills its square");
        const std::vector<uint8_t> four={0,0,0,255, 100,100,100,255, 200,200,200,255, 40,40,40,255};
        std::vector<uint8_t> small(4,0);
        placeTile(small,1,0,0,1,four.data(),2,2);
        check(small[0]==85&&small[3]==255,"2 x 2 averaged to one");
        std::vector<uint8_t> same(16,0);
        placeTile(same,2,0,0,2,four.data(),2,2);
        check(same==four,"the right size is copied");
        std::vector<uint8_t> up(4*4*4,0);
        const std::vector<uint8_t> ramp={0,0,0,255, 255,255,255,255};
        placeTile(up,4,0,0,4,ramp.data(),2,1);
        check(up[0]==0&&up[4]>0&&up[4]<up[8]&&up[12]==255,"bilinear across, edges held");
        std::vector<uint8_t> tight(4*4,0);
        placeTile(tight,2,1,1,2,ramp.data(),2,1);
        check(std::all_of(tight.begin(),tight.end(),[](uint8_t b){return b==0;}),"a square past the picture's edge is refused");
    }
    { // ground_piece: the grid's lines on the cells' edges, uv0 across the chunk, uv1 across the map
        check(groundGridSide(256,8)==257&&groundGridSide(256,16)==257&&groundGridSide(256,6)==259&&groundGridSide(256,0)==256,"cells' edges on grid lines");
        check(groundLine(1,2,5)==2&&groundLine(2,2,5)==4&&groundLine(0,2,5)==0,"grid lines of the cells");
        const std::vector<float> heights(25,3); // 5 x 5, flat at 3 m
        StaticBatch piece;
        addGroundPiece(piece,heights,5,8,TableFrame{4,1},2,GroundChunk{1,0,2,1,true}); // the cell x 4..8, z 0..4
        check(piece.positions.size()==27&&piece.uvs.size()==18&&piece.uv1s.size()==18&&piece.normals.size()==27,"3 x 3 vertices");
        check(near(piece.positions[0],0)&&near(piece.positions[1],2)&&near(piece.positions[2],4),"table metres at the chunk's corner");
        check(near(piece.uvs[0],0)&&near(piece.uvs[1],0)&&near(piece.uvs[16],1)&&near(piece.uvs[17],1),"uv0 runs across the chunk");
        check(near(piece.uv1s[0],.5)&&near(piece.uv1s[16],1)&&near(piece.uv1s[17],.5),"uv1 runs across the map");
        check(near(piece.normals[1],1),"flat ground faces up");
        check(piece.indices.size()==24&&piece.indices[0]==0&&piece.indices[1]==1&&piece.indices[2]==3,"two quads a side, 0.22.7's order");
        // Front faces up on the table: the first triangle turns anticlockwise seen from above.
        const float* p=piece.positions.data();
        const float ax=p[3]-p[0],az=p[5]-p[2],bx=p[9]-p[0],bz=p[11]-p[2];
        check(az*bx-ax*bz>0,"faces up");
        StaticBatch fill;
        addGroundPiece(fill,heights,5,8,TableFrame{4,1},2,GroundChunk{0,1,2,2,false});
        check(fill.uvs.size()==30&&near(fill.uvs[0],.5)&&near(fill.uvs[29],.5),"the fill's uv0 is its one pixel");
        StaticBatch none;
        addGroundPiece(none,heights,4,8,TableFrame{4,1},2,GroundChunk{0,0,9,1,true});
        check(none.positions.empty(),"a chunk past the grid is skipped");
    }
    if(failures){std::printf("replay_statics: %d failed\n",failures);return 1;}
    std::printf("replay_statics: all passed\n");return 0;
}
