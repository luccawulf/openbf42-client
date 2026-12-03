// SPDX-License-Identifier: GPL-3.0-or-later
// Included after the viewer's shared Metal Vertex definition.
#include "bfv_growth_config.hpp"
#include "standard_mesh_material.hpp"
struct BfvUndergrowthDraw {
    struct Patch {
        id<MTLBuffer> vertices=nil,indices=nil;
        size_t indexCount=0,plants=0;
        bf::GeometryBounds bounds;
    };
    struct Visible { const Patch* patch;float distance,fade; };
    using Key=std::pair<int,int>;
    bf::BfvGrowthMaterials materials;
    std::map<std::string,bf::Mesh> meshes;
    bf::Bytes map;
    unsigned side=0;
    float viewDistance=70.f,patchWidth=0,fadeFraction=.3f;
    float nearHeight=1.f,nearAlpha=.4f,nearDistance=12.f,density=1.f;
    std::string texturePath;
    id<MTLTexture> atlas=nil;
    std::map<Key,Patch> cache;
    size_t visiblePatches=0,visiblePlants=0;

    BfvUndergrowthDraw(bf::Vfs& resources,const std::string& prefix){
        auto config=bf::readBfvGrowthConfig(resources.read(prefix+"/growth/undergrowth.wst"),"underGrowth");
        materials=std::move(config.materials);
        float mapSide=config.number("materialMapSideSize",512.f);
        bf::demand(mapSide>=1&&mapSide<=65536&&std::floor(mapSide)==mapSide,"Invalid BFV undergrowth dimensions");
        side=unsigned(mapSide);
        bf::demand((side&(side-1))==0,"BFV growth mask size must be a power of two");
        viewDistance=config.number("viewDistance",70);
        bf::demand(viewDistance>0&&viewDistance<=1024,"Invalid BFV undergrowth distance");
        fadeFraction=std::clamp(config.number("fadeRange",.3f),0.f,1.f);
        nearHeight=config.number("closeToGroundFadeHeight",1);
        nearAlpha=std::clamp(config.number("closeToGroundFadeAlpha",.4f),0.f,1.f);
        nearDistance=config.number("closeToGroundFadeDist",12);
        density=std::clamp(config.number("densityScale",1),0.f,1.f);
        bf::demand(nearHeight>=0&&nearDistance>=0,"Invalid BFV undergrowth near fade");
        patchWidth=256.f/std::floor(256.f/(viewDistance/4.f));
        map=resources.read(config.materialMapPath(prefix,"undergrowthmap"));
        bf::demand(map.size()==size_t(side)*side,"Incomplete BFV undergrowth material map");
        bf::demand(std::all_of(map.begin(),map.end(),[](uint8_t v){return v<=15;}),"Unknown BFV undergrowth material");
        for(auto& choices:materials)for(auto& type:choices){
            auto [i,added]=meshes.try_emplace(type.name);
            if(added)i->second=bf::decodeStandardMesh(resources.read(prefix+"/standardmesh/"+type.name+".sm"));
            const auto& mesh=i->second;
            bf::demand(!mesh.parts.empty(),"Missing BFV undergrowth mesh geometry");
            // 0x71da50 and 0x71eeb0 select LOD 0, subset 0.
            const auto& part=mesh.parts.front();
            type.vertices=int(part.vertices.size());type.indices=int(part.indices.size());
            type.radius=mesh.bounds.originRadius();
        }
        auto declarations=bf::originalStandardMeshShaderDeclarations(resources.text(prefix+"/standardmesh/undergrowth.rs"));
        auto shader=std::find_if(declarations.begin(),declarations.end(),[](const auto& s){return s.name=="undergrowth";});
        bf::demand(shader!=declarations.end()&&!shader->texture.empty(),"Missing level undergrowth atlas");
        texturePath=prefix+"/"+shader->texture;
        if(texturePath.size()<4||texturePath.compare(texturePath.size()-4,4,".dds")!=0)texturePath+=".dds";
    }
    unsigned materialAt(float x,float z,float worldSize)const {
        const float factor=float(side)/worldSize;
        const unsigned mask=side-1;
        return map[(unsigned(int(z*factor))&mask)*size_t(side)+(unsigned(int(x*factor))&mask)];
    }
    auto placements(Key key,const bf::Terrain& terrain)const{
        return bf::generateBfvGrowthPatch(key.first,key.second,patchWidth,int(1024.f*density),4096,materials,
            [&](float x,float z){return materialAt(x,z,terrain.worldSize);},
            [&](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z);});
    }
    Patch generate(Key key,const bf::Terrain& terrain,id<MTLDevice> device)const{
        Patch patch;
        const auto instances=placements(key,terrain);
        std::vector<Vertex> vertices;std::vector<uint32_t> indices;
        for(const auto& plant:instances){
            const auto m=plant.matrix();const auto& part=meshes.at(plant.type->name).parts.front();
            const auto base=uint32_t(vertices.size());
            for(const auto& v:part.vertices){
                auto p=m*simd_make_float4(v.position,1);
                const float4 uv={v.uv.x,v.uv.y,p.x/terrain.worldSize,p.z/terrain.worldSize};
                p.x-=terrain.worldSize/2;p.z-=terrain.worldSize/2;
                vertices.push_back({p,{1,1,1,1},uv,{0,0,0,0}});
            }
            for(auto index:part.indices)indices.push_back(base+index);
        }
        if(indices.empty())return patch;
        patch.bounds.minimum=patch.bounds.maximum=vertices.front().position.xyz;
        for(const auto& v:vertices){
            patch.bounds.minimum=simd_min(v.position.xyz,patch.bounds.minimum);
            patch.bounds.maximum=simd_max(v.position.xyz,patch.bounds.maximum);
        }
        patch.vertices=[device newBufferWithBytes:vertices.data() length:vertices.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
        patch.indices=[device newBufferWithBytes:indices.data() length:indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
        bf::demand(patch.vertices&&patch.indices,"Cannot allocate BFV undergrowth geometry");
        patch.indexCount=indices.size();patch.plants=instances.size();
        return patch;
    }
    std::vector<Visible> visible(const bf::Terrain& terrain,float3 eye,id<MTLDevice> device){
        // 0x75e840 reuses ten by ten patch slots. Heights for the four corner
        // distance checks all come from the patch centre; Y counts one fifth.
        const int tileX=int(eye.x/patchWidth),tileZ=int(eye.z/patchWidth);
        for(auto i=cache.begin();i!=cache.end();){
            const auto [x,z]=i->first;
            if(x<tileX-4||x>tileX+5||z<tileZ-4||z>tileZ+5)i=cache.erase(i);
            else ++i;
        }
        std::vector<Visible> result;visiblePlants=0;
        float eyeHeight=std::abs(eye.y-terrain.facetedCollisionSurfaceAt(eye.x,eye.z).height);
        float minAlpha=nearHeight>0?std::clamp(eyeHeight/nearHeight,nearAlpha,1.f):1.f;
        for(int z=tileZ-4;z<=tileZ+5;++z)for(int x=tileX-4;x<=tileX+5;++x){
            float x0=x*patchWidth,z0=z*patchWidth;
            float midX=x0+patchWidth*.5f,midZ=z0+patchWidth*.5f;
            float dx=std::min(std::abs(x0-eye.x),std::abs(x0+patchWidth-eye.x));
            float dz=std::min(std::abs(z0-eye.z),std::abs(z0+patchWidth-eye.z));
            float dy=terrain.facetedCollisionSurfaceAt(midX,midZ).height-eye.y;
            float distance=std::sqrt(dx*dx+dy*dy*.04f+dz*dz);
            if(distance>=viewDistance)continue;
            auto [p,newPatch]=cache.try_emplace(Key{x,z});
            if(newPatch)p->second=generate(p->first,terrain,device);
            if(!p->second.indexCount)continue;
            const float distance2=simd_distance_squared(float3{midX,eye.y+dy,midZ},eye);
            float fade=fadeFraction>0?std::clamp((1.f-distance/viewDistance)/fadeFraction,0.f,1.f):1.f;
            if(nearDistance>0)fade*=std::clamp(std::sqrt(distance2)/nearDistance,minAlpha,1.f);
            result.push_back({&p->second,distance2,fade});
            visiblePlants+=p->second.plants;
        }
        std::stable_sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.distance>b.distance;});
        visiblePatches=result.size();
        return result;
    }
};
