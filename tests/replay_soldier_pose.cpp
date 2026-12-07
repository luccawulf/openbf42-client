// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's soldiers (0.22.7), the parts free of the engine: each vertex's joints for the GPU skin, a
// BF joint matrix in the table's frame, a head bone's soldier joint, the recording's state numbers mapped to the
// install's states, the gait by speed when the recording has no states, the held item, and the bridge's copy of
// a body's state. Hand-written values.
#include "../ios/replay_models.h"
#include "replay_recording.hpp"
#include <cmath>
#include <cstdio>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-4){return std::fabs(a-b)<e;}
using namespace bf::replay;
static bool same(Quat a,Quat b){
    const double dot=double(a.x)*b.x+double(a.y)*b.y+double(a.z)*b.z+double(a.w)*b.w;
    return near(std::fabs(dot),1,1e-4);
}
static const double pi=3.14159265358979323846;

int main(){
    { // a vertex's joints: the four strongest, merged, summing to 1
        auto j=vertexJoints({{3,.25f},{7,.75f}},0);
        check(j.joint[0]==7&&j.joint[1]==3&&near(j.weight[0],.75)&&near(j.weight[1],.25),"two joints, strongest first");
        check(near(j.weight[2],0)&&near(j.weight[3],0)&&j.joint[2]==7&&j.joint[3]==7,"unused places weigh nothing on a real joint");
        j=vertexJoints({{1,.1f},{2,.2f},{3,.3f},{4,.15f},{5,.25f}},0);
        check(j.joint[0]==3&&j.joint[1]==5&&j.joint[2]==2&&j.joint[3]==4,"the four strongest of five");
        check(near(j.weight[0]+j.weight[1]+j.weight[2]+j.weight[3],1)&&near(j.weight[0],.3/.9),"renormalised");
        j=vertexJoints({{2,.5f},{2,.3f},{4,.2f}},0);
        check(j.joint[0]==2&&near(j.weight[0],.8)&&j.joint[1]==4&&near(j.weight[1],.2),"one joint named twice is one influence");
        j=vertexJoints({{-1,1},{5,0},{6,std::nanf("")}},9);
        check(j.joint[0]==9&&near(j.weight[0],1)&&near(j.weight[1],0),"nothing usable: the still joint");
        j=vertexJoints({{4,2},{5,2}},0);
        check(near(j.weight[0],.5)&&near(j.weight[1],.5),"weights that do not sum to 1");
    }
    { // a BF joint matrix (column-major, columns where x, y, z go) in the table's frame
        const float c=float(std::cos(pi/6)),s=float(std::sin(pi/6));
        // 30 degrees about BF's x (y towards z), at (1, 2, 3)
        const float m[16]={1,0,0,0, 0,c,s,0, 0,-s,c,0, 1,2,3,1};
        const auto j=tableJoint(m);
        check(near(j.x,1)&&near(j.y,2)&&near(j.z,-3)&&near(j.scale,1),"its place, z flipped");
        const auto bf=quatFromBasis({1,0,0},{0,c,s},{0,-s,c});
        check(same({j.qx,j.qy,j.qz,j.qw},tableQuat(bf.x,bf.y,bf.z,bf.w)),"its rotation as BF's quaternions are put on the table");
        check(same({j.qx,j.qy,j.qz,j.qw},quatAxisAngle({1,0,0},float(-pi/6))),"30 degrees the other way about the table's x");
        const float scaled[16]={2,0,0,0, 0,0,2,0, 0,-2,0,0, 0,0,0,1};
        const auto k=tableJoint(scaled);
        check(near(k.scale,2)&&same({k.qx,k.qy,k.qz,k.qw},quatAxisAngle({1,0,0},float(-pi/2))),"a uniform scale kept apart");
        const auto shrunk=hiddenJoint(j);
        check(near(shrunk.scale,0)&&near(shrunk.x,1)&&near(shrunk.z,-3),"a hidden joint shrinks to nothing where it is");
    }
    { // a head bone's soldier joint: its own bound bone, else the nearest bound ancestor's
        const std::vector<int> parents{-1,0,1,1,3,0};
        check(boundJoint(parents,0,2,40)==40&&boundJoint(parents,1,2,40)==41,"bound bones are the soldier's from the first");
        check(boundJoint(parents,4,2,40)==41,"a face bone rides its bound ancestor");
        check(boundJoint(parents,5,2,40)==40,"a face bone on the root");
        check(boundJoint(parents,9,2,40)==40&&boundJoint(parents,-1,2,40)==40,"an unknown bone: the bound root");
    }
    { // the recording's state numbers to the install's states, by name, case aside
        const auto map=mapStateNames({"Lb_Stand","","LB_RUNFORWARD","Ub_Missing"},{"lb_runforward","Lb_Stand","Ub_StandAim"});
        check(map.size()==4&&map[0]==1&&map[1]==-1&&map[2]==0&&map[3]==-1,"named states found, others not");
    }
    { // the gait by speed (the engine's: 6 m/s forward, 4 back and sideways, a walk a third of each)
        check(gaitFor(0,0)==Gait::Idle&&gaitFor(.9f,0)==Gait::Idle,"standing, or slower than half a walk");
        check(gaitFor(1.5f,.2f)==Gait::Walk&&gaitFor(1.9f,0)==Gait::Walk,"a forward walk");
        // 0.22.8: players all but never walk and a recorded run is often under 4 m/s: a run from a walk's speed.
        check(gaitFor(2.1f,0)==Gait::Run&&gaitFor(4.7f,0)==Gait::Run&&gaitFor(6,1)==Gait::Run,"a forward run");
        check(gaitFor(-1,0)==Gait::WalkBack&&gaitFor(-1.5f,0)==Gait::RunBack,"backing up");
        check(gaitFor(0,-1)==Gait::WalkLeft&&gaitFor(.5f,-4)==Gait::RunLeft,"to the left");
        check(gaitFor(0,1)==Gait::WalkRight&&gaitFor(0,1.4f)==Gait::RunRight,"to the right");
        check(gaitFor(0,.5f)==Gait::Idle,"too slow sideways");
        check(!gaitLowerStates(Gait::Walk).empty()&&std::string(gaitLowerStates(Gait::Walk).back())=="Lb_RunForward","a walk without its own clip runs");
        check(std::string(gaitLowerStates(Gait::Idle).front())=="Lb_Stand"&&std::string(gaitUpperStates(Gait::Idle).front())=="Ub_StandAim","standing aims");
        GaitFilter filter;
        check(filter.update(int(Gait::Run),10)==int(Gait::Run),"the first reading shows at once");
        check(filter.update(int(Gait::Idle),10.1)==int(Gait::Run),"a change waits");
        check(filter.update(int(Gait::Run),10.15)==int(Gait::Run)&&filter.update(int(Gait::Idle),10.2)==int(Gait::Run),"a flicker restarts the wait");
        check(filter.update(int(Gait::Idle),10.45)==int(Gait::Idle),"a change that lasts shows");
        check(filter.update(int(Gait::Run),5)==int(Gait::Run),"back in time: at once");
    }
    { // the held item: the recorded slot when the kit has it, else the kit's main weapon
        check(heldSlot(1,{1,2,3},3)==1&&heldSlot(7,{1,2,3},3)==3&&heldSlot(-1,{1,2,3},3)==3,"the recorded slot or the main one");
    }
    { // 0.22.8: a vertex's joints keep each joint's place for it; a joint named twice keeps their weighted mean
        const std::vector<std::array<float,3>> places{{1,0,0},{0,2,0},{0,0,4}};
        auto j=vertexJoints({{3,.2f},{7,.6f},{3,.2f}},0,&places);
        check(j.placed&&j.joint[0]==7&&j.joint[1]==3&&near(j.weight[0],.6)&&near(j.weight[1],.4),"merged as before");
        check(near(j.local[0][1],2)&&near(j.local[1][0],.5)&&near(j.local[1][2],2),"the places: the strongest's, and the twice-named one's mean");
        check(!vertexJoints({{3,1}},0).placed,"without places none are kept");
    }
    { // 0.22.8: the skin's bind frames refitted so a GPU skin moves each vertex as the engine's SkinnedMesh does
        uint32_t seed=12345;
        auto rnd=[&seed]{seed=seed*1103515245u+12345u;return float((seed>>8)&0xffff)/65535.f*2-1;}; // -1..1
        auto rigid=[](Quat q,std::array<float,3> t){Rigid r;r.q=quatNormalized(q);r.t=t;return r;};
        // Where the skins were made (A) and the skeleton's rest (B): joints 1 and 2 turned and moved a little.
        const std::vector<Rigid> made{rigid(quatAxisAngle({0,1,0},.3f),{0,.9f,0}),rigid(quatAxisAngle({1,0,0},-.4f),{.2f,.6f,.05f}),
                                      rigid(quatAxisAngle({0,0,1},.7f),{.25f,.2f,.1f})};
        std::vector<Rigid> rest=made;
        rest[1]=rigid(quatMul(quatAxisAngle({0,0,1},float(15*pi/180)),made[1].q),{.21f,.63f,.04f});
        rest[2]=rigid(quatMul(quatAxisAngle({1,1,0},float(10*pi/180)),made[2].q),{.26f,.18f,.12f});
        std::vector<SkinVertex> shared;
        for(int i=0;i<80;++i){
            SkinVertex v;v.count=2;v.joint={i<40?0:1,i<40?1:2,0,0};
            const float w=.2f+.6f*(rnd()*.5f+.5f);v.weight={w,1-w,0,0};
            const auto& a=made[size_t(v.joint[0])];
            const std::array<float,3> place{a.t[0]+.1f*rnd(),a.t[1]+.1f*rnd(),a.t[2]+.1f*rnd()};
            for(int k=0;k<2;++k)v.local[size_t(k)]=rigidUnapply(made[size_t(v.joint[size_t(k)])],place);
            shared.push_back(v);
        }
        float before=0;
        for(const auto& v:shared)before=std::max(before,skinSpread(rest,v));
        check(before>.01f,"at the skeleton's rest the bones' places disagree by centimetres (as the game's skins do)");
        std::vector<Rigid> fitted=rest;
        fitSkinBinds(fitted,shared);
        float after=0;
        for(const auto& v:shared)after=std::max(after,skinSpread(fitted,v));
        check(after<2e-4f,"fitted, every shared vertex's places agree");
        // Posed anyhow, the GPU's one-place skin is the engine's per-bone sum; 0.22.7's mean at rest was not.
        const std::vector<Rigid> pose{rigid(quatAxisAngle({0,1,0},1.f),{1,.9f,-2}),rigid(quatAxisAngle({1,0,0},.8f),{1.3f,.5f,-2}),
                                      rigid(quatAxisAngle({0,0,1},-1.1f),{1.1f,.1f,-1.7f})};
        float worst=0,worstOld=0;
        for(const auto& v:shared){
            std::array<double,3> engine{0,0,0},gpu{0,0,0},old{0,0,0};
            const auto place=skinPlace(fitted,v),mean=skinPlace(rest,v);
            for(int k=0;k<2;++k){
                const auto j=size_t(v.joint[size_t(k)]);const double w=v.weight[size_t(k)];
                const auto e=rigidApply(pose[j],v.local[size_t(k)]);
                const auto g=rigidApply(pose[j],rigidUnapply(fitted[j],place));
                const auto o=rigidApply(pose[j],rigidUnapply(rest[j],mean));
                for(int c=0;c<3;++c){engine[size_t(c)]+=w*e[size_t(c)];gpu[size_t(c)]+=w*g[size_t(c)];old[size_t(c)]+=w*o[size_t(c)];}
            }
            auto apart=[](const std::array<double,3>& a,const std::array<double,3>& b){return float(std::sqrt((a[0]-b[0])*(a[0]-b[0])+(a[1]-b[1])*(a[1]-b[1])+(a[2]-b[2])*(a[2]-b[2])));};
            worst=std::max(worst,apart(engine,gpu));worstOld=std::max(worstOld,apart(engine,old));
        }
        check(worst<3e-4f,"posed, the fitted GPU skin is the engine's to a fraction of a millimetre");
        check(worstOld>.003f,"(0.22.7's skin was millimetres to centimetres off)");
        // A joint no shared vertex names keeps its frame; one with fewer than three only moves.
        std::vector<Rigid> lone{rest[0],rest[1],rest[2],rigid(quatAxisAngle({0,1,0},.5f),{3,3,3})};
        fitSkinBinds(lone,{shared[0]});
        check(same(lone[3].q,quatAxisAngle({0,1,0},.5f))&&near(lone[3].t[0],3),"an unnamed joint stays");
        check(same(lone[1].q,rest[1].q)&&skinSpread(lone,shared[0])<1e-4f,"two joints and one vertex: placed, not turned");
    }
    { // the bridge's copy of a body's state
        const auto rec=Recording::parse(
            "{\"k\":\"h\",\"v\":5,\"hz\":30}\n"
            "{\"k\":\"o\",\"t\":1,\"id\":7,\"tmpl\":\"USSoldier\"}\n"
            "{\"k\":\"s\",\"t\":1,\"o\":[[7,0,0,0,0,0,0,1]]}\n"
            "{\"k\":\"st\",\"t\":1.5,\"o\":[[7,10,20,2,-3,4,32]]}\n");
        OBRSoldierState out{};
        check(copySoldierState(rec,7,1,&out)==0,"none before the first record");
        check(copySoldierState(rec,7,2,&out)==1&&out.lower==10&&out.upper==20&&out.item==4&&out.bits==32,"its states, item and bits");
        check(near(out.pitch,2)&&near(out.twist,-3)&&near(out.t,1.5)&&near(out.lowerSince,1.5)&&near(out.born,1),"its aim and times");
        check(copySoldierState(rec,7,2,nullptr)==0,"no place to write");
    }
    if(failures){std::printf("replay_soldier_pose: %d failed\n",failures);return 1;}
    std::printf("replay_soldier_pose: all passed\n");
    return 0;
}
