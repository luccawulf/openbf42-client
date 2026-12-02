// SPDX-License-Identifier: GPL-3.0-or-later
#include "mesh_landscape.hpp"
#include "binary.hpp"
namespace bf {
int MeshLandscape::cell(float value) const {
    return std::clamp(int(value/size*bins),0,bins-1);
}
MeshLandscape MeshLandscape::decode(const Bytes& bytes,float worldSize){
    MeshLandscape out;
    demand(std::isfinite(worldSize)&&worldSize>0,"Invalid mesh landscape world size");
    out.size=worldSize;
    Reader r{bytes};
    const auto version=r.u32();
    demand(version==0x314d4c4f||version==0x324d4c4f,"Unsupported mesh landscape version");
    const auto positions=r.count(1u<<20),groups=r.count(4096);
    demand(positions&&groups,"Empty mesh landscape");
    r.need(size_t(positions)*12);
    out.cells.resize(bins*bins);out.points.reserve(positions);
    out.lowerBound=INFINITY;
    for(uint32_t i=0;i<positions;++i){
        simd::float3 p={r.f32(),r.f32(),r.f32()};
        demand(p.x>=0&&p.z>=0&&p.x<=worldSize&&p.z<=worldSize,"Landscape point outside world");
        out.lowerBound=std::min(out.lowerBound,p.y);
        out.points.push_back(p);
    }
    out.lowerBound-=1;
    size_t memberships=0;
    for(uint32_t group=0;group<groups;++group){
        auto texturePath=[&]{
            auto path=r.string();
            if(!path.empty())demand(path.rfind("texture/",0)==0&&path.find("..")==std::string::npos&&
                path.find('\\')==std::string::npos&&path.find('\0')==std::string::npos,"Invalid landscape texture path");
            return path;
        };
        Part part;part.texture=texturePath();
        if(version==0x324d4c4f){part.detailTexture=texturePath();part.detailRepeat=r.f32();}
        auto triangles=r.count(1u<<20);
        demand(triangles>0,"Empty landscape texture group");
        r.need(size_t(triangles)*48);part.corners.reserve(size_t(triangles)*3);
        for(uint32_t t=0;t<triangles;++t){
            simd::float3 p[3];
            for(unsigned k=0;k<3;++k){
                Corner v;v.point=r.u32();demand(v.point<positions,"Invalid landscape corner");
                v.uv={r.f32(),r.f32()};v.color={r.u8(),r.u8(),r.u8(),r.u8()};
                part.corners.push_back(v);p[k]=out.points[v.point];
            }
            const auto b=p[1]-p[0],c=p[2]-p[0];
            const double det=double(b.x)*c.z-double(c.x)*b.z;
            const auto area=simd_cross(b,c);
            if(simd_length_squared(area)==0)continue;
            // The importer flips source Y. World-space front faces therefore
            // have clockwise winding, including near-vertical cliff faces.
            const auto n=-simd_normalize(area);
            const auto id=static_cast<uint32_t>(out.facets.size());
            out.facets.push_back({p[0],b,c,n,det});
            const auto lo=simd_min(p[0],simd_min(p[1],p[2])), hi=simd_max(p[0],simd_max(p[1],p[2]));
            const int x0=out.cell(lo.x), x1=out.cell(hi.x), z0=out.cell(lo.z), z1=out.cell(hi.z);
            memberships+=size_t(x1-x0+1)*(z1-z0+1);
            demand(memberships<=16u*1024*1024,"Mesh landscape spatial index too large");
            for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)out.cells[z*bins+x].push_back(id);
        }
        out.parts.push_back(std::move(part));
    }
    demand(r.p==bytes.size()&&!out.facets.empty(),"Incomplete mesh landscape");
    return out;
}
std::optional<MeshLandscape::Sample> MeshLandscape::at(float x,float z) const {
    if(!(x>=0&&z>=0&&x<=size&&z<=size))return {};
    std::optional<Sample> result;
    for(auto index:cells[cell(z)*bins+cell(x)]){
        const auto& f=facets[index];
        if(std::abs(f.det)<1e-12)continue;
        const double dx=double(x)-f.a.x,dz=double(z)-f.a.z;
        const double u=(dx*f.c.z-dz*f.c.x)/f.det,v=(f.b.x*dz-f.b.z*dx)/f.det;
        if(u< -1e-7||v< -1e-7||u+v>1.0000001)continue;
        const float y=float(f.a.y+u*f.b.y+v*f.c.y);
        if(!result||y>result->height)result=Sample{y,f.normal.y<0?-f.normal:f.normal};
    }
    return result;
}
std::optional<MeshLandscape::Hit> MeshLandscape::intersect(simd::float3 start,simd::float3 displacement) const {
    for(int axis=0;axis<3;++axis)
        if(!std::isfinite(start[axis])||!std::isfinite(displacement[axis]))return {};
    const simd::double3 origin=simd_double(start),delta=simd_double(displacement);
    double enter=0,leave=1;
    for(int axis:{0,2}){
        if(delta[axis]==0){
            if(origin[axis]<0||origin[axis]>size)return {};
        }else{
            double a=-origin[axis]/delta[axis],b=(size-origin[axis])/delta[axis];
            if(a>b)std::swap(a,b);
            enter=std::max(enter,a);leave=std::min(leave,b);
        }
    }
    if(enter>leave)return {};
    // Walk only cells on the finite segment. Faces shared by cells retain
    // the same impact fraction, so no per-shot visited array is necessary.
    int x=cell(float(origin.x+enter*delta.x)),z=cell(float(origin.z+enter*delta.z));
    const double width=double(size)/bins;
    const auto boundary=[&](int i,int axis){
        return delta[axis]==0?INFINITY:((i+(delta[axis]>0))*width-origin[axis])/delta[axis];
    };
    std::optional<Hit> hit;
    double closest=leave;
    while(x>=0&&x<bins&&z>=0&&z<bins){
        for(auto id:cells[z*bins+x]){
            const auto& f=facets[id];
            const auto b=simd_double(f.b),c=simd_double(f.c);
            const auto h=simd_cross(delta,c);
            const double determinant=simd_dot(b,h);
            if(determinant>=0)continue; // approach the authored front
            const auto offset=origin-simd_double(f.a);
            const double u=simd_dot(offset,h)/determinant;
            if(u<0||u>1)continue;
            const auto q=simd_cross(offset,b);
            const double v=simd_dot(delta,q)/determinant;
            if(v<0||u+v>1)continue;
            const double fraction=simd_dot(c,q)/determinant;
            if(fraction<enter||fraction>closest||(hit&&fraction==closest))continue;
            closest=fraction;
            hit=Hit{simd_float(origin+fraction*delta),f.normal,
                float((fraction-1)*simd_dot(simd_double(f.normal),delta))};
        }
        const double nextX=boundary(x,0),nextZ=boundary(z,2);
        if(std::min(nextX,nextZ)>closest)break;
        if(nextX<=nextZ)x+=delta.x>0?1:-1;
        if(nextZ<=nextX)z+=delta.z>0?1:-1;
    }
    return hit;
}
}
