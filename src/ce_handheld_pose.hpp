// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "binary.hpp"
#include <simd/simd.h>
#include <array>
#include <vector>

namespace bf::ce {
// Camera-relative transform tracks for the first child of CE's equipment
// carrier. The weapon geometry stays in its authored project coordinates.
struct HandheldPose {
    struct Key {simd::float3 p,f,u;};
    std::array<std::vector<Key>,2> clips;
    explicit HandheldPose(const Bytes& data){
        Reader r{data};
        demand(r.u32()==0x31504643,"Invalid CE equipment pose");
        const auto point=[&](){return simd::float3{r.f32(),r.f32(),r.f32()};};
        for(auto& keys:clips){
            const auto count=r.count(4096);demand(count>0,"Missing CE equipment keyframes");
            for(unsigned i=0;i<count;++i){
                Key key{point(),point(),point()};
                demand(simd_length_squared(key.f)>1e-10f&&simd_length_squared(key.u)>1e-10f,"Invalid CE equipment axes");
                keys.push_back(key);
            }
        }
        demand(r.p==data.size(),"Trailing CE equipment pose data");
    }
    simd::float4x4 at(bool fire,double phase)const{
        const auto& keys=clips.at(fire);
        const double t=std::clamp(phase,0.,1.)*(keys.size()-1);
        const auto i=size_t(t);
        const auto& a=keys[i];const auto& b=keys[std::min(i+1,keys.size()-1)];
        const auto weight=float(t-i);
        const auto p=a.p+(b.p-a.p)*weight;
        const auto f=simd_normalize(a.f+(b.f-a.f)*weight),u=simd_normalize(a.u+(b.u-a.u)*weight);
        simd::float4x4 out=matrix_identity_float4x4;
        out.columns[0].xyz=simd_cross(u,f);out.columns[1].xyz=u;out.columns[2].xyz=f;out.columns[3].xyz=p;
        return out;
    }
};
}
