// SPDX-License-Identifier: GPL-3.0-or-later
#include "royale_rooms.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace bf {
namespace {
constexpr float cell=.5f,pad=1.5f;
constexpr float room=1.8f,step=.65f;        // a standing man, and what he walks up in half a metre of stairs
constexpr float knee=.55f,head=1.5f;        // a wall between those stops him
constexpr float flat=.62f;                  // steeper than this is a wall, not a floor
constexpr float smallest=9;                 // square metres
struct Span {float low,high;};
struct Place {float y;bool reached=false;};
}
std::vector<RoyaleRoom> royaleRooms(const RoyaleHouse& house,const std::function<float(float,float)>& ground,float spacing){
    const float left=house.box.low.x-pad,front=house.box.low.z-pad;
    const int w=int(std::ceil((house.box.high.x+pad-left)/cell)),d=int(std::ceil((house.box.high.z+pad-front)/cell));
    if(w<8||d<8||w>800||d>800||house.box.high.y-house.box.low.y<2)return {};
    const auto index=[&](int x,int z){return size_t(z)*size_t(w)+size_t(x);};
    const auto at=[&](int x,int z){return simd::float2{left+(float(x)+.5f)*cell,front+(float(z)+.5f)*cell};};
    std::vector<std::vector<float>> levels(size_t(w)*size_t(d));            // every surface over a cell, floor or ceiling
    std::vector<std::vector<Span>> east(levels.size()),north(levels.size()); // walls between a cell and the next
    std::vector<std::vector<float>> floors(levels.size());
    for(const auto& t:house.triangles){
        const simd::float3 across=simd::cross(t[1]-t[0],t[2]-t[0]);const float size=simd::length(across);if(!(size>1e-6f))continue;
        const float up=std::fabs(across.y)/size;
        const float lowX=std::min({t[0].x,t[1].x,t[2].x}),highX=std::max({t[0].x,t[1].x,t[2].x});
        const float lowZ=std::min({t[0].z,t[1].z,t[2].z}),highZ=std::max({t[0].z,t[1].z,t[2].z});
        const int x0=std::max(0,int(std::floor((lowX-left)/cell-.5f))),x1=std::min(w-1,int(std::ceil((highX-left)/cell-.5f)));
        const int z0=std::max(0,int(std::floor((lowZ-front)/cell-.5f))),z1=std::min(d-1,int(std::ceil((highZ-front)/cell-.5f)));
        if(x0>x1||z0>z1)continue;
        if(up>.1f)for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
            const auto p=at(x,z);bool in=true;float sign=0;
            for(int e=0;e<3&&in;++e){
                const auto& a=t[size_t(e)];const auto& b=t[size_t((e+1)%3)];
                const float side=(b.x-a.x)*(p.y-a.z)-(b.z-a.z)*(p.x-a.x);
                if(std::fabs(side)<1e-4f)continue;
                if(sign==0)sign=side;else if(sign*side<0)in=false;
            }
            if(!in)continue;
            const float y=t[0].y-((p.x-t[0].x)*across.x+(p.y-t[0].z)*across.z)/across.y;
            levels[index(x,z)].push_back(y);if(up>=flat)floors[index(x,z)].push_back(y);
        }
        if(up>=flat)continue;
        // A wall: where it cuts the lines from one cell's middle to the next.
        const auto cut=[&](int axis,int from,int to,int other,float base,float otherBase,std::vector<std::vector<Span>>& walls){
            for(int line=from;line<=to;++line){
                const float at2=base+(float(line)+.5f)*cell;std::array<simd::float2,2> ends;int found=0;
                for(int e=0;e<3&&found<2;++e){
                    const auto a=t[size_t(e)],b=t[size_t((e+1)%3)];const float pa=axis?a.z:a.x,pb=axis?b.z:b.x;
                    if((pa<at2)==(pb<at2))continue;
                    const float s=(at2-pa)/(pb-pa);const auto c=a+(b-a)*s;ends[size_t(found++)]={axis?c.x:c.z,c.y};
                }
                if(found<2)continue;
                if(ends[0].x>ends[1].x)std::swap(ends[0],ends[1]);
                const float first=(ends[0].x-otherBase)/cell-.5f,last=(ends[1].x-otherBase)/cell-.5f;
                for(int n=std::max(0,int(std::floor(first)));n<=std::min(other-2,int(std::floor(last)));++n){
                    const float run=last-first;
                    const auto height=[&](float where){return run>1e-5f?ends[0].y+(ends[1].y-ends[0].y)*std::clamp((where-first)/run,0.f,1.f):0.f;};
                    const float a=run>1e-5f?height(float(n)):ends[0].y,b=run>1e-5f?height(float(n)+1):ends[1].y;
                    walls[axis?index(n,line):index(line,n)].push_back({std::min(a,b),std::max(a,b)});
                }
            }
        };
        cut(1,z0,z1,w,front,left,east);   // lines along x, at one z
        cut(0,x0,x1,d,left,front,north);  // lines along z, at one x
    }
    // Where one can stand: on the ground or a floor, with room over it.
    std::vector<std::vector<Place>> places(levels.size());std::vector<float> land(levels.size());
    const auto over=[&](size_t n,float y){float next=1e9f;for(const float l:levels[n])if(l>y+.12f)next=std::min(next,l);return next;};
    for(int z=0;z<d;++z)for(int x=0;x<w;++x){
        const size_t n=index(x,z);const auto p=at(x,z);land[n]=ground(p.x,p.y);
        auto candidates=floors[n];candidates.push_back(land[n]);std::sort(candidates.begin(),candidates.end());float last=-1e9f;
        for(const float y:candidates){
            if(y<land[n]-.05f&&y<house.box.low.y-.5f)continue;
            if(y-last<.12f){if(!places[n].empty()&&places[n].back().y==last&&over(n,y)-y>=room)places[n].back().y=last=y;continue;}
            const float above=std::min(over(n,y),land[n]>y+.12f?land[n]:1e9f);if(above-y<room)continue;
            places[n].push_back({y});last=y;
        }
    }
    const auto open=[&](int x,int z,int nx,int nz,float from,float to){
        const auto& walls=nx!=x?east[index(std::min(x,nx),z)]:north[index(x,std::min(z,nz))];
        const float y=std::max(from,to);
        return std::none_of(walls.begin(),walls.end(),[&](const Span& s){return s.high>y+knee&&s.low<y+head;});
    };
    struct Step {int x,z;size_t place;};std::vector<Step> queue;
    const auto reach=[&](int x,int z,size_t n){auto& p=places[index(x,z)][n];if(!p.reached){p.reached=true;queue.push_back({x,z,n});}};
    for(int z=0;z<d;++z)for(int x=0;x<w;++x){
        if(x&&z&&x!=w-1&&z!=d-1)continue;
        const size_t n=index(x,z);for(size_t i=0;i<places[n].size();++i)if(std::fabs(places[n][i].y-land[n])<.15f&&over(n,places[n][i].y)>1e8f)reach(x,z,i);
    }
    size_t done=0;std::vector<bool> climbed(house.ladders.size(),false);
    const auto walk=[&]{
        for(;done<queue.size();++done){
            const auto s=queue[done];const float y=places[index(s.x,s.z)][s.place].y;
            for(const auto& [dx,dz]:{std::pair{1,0},{-1,0},{0,1},{0,-1}}){
                const int x=s.x+dx,z=s.z+dz;if(x<0||z<0||x>=w||z>=d)continue;
                auto& next=places[index(x,z)];
                for(size_t i=0;i<next.size();++i)if(!next[i].reached&&std::fabs(next[i].y-y)<=step&&open(s.x,s.z,x,z,y,next[i].y))reach(x,z,i);
            }
        }
    };
    walk();
    for(bool more=true;more;){ // a ladder leads from any end one can stand at to every other floor beside it
        more=false;
        for(size_t l=0;l<house.ladders.size();++l){
            if(climbed[l])continue;const auto& b=house.ladders[l];bool foot=false;
            const int x0=std::max(0,int((b.low.x-1-left)/cell)),x1=std::min(w-1,int((b.high.x+1-left)/cell));
            const int z0=std::max(0,int((b.low.z-1-front)/cell)),z1=std::min(d-1,int((b.high.z+1-front)/cell));
            const auto beside=[&](const Place& p){return p.y>b.low.y-1.2f&&p.y<b.high.y+1.2f;};
            for(int z=z0;z<=z1&&!foot;++z)for(int x=x0;x<=x1&&!foot;++x)for(const auto& p:places[index(x,z)])if(p.reached&&beside(p)){foot=true;break;}
            if(!foot)continue;
            climbed[l]=more=true;
            for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)for(size_t i=0;i<places[index(x,z)].size();++i)if(beside(places[index(x,z)][i]))reach(x,z,i);
        }
        walk();
    }
    // Indoors: a ceiling over it and walls in nearly every direction, in a room one can call a room.
    struct Inside {int x,z;float y;bool seen=false;};std::vector<Inside> inside;std::vector<std::vector<size_t>> here(levels.size());
    for(int z=1;z+1<d;++z)for(int x=1;x+1<w;++x)for(const auto& p:places[index(x,z)]){
        if(!p.reached||over(index(x,z),p.y)-p.y>9)continue;
        int walls=0;
        for(const auto& [dx,dz]:{std::pair{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1},{0,-1},{1,-1}}){
            int cx=x,cz=z;bool hit=false;
            for(int n=0;n<30&&!hit;++n){ // fifteen metres, or twenty on the slant
                if(dx){if(cx+dx<0||cx+dx>=w)break;hit=!open(cx,cz,cx+dx,cz,p.y,p.y);cx+=dx;}
                if(dz&&!hit){if(cz+dz<0||cz+dz>=d)break;hit=!open(cx,cz,cx,cz+dz,p.y,p.y);cz+=dz;}
            }
            walls+=hit;
        }
        if(walls>=6){here[index(x,z)].push_back(inside.size());inside.push_back({x,z,p.y});}
    }
    std::vector<RoyaleRoom> out;
    for(size_t start=0;start<inside.size();++start){
        if(inside[start].seen)continue;
        std::vector<size_t> part{start};inside[start].seen=true;
        for(size_t n=0;n<part.size();++n){
            const auto i=inside[part[n]];
            for(const auto& [dx,dz]:{std::pair{1,0},{-1,0},{0,1},{0,-1}})for(const size_t o:here[index(i.x+dx,i.z+dz)])
                if(!inside[o].seen&&std::fabs(inside[o].y-i.y)<=step){inside[o].seen=true;part.push_back(o);}
        }
        if(float(part.size())*cell*cell<smallest)continue; // a hollow in the rubble
        std::sort(part.begin(),part.end());
        for(const size_t n:part){
            const auto i=inside[n];bool level=true; // not against a wall or on a stair
            for(int dz=-1;dz<=1&&level;++dz)for(int dx=-1;dx<=1&&level;++dx){
                const auto& next=places[index(i.x+dx,i.z+dz)];
                level=std::any_of(next.begin(),next.end(),[&](const Place& o){return o.reached&&std::fabs(o.y-i.y)<.2f;});
            }
            if(!level||!open(i.x,i.z,i.x+1,i.z,i.y,i.y)||!open(i.x-1,i.z,i.x,i.z,i.y,i.y)||!open(i.x,i.z,i.x,i.z+1,i.y,i.y)||!open(i.x,i.z-1,i.x,i.z,i.y,i.y))continue;
            const auto where=at(i.x,i.z);
            if(std::any_of(out.begin(),out.end(),[&](const RoyaleRoom& o){return std::fabs(o.at.y-i.y)<1.5f&&simd::distance(simd::float2{o.at.x,o.at.z},where)<spacing;}))continue;
            out.push_back({simd::float3{where.x,i.y,where.y},i.y-land[index(i.x,i.z)]});
        }
    }
    return out;
}
}
