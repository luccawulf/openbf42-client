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
        check(gaitFor(1.5f,.2f)==Gait::Walk&&gaitFor(3.9f,0)==Gait::Walk,"a forward walk");
        check(gaitFor(4.2f,0)==Gait::Run&&gaitFor(6,1)==Gait::Run,"a forward run");
        check(gaitFor(-1,0)==Gait::WalkBack&&gaitFor(-3,0)==Gait::RunBack,"backing up");
        check(gaitFor(0,-1)==Gait::WalkLeft&&gaitFor(.5f,-4)==Gait::RunLeft,"to the left");
        check(gaitFor(0,1)==Gait::WalkRight&&gaitFor(0,4)==Gait::RunRight,"to the right");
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
