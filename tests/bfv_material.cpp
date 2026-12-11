// SPDX-License-Identifier: GPL-3.0-or-later
// Battlefield Vietnam's StandardMesh materials (.rs) write switches as 1 and 0 as well as true and false, and add
// opacity: o_bigbridge01_xtra90 is "lighting 0; transparent 1; opacity 0;", a hidden helper that OpenBFV 0.2.9 drew
// lit, solid and white. BF1942's true/false materials read as before.
// Runs on any machine against the engine, with a simd stand-in off Apple.
#include "standard_mesh_material.hpp"
#include "level_textures.hpp"
#include "vfs.hpp"
#include <cstdlib>
#include <iostream>

static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

static bf::MeshPart read(const std::string& body){
    bf::Mesh mesh;bf::MeshPart part;part.material="m";mesh.parts.push_back(part);
    bf::Vfs assets;bf::LevelTexturePaths paths;
    bf::applyStandardMeshMaterialScript(mesh,assets,paths,"subshader \"M\" \"StandardMesh/Default\"\n{\n"+body+"\n}\n");
    return mesh.parts[0];
}
int main(){
    current="numbers as switches";
    auto hidden=read("lighting 0;\nlightingSpecular false;\ntransparent 1;\nopacity 0;");
    CHECK(!hidden.lighting);CHECK(hidden.transparent);CHECK(hidden.opacity==0);
    CHECK(bf::hiddenMaterialPart(hidden)); // see-through, opacity 0 and no texture: not drawn
    current="partial opacity";
    auto glass=read("transparent true;\nopacity 0.3;");
    CHECK(glass.transparent&&glass.opacity==.3f);
    glass.texture="texture/glass.dds";CHECK(!bf::hiddenMaterialPart(glass)); // a minimum opacity, still drawn
    current="BF1942 materials unchanged";
    auto plain=read("lighting true;\ntransparent false;\nmaterialDiffuse 0.5 0.5 0.5;");
    CHECK(plain.lighting&&!plain.transparent&&plain.opacity==1&&plain.materialDiffuse.x==.5f);
    CHECK(!bf::hiddenMaterialPart(plain));
    current="opacity outside 0..1 is clamped";
    CHECK(read("opacity 2;").opacity==1&&read("opacity -1;").opacity==0);
    std::cout<<"4 material tests passed\n";
}
