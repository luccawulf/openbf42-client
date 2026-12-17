// SPDX-License-Identifier: GPL-3.0-or-later
// Included in terrain.cpp, inside namespace bf.
std::shared_ptr<const FiniteWaterSurface> FiniteWaterSurface::decode(const Bytes& bytes,float worldSize) {
    Reader r{bytes};
    demand(r.u32()==0x31535746,"Invalid finite water mesh format");
    auto out=std::make_shared<FiniteWaterSurface>();
    out->amplitude=r.f32();
    for(unsigned i=0;i<out->displacement.size();++i)
        out->displacement[i]=-out->amplitude*std::sin(double(i)*0.02454369260617026);
    out->cellSize=worldSize/side;
    demand(out->cellSize>0&&std::isfinite(out->cellSize),"Invalid finite water world size");
    const auto materials=r.count(4096);
    size_t references=0;
    for(uint32_t p=0;p<materials;++p){
        auto& part=out->parts.emplace_back();
        part.texture=r.string();
        demand(part.texture.size()>4&&part.texture.find("texture/")==0&&part.texture.find("..")==std::string::npos&&
            part.texture.find('\\')==std::string::npos,"Invalid finite water material path");
        const auto n=r.count(1000000);
        demand(n>0&&n%3==0,"Invalid finite water triangle stream");
        r.need(size_t(n)*28);
        part.corners.reserve(n);
        for(uint32_t i=0;i<n;++i){
            Corner v;
            for(unsigned axis=0;axis<3;++axis)v.position[axis]=r.f32();
            v.uv={r.f32(),r.f32()};
            const auto phase=r.u32();
            demand(phase==UINT32_MAX||phase<256,"Invalid finite water vertex phase");
            v.phase=phase==UINT32_MAX?-1:int(phase);v.color=r.u32();
            demand(v.position.x>=-.01f&&v.position.z>=-.01f&&v.position.x<=worldSize+.01f&&v.position.z<=worldSize+.01f,
                "Finite water is outside the level bounds");
            part.corners.push_back(v);
        }
        auto bin=[&](float v){return std::clamp(int(std::floor(v/out->cellSize)),0,side-1);};
        for(uint32_t i=0;i<n;i+=3){
            auto a=part.corners[i].position,b=part.corners[i+1].position,c=part.corners[i+2].position;
            auto low=simd_min(a,simd_min(b,c)),high=simd_max(a,simd_max(b,c));
            for(int z=bin(low.z);z<=bin(high.z);++z)for(int x=bin(low.x);x<=bin(high.x);++x){
                demand(++references<=4000000,"Excessive finite water footprint");
                out->cells[z*side+x].push_back({p,i});
            }
        }
    }
    demand(r.p==bytes.size(),"Trailing finite water mesh data");
    return out;
}
void FiniteWaterSurface::setWaveTime(double seconds) const {
    demand(std::isfinite(seconds)&&seconds>=0,"Invalid finite water clock");
    tick.store(int(std::fmod(seconds*36.4,256.)),std::memory_order_relaxed);
}
std::optional<float> FiniteWaterSurface::height(float x,float z) const {
    if(!std::isfinite(x)||!std::isfinite(z)||x<0||z<0||x>=cellSize*side||z>=cellSize*side)return {};
    std::optional<float> result;
    const auto& bin=cells[int(z/cellSize)*side+int(x/cellSize)];
    const int current=tick.load(std::memory_order_relaxed);
    for(auto t:bin){
        const auto* v=parts[t.part].corners.data()+t.first;
        const auto a=v[0].position,b=v[1].position-a,c=v[2].position-a;
        double dx=double(x)-a.x,dz=double(z)-a.z;
        double det=double(b.x)*c.z-double(b.z)*c.x;
        if(det==0)continue;
        double u=(dx*c.z-dz*c.x)/det,w=(b.x*dz-b.z*dx)/det;
        if(u < -1.e-7||w < -1.e-7||u+w>1.0000001)continue;
        const float h=float(a.y+b.y*u+c.y*w+offset(v[0],current)*(1.-u-w)+offset(v[1],current)*u+offset(v[2],current)*w);
        if(!result||h>*result)result=h;
    }
    return result;
}
std::optional<FiniteWaterSurface::Contact> FiniteWaterSurface::intersect(simd::float3 from,simd::float3 to) const {
    const auto lo=simd_min(from,to),hi=simd_max(from,to);
    if(hi.x<0||hi.z<0||lo.x>=cellSize*side||lo.z>=cellSize*side)return {};
    auto bin=[&](float v){return int(std::clamp(v/cellSize,0.f,float(side-1)));};
    const int current=tick.load(std::memory_order_relaxed);
    const auto direction=to-from;
    std::optional<Contact> first;
    for(int z=bin(lo.z);z<=bin(hi.z);++z)for(int x=bin(lo.x);x<=bin(hi.x);++x){
        for(auto face:cells[z*side+x]){
            auto v=parts[face.part].corners.data()+face.first;
            auto a=v[0].position,b=v[1].position,c=v[2].position;
            a.y+=offset(v[0],current);b.y+=offset(v[1],current);c.y+=offset(v[2],current);
            auto u=b-a,w=c-a,normal=simd_cross(u,w);
            if(normal.y<0)normal=-normal;
            float denominator=simd_dot(direction,normal);
            if(normal.y==0||denominator>=0)continue;
            float fraction=simd_dot(a-from,normal)/denominator;
            if(fraction<0||fraction>1||(first&&fraction>=first->fraction))continue;
            const auto p=(from-a)+direction*fraction;
            double det=double(u.x)*w.z-double(u.z)*w.x;
            double s=(double(p.x)*w.z-double(p.z)*w.x)/det,t=(double(u.x)*p.z-double(u.z)*p.x)/det;
            if(s>=-1.e-7&&t>=-1.e-7&&s+t<=1.0000001)first=Contact{fraction,simd_normalize(normal)};
        }
    }
    return first;
}
std::optional<float> FiniteWaterSurface::entryFraction(simd::float3 from,simd::float3 to) const {
    const auto hit=intersect(from,to);
    return hit?std::optional<float>(hit->fraction):std::nullopt;
}
float Terrain::waterLevelAt(float x,float z,float swellShare) const {
    if(finiteWater)return finiteWater->height(x,z).value_or(-1.f);
    if(!(seaSwell>0)||!std::isfinite(x)||!std::isfinite(z))return waterLevel;
    const float deep=swellmaths::seaSwellDepth(waterLevel-facetedCollisionSurfaceAt(x,z).height);
    return deep<=0?waterLevel:waterLevel+seaSwell*swellShare*deep*swellmaths::seaSwellAt(x-worldSize*.5f,z-worldSize*.5f,float(seaTime));
}
float Terrain::waterLevelAt(simd::float3 p,float swellShare) const {
    if(std::isfinite(waterBelowLevel)&&p.y<facetedCollisionSurfaceAt(p.x,p.z).height)return waterBelowLevel;
    return waterLevelAt(p.x,p.z,swellShare);
}
