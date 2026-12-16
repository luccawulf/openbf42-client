// SPDX-License-Identifier: GPL-3.0-or-later
#include "bfv_forest.hpp"
#include "bfv_growth_config.hpp"
#include "standard_mesh_material.hpp"
#include "binary.hpp"

namespace bf {
void loadBfvForest(Scene& scene,Vfs& assets,const Terrain& terrain,const LevelTexturePaths& textures,
                   const std::function<BfvForestObject(const std::string&)>& object) {
    const auto& level=terrain.prefix;
    const auto wst=level+"/growth/overgrowth.wst";
    auto config=readBfvGrowthConfig(assets.read(wst),"overGrowth");
    BfvForestSettings settings;
    settings.viewDistance=config.number("viewDistance",500);
    settings.closeDistPercentage=config.number("closeDistPercentage",.2f);
    settings.closeDistFade=config.number("closeDistFade",.3f);
    settings.closeDistLodFactor=config.number("closeDistLodFactor",1.f);
    const float cells=std::floor(terrain.worldSize/(settings.viewDistance/4.f));
    demand(cells>=1&&cells<=4096,"Invalid BFV forest patch grid");
    settings.patchSize=terrain.worldSize/cells;
    const int patchCount=int(cells);
    const float density=std::clamp(config.number("densityScale",1.f),0.f,1.f);
    const int vertexBudget=int(2048.f*density);

    const auto map=assets.read(config.materialMapPath(level,"overgrowthmap"));
    const float size=config.number("materialMapSideSize",512);
    demand(size>=1&&size<=65536&&size==std::floor(size),"Invalid BFV forest map size");
    const auto side=unsigned(size);
    demand(!(side&(side-1))&&map.size()==size_t(side)*side,"Invalid BFV forest material map");
    const float texelsPerMetre=size/terrain.worldSize;
    const auto materialAt=[&](float x,float z) {
        return map[size_t(uint32_t(z*texelsPerMetre)&(side-1))*side+(uint32_t(x*texelsPerMetre)&(side-1))]&15u;
    };
    const auto local=[&](const std::string& name) {
        const auto withLevel=level+"/"+canonical(name);
        return assets.contains(withLevel)?withLevel:canonical(name);
    };
    const std::string farShader=assets.text(local("standardmesh/overgrowth.rs"));
    struct Model {BfvForestObject object;std::string nearPath,farPath;};
    std::map<std::string,Model> models;
    for(auto& choices:config.materials)for(auto& type:choices) {
        auto it=models.find(type.name);
        if(it==models.end()) {
            auto near=type.name;
            if(near.size()>2&&near[near.size()-2]=='m')near.back()='1';
            Model model;model.object=object(near);
            auto load=[&](const std::string& name,bool far) {
                std::string stem=name;
                if(stem.rfind("standardmesh/",0)!=0)stem="standardmesh/"+stem;
                if(stem.size()<3||stem.substr(stem.size()-3)!=".sm")stem+=".sm";
                const auto path=local(stem);
                // One model name may supply both levels. Keep its far material
                // separate without changing the detailed object's material.
                const auto key=far&&path==model.nearPath?path+"#overgrowth":path;
                if(!scene.meshes.count(key)) {
                    auto mesh=decodeStandardMesh(assets.read(path),false,NonfiniteMeshUv::PreserveOriginal);
                    auto bind=[&](const std::string& script) {
                        applyStandardMeshMaterialScript(mesh,assets,textures,script);
                        for(auto& part:mesh.parts)
                            for(auto* map:{&part.texture,&part.normalMap,&part.glossMap})
                                if(!map->empty())*map=local(*map);
                    };
                    bind(assets.text(path.substr(0,path.size()-3)+".rs"));
                    if(far) {
                        // The near/far transition draws the ordinary M2 object
                        // with its own material. Only aggregated distant patches
                        // replace the shader with StandardMesh/overgrowth.
                        scene.meshes.emplace(key+"#transition",mesh);
                        for(auto& part:mesh.parts)part.material="overgrowth";
                        bind(farShader);
                    }
                    if(!far) {
                        const auto flag=model.object.properties.find("hascollisionphysics");
                        if(flag==model.object.properties.end()||flag->second=="0") {
                            mesh.collision.clear();mesh.collisionLods.clear();
                        }
                    }
                    scene.meshes.emplace(key,std::move(mesh));
                }
                scene.authoredMeshFiles.emplace(key,name);
                return key;
            };
            model.nearPath=load(model.object.geometryFile,false);
            model.farPath=load(type.name,true);
            it=models.emplace(type.name,std::move(model)).first;
        }
        const auto& far=scene.meshes.at(it->second.farPath);
        demand(!far.parts.empty(),"BFV forest has no far geometry");
        type.radius=far.bounds.originRadius();
        type.vertices=int(far.parts.front().vertices.size());
        type.indices=int(far.parts.front().indices.size());
    }
    const auto sample=[&](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z);};
    // BFV generates one persistent scene object per accepted position, in row
    // order, before the camera starts selecting its patches (0x71e8e0).
    scene.bfvForest=settings;
    for(int z=0;z<patchCount;++z)for(int x=0;x<patchCount;++x) {
        const auto items=generateBfvGrowthPatch(x,z,settings.patchSize,vertexBudget,8192,config.materials,materialAt,sample);
        for(const auto& item:items) {
            const auto& model=models.at(item.type->name);
            const auto& source=model.object;
            const auto matrix=item.matrix();
            M4 rigid={simd_make_float4(item.right,0),simd_make_float4(item.up,0),
                      simd_make_float4(item.forward,0),simd_make_float4(item.position,1)};
            const size_t index=scene.objects.size();
            const uint64_t id=index+1;
            scene.objects.push_back({source.name,source.type,source.source,id,id,-1,rigid,rigid,source.properties,{},{}});
            Instance instance{};
            instance.mesh=model.nearPath;instance.matrix=matrix;instance.object=source.name;
            instance.ladder=bool(source.collisionGroups&4);instance.type=source.type;
            instance.objectId=id;instance.rootId=id;
            instance.sceneObject=index;
            instance.meshScale={item.scale,item.scale,item.scale};
            instance.collisionGroups=source.collisionGroups;
            instance.bfvForest=BfvForestInstance{model.farPath,item.type->radius*item.scale,x,z};
            scene.instances.push_back(std::move(instance));
        }
    }
}
}
