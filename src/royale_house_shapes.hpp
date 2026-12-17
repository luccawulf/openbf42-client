// SPDX-License-Identifier: GPL-3.0-or-later
// A level's buildings for royale_rooms.hpp: each placed object with the shape a soldier walks on, and what stands
// against it.
#pragma once
#include "collision_transform.hpp"
#include "royale_rooms.hpp"
#include "scene.hpp"
#include <algorithm>
#include <map>
#include <string>
#include <utility>
namespace bf {
inline std::vector<std::pair<std::string,RoyaleHouse>> royaleHouses(const Scene& scene){
    struct Part {RoyaleHouse shape;uint64_t root=0;std::string name;};
    std::vector<Part> parts;std::map<uint64_t,size_t> first;std::vector<std::pair<std::string,RoyaleHouse>> houses;
    const auto grow=[](RoyaleHouse::Box& box,simd::float3 p,bool& any){
        if(any){box.low=simd::min(box.low,p);box.high=simd::max(box.high,p);}else{box.low=box.high=p;any=true;}
    };
    for(const auto& i:scene.instances){
        if(i.moving||i.treeSway||i.bfvForest||i.mesh.rfind("treemesh/",0)==0)continue;
        const auto& mesh=scene.meshes.at(i.mesh);
        uint32_t selection=0;if(!mesh.collisionLods.empty())selectResponseCollisionLod(uint32_t(mesh.collisionLods.size()),1,selection);
        const auto* solid=mesh.collisionLods.empty()?nullptr:selectedCollisionMesh(mesh.collisionLods,selection);
        if(!solid&&!i.ladder)continue;
        const auto at=[&](simd::float3 p){const auto q=i.matrix*simd::float4{p.x,p.y,p.z,1};return simd::float3{q.x,q.y,q.z};};
        Part part;part.root=i.rootId;part.name=i.object;bool any=false;
        if(i.ladder){
            RoyaleHouse::Box ladder;bool some=false;
            for(int c=0;c<8;++c)grow(ladder,at(simd::float3{float(c&1?mesh.bounds.maximum.x:mesh.bounds.minimum.x),
                float(c&2?mesh.bounds.maximum.y:mesh.bounds.minimum.y),float(c&4?mesh.bounds.maximum.z:mesh.bounds.minimum.z)}),some);
            part.shape.ladders.push_back(ladder);part.shape.box=ladder;
        }else for(const auto& f:solid->faces){
            std::array<simd::float3,3> t;bool good=true;
            for(size_t c=0;c<3;++c){if(f.vertices[c]>=solid->vertices.size()){good=false;break;}t[c]=at(solid->vertices[f.vertices[c]].position);}
            if(!good)continue;
            for(const auto& p:t)grow(part.shape.box,p,any);
            part.shape.triangles.push_back(t);
        }
        if(i.ladder||any)parts.push_back(std::move(part));
    }
    for(const auto& p:parts){ // an object's own parts make one building
        if(!p.shape.ladders.empty())continue;
        const auto [known,fresh]=first.emplace(p.root,houses.size());
        if(fresh)houses.push_back({p.name,{}});
        auto& box=houses[known->second].second.box;bool any=!fresh;grow(box,p.shape.box.low,any);grow(box,p.shape.box.high,any);
    }
    houses.erase(std::remove_if(houses.begin(),houses.end(),[](const auto& h){const auto size=h.second.box.high-h.second.box.low;
        return size.x<3.5f||size.z<3.5f||size.y<2.2f||size.x>250||size.z>250;}),houses.end());
    // What touches it belongs to it: a floor laid apart, the house next door, rubble in the doorway.
    std::sort(parts.begin(),parts.end(),[](const Part& a,const Part& b){return a.shape.box.low.x<b.shape.box.low.x;});
    float widest=0;for(const auto& p:parts)widest=std::max(widest,p.shape.box.high.x-p.shape.box.low.x);
    for(auto& [name,house]:houses){
        (void)name;const auto low=house.box.low-simd::float3{2,2,2},high=house.box.high+simd::float3{2,2,2};
        auto p=std::lower_bound(parts.begin(),parts.end(),low.x-widest,[](const Part& a,float x){return a.shape.box.low.x<x;});
        for(;p!=parts.end()&&p->shape.box.low.x<=high.x;++p){
            const auto& b=p->shape.box;if(b.high.x<low.x||b.low.y>high.y||b.high.y<low.y||b.low.z>high.z||b.high.z<low.z)continue;
            house.ladders.insert(house.ladders.end(),p->shape.ladders.begin(),p->shape.ladders.end());
            house.triangles.insert(house.triangles.end(),p->shape.triangles.begin(),p->shape.triangles.end());
        }
    }
    return houses;
}
}
