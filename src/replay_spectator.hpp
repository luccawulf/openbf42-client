// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Replay Table (0.22.9): a player's spectator camera, drawn as RefractorForge draws a collaborator's camera
// (RefractorForge, GPL-3.0: RefractorForge.Render/MarkerMeshes.cs PeerCamera and Extrude, and the viewer's cone
// and marker size in RefractorForge.Viewer/Program.cs). A camera body 1.0 wide, 0.7 tall and 0.85 deep with an
// octagonal lens of radius 0.22 standing 0.3 proud of the front; a see-through cone from the lens to a rectangle
// 3.5 body widths out, 60 x 38 degrees, outlined. RefractorForge looks down +z; the table looks down -z (BF's z is
// flipped there), so the shapes are turned to the table here: z negated, each triangle's order reversed.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bf::replay {

struct SpectatorMesh {std::vector<float> positions,normals;std::vector<uint32_t> indices;};

namespace spectator {
inline void push(SpectatorMesh& m,float x,float y,float z,float nx,float ny,float nz){
    m.positions.insert(m.positions.end(),{x,y,z});m.normals.insert(m.normals.end(),{nx,ny,nz});
}
// One convex outline between two z planes (RefractorForge's Extrude): two fan caps and a wall per edge, each wall
// with its own vertices so the silhouette stays sharp. Outward faces, counter-clockwise seen from outside.
inline void extrude(SpectatorMesh& m,std::vector<std::array<float,2>> poly,float z0,float z1){
    double area=0;
    for(size_t i=0;i<poly.size();++i){const auto& a=poly[i];const auto& c=poly[(i+1)%poly.size()];area+=double(a[0])*c[1]-double(c[0])*a[1];}
    if(area<0)std::reverse(poly.begin(),poly.end());
    const auto n0=uint32_t(poly.size());
    uint32_t b=uint32_t(m.positions.size()/3);
    for(const auto& q:poly)push(m,q[0],q[1],z1,0,0,1);
    for(const auto& q:poly)push(m,q[0],q[1],z0,0,0,-1);
    for(uint32_t i=1;i+1<n0;++i)m.indices.insert(m.indices.end(),{b,b+i,b+i+1});
    for(uint32_t i=1;i+1<n0;++i)m.indices.insert(m.indices.end(),{b+n0,b+n0+i+1,b+n0+i});
    for(uint32_t i=0;i<n0;++i){
        const auto& a=poly[i];const auto& c=poly[(i+1)%n0];
        float nx=c[1]-a[1],ny=a[0]-c[0];const float l=std::sqrt(nx*nx+ny*ny);nx/=l;ny/=l;
        const uint32_t w=uint32_t(m.positions.size()/3);
        push(m,a[0],a[1],z1,nx,ny,0);push(m,c[0],c[1],z1,nx,ny,0);push(m,c[0],c[1],z0,nx,ny,0);push(m,a[0],a[1],z0,nx,ny,0);
        m.indices.insert(m.indices.end(),{w,w+2,w+1,w,w+3,w+2});
    }
}
// RefractorForge's space (+z the view) to the table's (-z the view): a mirror, so the triangles turn round too.
inline SpectatorMesh toTable(SpectatorMesh m){
    for(size_t i=2;i<m.positions.size();i+=3){m.positions[i]=-m.positions[i];m.normals[i]=-m.normals[i];}
    for(size_t t=0;t+2<m.indices.size();t+=3)std::swap(m.indices[t+1],m.indices[t+2]);
    return m;
}
// The cone's lens point and far corners in RefractorForge's space (Program.cs: L(0, 0, 0.55), L(±2.02, ±1.26, 4.05)).
inline std::array<std::array<float,3>,5> conePoints(){
    return {{{0,0,.55f},{-2.02f,-1.26f,4.05f},{2.02f,-1.26f,4.05f},{2.02f,1.26f,4.05f},{-2.02f,1.26f,4.05f}}};
}
}

// The camera itself (body and lens), in the table's frame, looking down -z, 1 unit = 1 m at scale 1.
inline SpectatorMesh spectatorCamera(){
    SpectatorMesh m;
    spectator::extrude(m,{{-.5f,-.35f},{.5f,-.35f},{.5f,.35f},{-.5f,.35f}},-.6f,.25f);
    std::vector<std::array<float,2>> lens(8);
    for(size_t i=0;i<lens.size();++i){
        const float t=(float(i)+.5f)/float(lens.size())*6.2831853f;
        lens[i]={std::cos(t)*.22f,std::sin(t)*.22f};
    }
    spectator::extrude(m,lens,.25f,.55f);
    return spectator::toTable(std::move(m));
}

// The see-through cone: its four sides, both ways round so it shows from inside and out (RefractorForge turns
// culling off for it), drawn at 0.16 opacity.
inline SpectatorMesh spectatorCone(){
    SpectatorMesh m;
    const auto p=spectator::conePoints();
    for(int i=1;i<=4;++i){
        const auto& a=p[size_t(i)];const auto& b=p[size_t(i%4+1)];
        const uint32_t base=uint32_t(m.positions.size()/3);
        for(const auto* v:{&p[0],&a,&b})spectator::push(m,(*v)[0],(*v)[1],(*v)[2],0,0,1);
        m.indices.insert(m.indices.end(),{base,base+1,base+2,base,base+2,base+1});
    }
    return spectator::toTable(std::move(m));
}

// The cone's outline (RefractorForge draws it as lines at 0.85 opacity; RealityKit has no lines, so each is a
// thin square rod `width` across): the four edges from the lens and the far rectangle.
inline SpectatorMesh spectatorConeEdges(float width=.05f){
    SpectatorMesh m;
    const auto p=spectator::conePoints();
    auto rod=[&](const std::array<float,3>& a,const std::array<float,3>& b){
        float d[3]={b[0]-a[0],b[1]-a[1],b[2]-a[2]};
        const float l=std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);for(auto& c:d)c/=l;
        const float up[3]={std::fabs(d[1])>.9f?1.f:0.f,std::fabs(d[1])>.9f?0.f:1.f,0};
        float s[3]={d[1]*up[2]-d[2]*up[1],d[2]*up[0]-d[0]*up[2],d[0]*up[1]-d[1]*up[0]};
        const float sl=std::sqrt(s[0]*s[0]+s[1]*s[1]+s[2]*s[2]);for(auto& c:s)c/=sl;
        const float u[3]={d[1]*s[2]-d[2]*s[1],d[2]*s[0]-d[0]*s[2],d[0]*s[1]-d[1]*s[0]};
        const float h=width*.5f;
        // Four sides of the rod, each a quad facing out along +s, +u, -s, -u.
        const float sides[4][3]={{s[0],s[1],s[2]},{u[0],u[1],u[2]},{-s[0],-s[1],-s[2]},{-u[0],-u[1],-u[2]}};
        for(int k=0;k<4;++k){
            const float* n=sides[k];const float* q=sides[(k+1)%4];
            const uint32_t base=uint32_t(m.positions.size()/3);
            // The face's corners: centre line offset by h along n, and ±h along the next side q.
            for(const auto* end:{&a,&b})for(const float sign:{-1.f,1.f})
                spectator::push(m,(*end)[0]+h*(n[0]+sign*q[0]),(*end)[1]+h*(n[1]+sign*q[1]),(*end)[2]+h*(n[2]+sign*q[2]),n[0],n[1],n[2]);
            // base: a-minus, a-plus, b-minus, b-plus; wound so the face points along n (d x q is -n here).
            m.indices.insert(m.indices.end(),{base,base+3,base+2,base,base+1,base+3});
        }
    };
    for(int i=1;i<=4;++i){rod(p[0],p[size_t(i)]);rod(p[size_t(i)],p[size_t(i%4+1)]);}
    return spectator::toTable(std::move(m));
}

// How big the camera is drawn, in map metres: RefractorForge's clamp(distance x 0.012, 1.5, 14) x 2.2, a steady
// size on screen. The table has no camera of its own: the wearer's eye is taken as `viewer` metres from the table,
// so the distance in map metres is viewer / (table metres per map metre).
inline float spectatorScale(float tableMetresPerMapMetre,float viewer=.7f){
    const float distance=tableMetresPerMapMetre>0?viewer/tableMetresPerMapMetre:1e6f;
    return std::clamp(distance*.012f,1.5f,14.f)*2.2f;
}

// Six times the signed volume (the divergence sum): positive when every face winds outward.
inline double spectatorSignedVolume6(const SpectatorMesh& m){
    double sum=0;
    auto at=[&](uint32_t i){return std::array<double,3>{m.positions[i*3],m.positions[i*3+1],m.positions[i*3+2]};};
    for(size_t t=0;t+2<m.indices.size();t+=3){
        const auto a=at(m.indices[t]),b=at(m.indices[t+1]),c=at(m.indices[t+2]);
        const double u[3]={b[0]-a[0],b[1]-a[1],b[2]-a[2]},v[3]={c[0]-a[0],c[1]-a[1],c[2]-a[2]};
        sum+=a[0]*(u[1]*v[2]-u[2]*v[1])+a[1]*(u[2]*v[0]-u[0]*v[2])+a[2]*(u[0]*v[1]-u[1]*v[0]);
    }
    return sum;
}

}
