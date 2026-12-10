// SPDX-License-Identifier: GPL-3.0-or-later
#include "bfv_undergrowth.hpp"
#include "bfv_growth_config.hpp"
#include "rfa.hpp"
#include "standard_mesh_material.hpp"
#include <algorithm>
#include <cmath>

namespace bf {
BfvUndergrowthSource loadBfvUndergrowth(Vfs& resources,const std::string& prefix){
    BfvUndergrowthSource out;
    // A level may carry its own copy; Battlefield Vietnam keeps the plant meshes in the shared
    // standardMesh archive and the atlases in the shared texture archive (as bfv_forest does).
    const auto local=[&](const std::string& name){
        const auto withLevel=prefix+"/"+canonical(name);
        return resources.contains(withLevel)?withLevel:canonical(name);
    };
    auto config=readBfvGrowthConfig(resources.read(prefix+"/growth/undergrowth.wst"),"underGrowth");
    out.materials=std::move(config.materials);
    float mapSide=config.number("materialMapSideSize",512.f);
    demand(mapSide>=1&&mapSide<=65536&&std::floor(mapSide)==mapSide,"Invalid BFV undergrowth dimensions");
    out.side=unsigned(mapSide);
    demand((out.side&(out.side-1))==0,"BFV growth mask size must be a power of two");
    out.viewDistance=config.number("viewDistance",70);
    demand(out.viewDistance>0&&out.viewDistance<=1024,"Invalid BFV undergrowth distance");
    out.fadeFraction=std::clamp(config.number("fadeRange",.3f),0.f,1.f);
    out.nearHeight=config.number("closeToGroundFadeHeight",1);
    out.nearAlpha=std::clamp(config.number("closeToGroundFadeAlpha",.4f),0.f,1.f);
    out.nearDistance=config.number("closeToGroundFadeDist",12);
    out.density=std::clamp(config.number("densityScale",1),0.f,1.f);
    demand(out.nearHeight>=0&&out.nearDistance>=0,"Invalid BFV undergrowth near fade");
    out.map=resources.read(config.materialMapPath(prefix,"undergrowthmap"));
    demand(out.map.size()==size_t(out.side)*out.side,"Incomplete BFV undergrowth material map");
    demand(std::all_of(out.map.begin(),out.map.end(),[](uint8_t v){return v<=15;}),"Unknown BFV undergrowth material");
    for(auto& choices:out.materials)for(auto& type:choices){
        auto [i,added]=out.meshes.try_emplace(type.name);
        if(added)i->second=decodeStandardMesh(resources.read(local("standardmesh/"+type.name+".sm")));
        const auto& mesh=i->second;
        demand(!mesh.parts.empty(),"Missing BFV undergrowth mesh geometry");
        // 0x71da50 and 0x71eeb0 select LOD 0, subset 0.
        const auto& part=mesh.parts.front();
        type.vertices=int(part.vertices.size());type.indices=int(part.indices.size());
        type.radius=mesh.bounds.originRadius();
    }
    auto declarations=originalStandardMeshShaderDeclarations(resources.text(local("standardmesh/undergrowth.rs")));
    auto shader=std::find_if(declarations.begin(),declarations.end(),[](const auto& s){return s.name=="undergrowth";});
    demand(shader!=declarations.end()&&!shader->texture.empty(),"Missing level undergrowth atlas");
    auto texture=shader->texture;
    if(texture.size()<4||canonical(texture.substr(texture.size()-4))!=".dds")texture+=".dds";
    out.texturePath=local(texture);
    return out;
}
}
