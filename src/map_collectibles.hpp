// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "binary.hpp"
#include "scene.hpp"

namespace bf {
// Map-authored, non-solid, walk-over objects. The original CE HitItem
// dispatcher (0x465ea0) intersects both boxes swept over the physics tick.
class MapCollectibles {
public:
    enum class Resource : uint32_t { Health, Bullets, FuelCan, RepairKit, Shells, Gas, Parachute, Armor };
    struct Definition {
        Resource resource;
        unsigned amount,capacity;
        std::string performance,message,vehiclePerformance,itemName;
        float absorption=0;
        bool vehicleSupply()const{return resource==Resource::FuelCan||resource==Resource::RepairKit;}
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
        demand(r.u32()==0x4b434950,"Invalid map pickup signature");
        const auto version=r.u32();demand(version>=1&&version<=3,"Unsupported map pickup format");
        const auto count=r.count(4096);
        respawnSeconds=r.f32();
        demand(respawnSeconds>0,"Invalid map pickup respawn delay");
        std::map<std::string,size_t> names;
        for(uint32_t i=0;i<count;++i){
            auto name=r.string();auto resource=r.u32();auto amount=r.u32();auto capacity=r.u32();
            const bool validResource=resource<=1||(version>=2&&(resource<=6||(version>=3&&resource==7)||(resource>=16&&resource<=32)));
            demand(!name.empty()&&validResource&&(resource>=16||amount>0)&&capacity>=amount&&capacity<=65535,"Invalid map pickup grant");
            demand(names.emplace(name,definitions.size()).second,"Duplicate map pickup definition");
            auto path=[&]{const auto file=r.string();return file.empty()?std::string{}:prefix+"/"+file;};
            Definition def{Resource(resource),amount,capacity,path(),r.string(),{},{}};
            if(version>=2){def.vehiclePerformance=path();def.itemName=r.string();}
            if(def.resource==Resource::Armor){
                def.absorption=r.f32();
                demand(def.absorption>0&&def.absorption<=1,"Invalid soldier armor absorption");
            }
            demand(!def.vehicleSupply()||!def.itemName.empty(),"Vehicle supply requires its original inventory identity");
            definitions.push_back(std::move(def));
        }
        demand(r.p==bytes.size(),"Unexpected map pickup data");
        byInstance.assign(scene.instances.size(),SIZE_MAX);
        for(size_t i=0;i<scene.instances.size();++i){
            const auto& instance=scene.instances[i];
            auto found=names.find(instance.object);
            if(found==names.end())continue;
            const auto& box=scene.meshes.at(instance.mesh).bounds;
            auto bounds=sweptBox(box,instance.matrix,V3{0,0,0});
            byInstance[i]=placements.size();
            placements.push_back({i,found->second,bounds});
        }
    }
    static GeometryBounds sweptBox(const GeometryBounds& bounds,M4 transform,V3 displacement){
        GeometryBounds result;
        for(unsigned mask=0;mask<8;++mask){
            V3 corner={mask&1?bounds.maximum.x:bounds.minimum.x,mask&2?bounds.maximum.y:bounds.minimum.y,mask&4?bounds.maximum.z:bounds.minimum.z};
            const auto p=simd_mul(transform,simd_make_float4(corner,1)).xyz;
            result.minimum=mask?simd_min(result.minimum,p):p;
            result.maximum=mask?simd_max(result.maximum,p):p;
        }
        result.minimum-=simd_max(displacement,V3{0,0,0});result.maximum-=simd_min(displacement,V3{0,0,0});
        return result;
    }
    static bool inUseRange(V3 delta,V3 facing,float radius){
        const float distance=simd_length(delta);
        return distance>0&&distance<=radius+1.2f&&simd_dot(delta,facing)>.2f*distance;
    }
    bool owns(size_t instance)const{return byInstance.at(instance)!=SIZE_MAX;}
    bool hidden(size_t instance)const{
        const auto pickup=byInstance.at(instance);
        return pickup!=SIZE_MAX&&placements[pickup].availableAt>time;
    }
    void reset(){time=0;carried.clear();selected=0;for(auto& p:placements)p.availableAt=0;}
    bool carry(const Definition& supply){
        for(auto i:carried)if(definitions[i].itemName==supply.itemName)return false;
        carried.push_back(size_t(&supply-definitions.data()));
        selected=carried.size()-1;
        return true;
    }
    const auto& carriedSupplies()const{return carried;}
    const Definition* selectedSupply()const{return carried.empty()?nullptr:&definitions[carried[selected]];}
    void cycleSupply(){if(!carried.empty())selected=(selected+1)%carried.size();}
    void consumeSupply(){
        carried.erase(carried.begin()+selected);selected=selected<carried.size()?selected:0;
    }
    void clearSupplies(){carried.clear();selected=0;}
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
    std::vector<size_t> byInstance,carried;
    size_t selected=0;
};
}
