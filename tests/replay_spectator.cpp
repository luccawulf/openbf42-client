// SPDX-License-Identifier: GPL-3.0-or-later
// The spectator camera's shapes (0.22.9, src/replay_spectator.hpp): RefractorForge's camera, turned to the table.
#include "replay_spectator.hpp"
#include <cstdio>
using namespace bf::replay;
static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-4){return std::fabs(a-b)<e;}
// Every triangle's own normal agrees with the normals stored at its corners (so it faces where it is lit from).
static bool facesOut(const SpectatorMesh& m){
    for(size_t t=0;t+2<m.indices.size();t+=3){
        const uint32_t i0=m.indices[t],i1=m.indices[t+1],i2=m.indices[t+2];
        float u[3],v[3];for(int k=0;k<3;++k){u[k]=m.positions[i1*3+k]-m.positions[i0*3+k];v[k]=m.positions[i2*3+k]-m.positions[i0*3+k];}
        const float n[3]={u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
        if(n[0]*m.normals[i0*3]+n[1]*m.normals[i0*3+1]+n[2]*m.normals[i0*3+2]<=0)return false;
    }
    return true;
}
int main(){
    { // camera
        const auto c=spectatorCamera();
        check(!c.indices.empty()&&c.positions.size()==c.normals.size(),"a mesh with a normal per vertex");
        check(spectatorSignedVolume6(c)>0,"every face winds outward after the turn to the table (no face culls away)");
        check(facesOut(c),"each triangle faces the way its normals say");
        float lo[3]={1e9f,1e9f,1e9f},hi[3]={-1e9f,-1e9f,-1e9f};
        for(size_t i=0;i<c.positions.size();i+=3)for(int k=0;k<3;++k){lo[k]=std::min(lo[k],c.positions[i+k]);hi[k]=std::max(hi[k],c.positions[i+k]);}
        check(near(lo[0],-.5f)&&near(hi[0],.5f)&&near(lo[1],-.35f)&&near(hi[1],.35f),"body 1.0 wide and 0.7 tall");
        check(near(lo[2],-.55f)&&near(hi[2],.6f),"the lens is the -z extreme (the table's forward), the body's back at +0.6");
        bool lensOnAxis=false;
        for(size_t i=0;i<c.positions.size();i+=3)if(near(c.positions[i+2],-.55f)&&std::fabs(c.positions[i])<.23f&&std::fabs(c.positions[i+1])<.23f)lensOnAxis=true;
        check(lensOnAxis,"the lens sits on the axis");
    }
    { // cone
        const auto k=spectatorCone();
        check(k.indices.size()==24,"four sides, each both ways round");
        bool apex=false,far=false;
        for(size_t i=0;i<k.positions.size();i+=3){
            if(near(k.positions[i],0)&&near(k.positions[i+1],0)&&near(k.positions[i+2],-.55f))apex=true;
            if(near(k.positions[i],2.02f)&&near(k.positions[i+1],1.26f)&&near(k.positions[i+2],-4.05f))far=true;
        }
        check(apex&&far,"from the lens to the far rectangle 3.5 body widths ahead (-z)");
        const auto e=spectatorConeEdges(.05f);
        check(e.indices.size()==8*4*6,"eight rods, four sides of two triangles each");
        check(facesOut(e),"the rods' sides face outward");
    }
    { // scale
        check(near(spectatorScale(1.f),1.5f*2.2f),"at life size: RefractorForge's smallest, 3.3 m");
        check(near(spectatorScale(.0005f),14.f*2.2f),"far out on the table: its largest, 30.8 m");
        check(near(spectatorScale(.7f/500.f),500*.012f*2.2f,1e-3),"between: 0.012 of the distance, times 2.2");
        check(near(spectatorScale(0),14.f*2.2f),"no zoom yet: the largest, not a division by zero");
    }
    std::printf(failures?"replay_spectator: %d failed\n":"replay_spectator: all passed\n",failures);
    return failures?1:0;
}
