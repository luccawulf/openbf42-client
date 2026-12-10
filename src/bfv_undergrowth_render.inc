// SPDX-License-Identifier: GPL-3.0-or-later
// Included after the viewer's shared Metal Vertex definition.
#include "bfv_undergrowth.hpp"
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
        auto source=bf::loadBfvUndergrowth(resources,prefix);
        materials=std::move(source.materials);meshes=std::move(source.meshes);map=std::move(source.map);side=source.side;
        viewDistance=source.viewDistance;fadeFraction=source.fadeFraction;nearHeight=source.nearHeight;
        nearAlpha=source.nearAlpha;nearDistance=source.nearDistance;density=source.density;
        texturePath=std::move(source.texturePath);
        patchWidth=256.f/std::floor(256.f/(viewDistance/4.f));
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
