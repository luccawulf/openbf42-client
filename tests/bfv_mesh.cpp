// SPDX-License-Identifier: GPL-3.0-or-later
// StandardMesh vertices are laid out by the material's vertex-format flags; the file's vertex size only
// says how many bytes to read. 929 of Battlefield Vietnam's mesh parts store 32-byte vertices (flags 0x411)
// in 64-byte steps: all the 32-byte vertices first, then a second table of 32 bytes a vertex with its
// lightmap uv, tangent and binormal (BFV port 0.2.10: lightmapped buildings were black without it).
// Runs on any machine against the engine (scene.cpp and what it needs), with a simd stand-in off Apple.
#include "scene.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>

static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

struct Writer {
    bf::Bytes bytes;
    void u32(uint32_t v){for(int i=0;i<4;++i)bytes.push_back(uint8_t(v>>(8*i)));}
    void f32(float f){uint32_t v;std::memcpy(&v,&f,4);u32(v);}
    void u16(uint16_t v){bytes.push_back(uint8_t(v));bytes.push_back(uint8_t(v>>8));}
    void u8(uint8_t v){bytes.push_back(v);}
};
// One triangle, version 10, one material. Each vertex is position (i,i,i), normal up, uv (i/10, 0) and,
// with the lightmap set, lightmap uv (0.5, i/10). `step` is the file's vertex size; the rest is filler.
static bf::Bytes mesh(uint32_t flags,uint32_t step,bool lightmap,bool secondTable=false){
    Writer w;w.u32(10);w.u32(0);for(int i=0;i<6;++i)w.f32(i<3?-1.f:3.f);w.u8(0);
    w.u32(0); // no collision LODs
    w.u32(1);w.u32(1); // one LOD, one material
    w.u32(3);for(char c:std::string("mat"))w.u8(uint8_t(c));for(int i=0;i<12;++i)w.u8(0);
    w.u32(4);w.u32(flags);w.u32(step);w.u32(3);w.u32(3);w.u32(0);
    Writer v;
    for(int i=0;i<3;++i){
        for(int k=0;k<3;++k)v.f32(float(i));v.f32(0);v.f32(1);v.f32(0);v.f32(i/10.f);v.f32(0);
        if(lightmap){v.f32(.5f);v.f32(i/10.f);}
    }
    if(secondTable)for(int i=0;i<3;++i){ // lightmap uv (0.25+i/10, 0.75), tangent +x, binormal -z
        v.f32(.25f+i/10.f);v.f32(.75f);v.f32(1);v.f32(0);v.f32(0);v.f32(0);v.f32(0);v.f32(-1);
    }
    v.bytes.resize(size_t(step)*3,0xAB); // the rest of the block: filler that must not be read as vertices
    w.bytes.insert(w.bytes.end(),v.bytes.begin(),v.bytes.end());
    for(uint16_t i=0;i<3;++i)w.u16(i);
    return w.bytes;
}
static void checkTriangle(const bf::Mesh& m,bool lightmap){
    CHECK(m.parts.size()==1);const auto& p=m.parts[0];
    CHECK(p.vertices.size()==3&&p.indices.size()==3);
    for(int i=0;i<3;++i){
        CHECK(p.vertices[i].position.x==float(i)&&p.vertices[i].position.z==float(i));
        CHECK(p.vertices[i].normal.y==1);CHECK(p.vertices[i].uv.x==i/10.f);
        if(lightmap)CHECK(p.vertices[i].lightmapUv.x==.5f&&p.vertices[i].lightmapUv.y==i/10.f);
    }
}
static void vietnamsWideStepReadsOnlyTheVertexItself(){
    current="0x411 in 64-byte steps";
    // The three 32-byte vertices back to back, then filler to 64 bytes a vertex, as the game reads them.
    const auto bytes=mesh(0x411,64,false);
    checkTriangle(bf::decodeStandardMesh(bytes,false,bf::NonfiniteMeshUv::PreserveOriginal),false);
}
static void vietnamsSecondTableGivesTheLightmapUv(){
    current="0x411 in 64-byte steps, lightmap uv in the second table";
    const auto m=bf::decodeStandardMesh(mesh(0x411,64,false,true),false,bf::NonfiniteMeshUv::PreserveOriginal);
    checkTriangle(m,false);
    for(int i=0;i<3;++i)CHECK(m.parts[0].vertices[i].lightmapUv.x==.25f+i/10.f&&m.parts[0].vertices[i].lightmapUv.y==.75f);
}
static void bf1942LayoutsAreUnchanged(){
    current="BF1942 layouts";
    checkTriangle(bf::decodeStandardMesh(mesh(0x411,32,false)),false);
    checkTriangle(bf::decodeStandardMesh(mesh(0x2411,40,true)),true);
}
static void aStepTooSmallForTheFlagsIsRefused(){
    current="step too small";
    bool threw=false;
    try{(void)bf::decodeStandardMesh(mesh(0x2411,32,false));}catch(const std::exception&){threw=true;}
    CHECK(threw);
}

int main(){
    vietnamsWideStepReadsOnlyTheVertexItself();
    vietnamsSecondTableGivesTheLightmapUv();
    bf1942LayoutsAreUnchanged();
    aStepTooSmallForTheFlagsIsRefused();
    std::cout<<"4 mesh layout tests passed\n";
}
