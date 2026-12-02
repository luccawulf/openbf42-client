// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "binary.hpp"
#include "scene.hpp"

namespace bf {
// Map-authored, non-solid, walk-over objects. The original CE HitItem
// dispatcher (0x465ea0) intersects both boxes swept over the physics tick.
class MapCollectibles {
public:
    enum class Resource : uint32_t { Health, Bullets };
    struct Definition {
        Resource resource;
        unsigned amount,capacity;
        std::string performance,message;
    };
    struct Placement {
        size_t instance,definition;
        GeometryBounds bounds;
        double availableAt=0;
    };
    std::vector<Definition> definitions;
    std::vector<Placement> placements;

    MapCollectibles(const Bytes& bytes,const Scene& scene,const std::string& prefix) {
        Reader r{bytes};
        demand(r.u32()==0x4b434950&&r.u32()==1,"Unsupported map pickup format");
        const auto count=r.count(4096);
        respawnSeconds=r.f32();
        demand(respawnSeconds>0,"Invalid map pickup respawn delay");
        std::map<std::string,size_t> names;
        for(uint32_t i=0;i<count;++i){
            auto name=r.string();auto resource=r.u32();auto amount=r.u32();auto capacity=r.u32();
            demand(!name.empty()&&resource<=1&&amount>0&&capacity>=amount&&capacity<=65535,"Invalid map pickup grant");
            demand(names.emplace(name,definitions.size()).second,"Duplicate map pickup definition");
            definitions.push_back({Resource(resource),amount,capacity,prefix+"/"+r.string(),r.string()});
        }
        demand(r.p==bytes.size(),"Unexpected map pickup data");
        byInstance.assign(scene.instances.size(),SIZE_MAX);
        for(size_t i=0;i<scene.instances.size();++i){
            const auto& instance=scene.instances[i];
            auto found=names.find(instance.object);
            if(found==names.end())continue;
            const auto& box=scene.meshes.at(instance.mesh).bounds;
            GeometryBounds bounds;
            for(unsigned mask=0;mask<8;++mask){
                V3 corner={mask&1?box.maximum.x:box.minimum.x,mask&2?box.maximum.y:box.minimum.y,mask&4?box.maximum.z:box.minimum.z};
                V3 world=simd_mul(instance.matrix,simd_make_float4(corner,1)).xyz;
                bounds.minimum=mask?simd_min(bounds.minimum,world):world;
                bounds.maximum=mask?simd_max(bounds.maximum,world):world;
            }
            byInstance[i]=placements.size();
            placements.push_back({i,found->second,bounds});
        }
    }
    bool owns(size_t instance)const{return byInstance.at(instance)!=SIZE_MAX;}
    bool hidden(size_t instance)const{
        const auto pickup=byInstance.at(instance);
        return pickup!=SIZE_MAX&&placements[pickup].availableAt>time;
    }
    void reset(){time=0;for(auto& p:placements)p.availableAt=0;}
    template<class Grant>
    void step(double seconds,const std::optional<GeometryBounds>& actor,Grant grant) {
        time=seconds;
        if(!actor)return;
        for(auto& p:placements){
            if(p.availableAt>time||simd_any(actor->maximum<p.bounds.minimum)||simd_any(actor->minimum>p.bounds.maximum))continue;
            if(grant(definitions[p.definition]))p.availableAt=time+respawnSeconds;
        }
    }
private:
    double time=0;
    float respawnSeconds=0;
    std::vector<size_t> byInstance;
};
}
