// SPDX-License-Identifier: GPL-3.0-or-later
// Offline rasterizer for the original irregular triangle mesh. This conversion
// is independent of the client's renderer and never runs inside the game.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

struct Corner { float x,y,z,u,v; };
struct Triangle { Corner a,b,c; int texture; uint32_t color; };
struct Texture { const uint8_t* rgba; int width,height; };

static int wrap(int value,int size) { const int m=value%size; return m<0?m+size:m; }

extern "C" int bake_ce_terrain(const Triangle* tris,int count,const Texture* textures,
                                int side,float worldSize,float* heights,uint8_t* rgb,uint8_t* coverage) {
    const double grid=side/double(worldSize), center=rgb?.5:0.;
    const int pixels=side*side;
    std::fill(heights,heights+pixels,-std::numeric_limits<float>::infinity());
    std::fill(coverage,coverage+pixels,0);
    for(int i=0;i<count;++i) {
        const auto& t=tris[i];
        const auto &a=t.a,&b=t.b,&c=t.c;
        const double ax=a.x*grid-center, az=a.z*grid-center;
        const double bx=b.x*grid-center, bz=b.z*grid-center;
        const double cx=c.x*grid-center, cz=c.z*grid-center;
        const double det=(bx-ax)*(cz-az)-(cx-ax)*(bz-az);
        if(std::abs(det)<1e-10)continue;
        const int x0=std::max(0,int(std::ceil(std::min({ax,bx,cx})-1e-6)));
        const int x1=std::min(side-1,int(std::floor(std::max({ax,bx,cx})+1e-6)));
        const int z0=std::max(0,int(std::ceil(std::min({az,bz,cz})-1e-6)));
        const int z1=std::min(side-1,int(std::floor(std::max({az,bz,cz})+1e-6)));
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
            const double l=((x-ax)*(cz-az)-(z-az)*(cx-ax))/det;
            const double m=((bx-ax)*(z-az)-(bz-az)*(x-ax))/det;
            if(l < -1e-7 || m < -1e-7 || l+m>1.0000001)continue;
            const int p=z*side+x;
            const float h=a.y+l*(b.y-a.y)+m*(c.y-a.y);
            if(h<heights[p])continue;
            heights[p]=h;coverage[p]=1;
            if(!rgb)continue;
            if(t.texture<0){
                for(int k=0;k<3;++k)rgb[3*p+k]=uint8_t(t.color>>(k*8));
                continue;
            }
            const auto& tex=textures[t.texture];
            const double u=a.u+l*(b.u-a.u)+m*(c.u-a.u);
            const double v=a.v+l*(b.v-a.v)+m*(c.v-a.v);
            const double tx=(u-std::floor(u))*tex.width-.5,ty=(v-std::floor(v))*tex.height-.5;
            const int ix=int(std::floor(tx)),iy=int(std::floor(ty));
            const double dx=tx-ix,dy=ty-iy;
            const int xA=wrap(ix,tex.width),xB=wrap(ix+1,tex.width);
            const int yA=wrap(iy,tex.height)*tex.width,yB=wrap(iy+1,tex.height)*tex.width;
            for(int k=0;k<3;++k){
                const auto* col=tex.rgba+k;
                const double a0=col[4*(yA+xA)]*(1-dx)+col[4*(yA+xB)]*dx;
                const double a1=col[4*(yB+xA)]*(1-dx)+col[4*(yB+xB)]*dx;
                rgb[3*p+k]=uint8_t(std::lround(a0*(1-dy)+a1*dy));
            }
        }
    }
    // BF1942 requires a complete square. Extend the closest boundary sample
    // across the unused border. Preserve original coverage separately.
    std::vector<int> q;
    std::vector<uint8_t> filled(coverage,coverage+pixels);
    for(int i=0;i<pixels;++i)if(coverage[i]){
        const int x=i%side,z=i/side;
        if((x&&!coverage[i-1])||(z&&!coverage[i-side])||
           (x+1<side&&!coverage[i+1])||(z+1<side&&!coverage[i+side]))q.push_back(i);
    }
    if(q.empty()&&!coverage[0])return 0;
    for(size_t i=0;i<q.size();++i){
        const int from=q[i],x=from%side,z=from/side;
        auto extend=[&](int to){
            if(filled[to])return;
            filled[to]=1;heights[to]=heights[from];q.push_back(to);
            if(rgb)std::copy_n(rgb+3*from,3,rgb+3*to);
        };
        if(x)extend(from-1);
        if(x+1<side)extend(from+1);
        if(z)extend(from-side);
        if(z+1<side)extend(from+side);
    }
    return 1;
}
