// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's moving parts (0.22.7): recorded parts matched to a model's groups, the groups posed
// (recorded rotations, wheels, propellers), and the parts handed across the C bridge. Hand-written values.
#include "../ios/replay_models.h"
#include "replay_recording.hpp"
#include <cmath>
#include <cstdio>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-4){return std::fabs(a-b)<e;}
using namespace bf::replay;
static bool same(Quat a,Quat b){ // the same rotation (q and -q)
    const double dot=double(a.x)*b.x+double(a.y)*b.y+double(a.z)*b.z+double(a.w)*b.w;
    return near(std::fabs(dot),1,1e-4);
}
static bool at(std::array<float,3> v,double x,double y,double z){return near(v[0],x)&&near(v[1],y)&&near(v[2],z);}
static const double pi=3.14159265358979323846;

int main(){
    { // quaternions
        const auto q=quatFromBasis({0,0,-1},{0,1,0},{1,0,0}); // 90 degrees about y
        check(same(q,{0,float(std::sqrt(.5)),0,float(std::sqrt(.5))}),"a basis's rotation");
        check(at(quatRotate(q,{1,0,0}),0,0,-1),"x turned to -z");
        const auto r=quatAxisAngle({0,2,0},float(pi/2));
        check(same(r,q),"the same from an axis and an angle");
        check(same(quatMul(q,quatConj(q)),Quat{}),"a rotation and its inverse");
        const auto t=tableQuat(.1f,.2f,.3f,.9f);
        const float n=std::sqrt(.01f+.04f+.09f+.81f);
        check(near(t.x,-.1/n)&&near(t.y,-.2/n)&&near(t.z,.3/n)&&near(t.w,.9/n),"BF's quaternion on the table: x and y negated");
    }
    { // matching recorded parts to groups by name, then by place
        std::vector<GroupPlace> groups{{"root",false},{"Bismarck_AA",true,5,0,0},{"bismarck_aa",true,-5,0,0},
                                       {"bismarck_aa",false,-5,0,0},{"bismarck_turret",true,0,2,10}};
        std::vector<PartSeen> parts{{"BISMARCK_AA",true,-4.9f,0,0},{"bismarck_aa",true,-5.2f,0,0},{"Bismarck_Turret"},{"unknown",true}};
        const auto match=matchParts(parts,groups);
        check(match.size()==4&&match[0]==2,"the nearest of the same name");
        check(match.size()==4&&match[1]==1,"each group once: the next one goes to the other gun");
        check(match.size()==4&&match[2]==4,"a part without a place takes its name's free group");
        check(match.size()==4&&match[3]==-1,"a part no group is named for turns nothing");
        std::vector<PartSeen> three{{"bismarck_aa",true,5,0,0},{"bismarck_aa",true,-5,0,0},{"bismarck_aa",true,0,0,0}};
        const auto left=matchParts(three,groups);
        check(left[0]==1&&left[1]==2&&left[2]==-1,"a group that does not turn takes no part");
    }
    { // posing the groups
        const float h=float(std::sqrt(.5));
        const Quat elevation=quatAxisAngle({1,0,0},float(-pi/18));
        std::vector<PoseGroup> groups(7);
        groups[1].parent=0;groups[1].kind=GroupKind::Turret;
        groups[2].parent=1;groups[2].kind=GroupKind::Turret;groups[2].rest=elevation;
        groups[3].parent=0;groups[3].kind=GroupKind::Wheel;groups[3].radius=.5f;
        groups[4].parent=0;groups[4].kind=GroupKind::Wheel;groups[4].radius=.5f;groups[4].rest=quatAxisAngle({0,1,0},float(pi)); // the other side
        groups[5].parent=0;groups[5].kind=GroupKind::Propeller;groups[5].minRevs=-1;groups[5].maxRevs=.07f;
        groups[6].parent=0;groups[6].kind=GroupKind::Propeller;groups[6].minRevs=.07f;groups[6].maxRevs=FLT_MAX;
        std::vector<std::pair<bool,Quat>> recorded(groups.size());
        const Quat traverse{0,h,0,h};
        recorded[1]={true,traverse};
        std::vector<GroupPose> out;
        poseGroups(groups,recorded,.5*pi/2,float(pi/3),.5f,out);
        check(out.size()==7&&same(out[0].local,Quat{}),"the root stays");
        check(same(out[1].local,traverse),"the turret as recorded");
        check(same(out[2].local,elevation),"the gun rides the turret at its rest elevation");
        // A quarter turn's travel: the wheel's top goes forward (-z on the table) on both sides.
        check(at(quatRotate(out[3].local,{0,.5f,0}),0,0,-.5),"a wheel rolls forward");
        check(at(quatRotate(out[4].local,{0,.5f,0}),0,0,-.5),"a mirrored wheel rolls forward too");
        check(!out[5].visible&&out[6].visible,"at 0.5 revs the blurred level shows");
        check(at(quatRotate(out[6].local,{1,0,0}),.5,std::sqrt(.75),0),"the propeller turned about its own z");
        recorded[2]={true,quatMul(traverse,quatAxisAngle({1,0,0},float(-pi/6)))};
        poseGroups(groups,recorded,0,0,0,out);
        check(same(out[2].local,quatAxisAngle({1,0,0},float(-pi/6))),"a recorded gun, relative to its recorded turret");
        check(out[5].visible&&!out[6].visible,"standing still the still propeller shows");
        check(same(out[3].local,Quat{}),"no travel, no roll");
    }
    { // 0.22.8: a steered wheel turns about its own axle (its steering bundle's x), as SpinWheel turns it
        std::vector<PoseGroup> groups(3);
        groups[1].parent=0;groups[1].kind=GroupKind::Turret;                      // the steering bundle
        groups[2].parent=1;groups[2].kind=GroupKind::Wheel;groups[2].radius=.5f;  // its spring
        std::vector<std::pair<bool,Quat>> recorded(groups.size());
        const Quat steer=quatAxisAngle({0,1,0},float(pi/6));                    // 30 degrees to the left
        recorded[1]={true,steer};
        std::vector<GroupPose> out;
        const auto steeredX=quatRotate(steer,{1,0,0});
        for(const double travel:{0.1,.5*pi/2,1.3,2.9}){
            poseGroups(groups,recorded,travel,0,0,out);
            const Quat wheel=quatMul(out[1].local,out[2].local); // in the vehicle's frame
            const auto axle=quatRotate(wheel,{1,0,0});
            check(at(axle,steeredX[0],steeredX[1],steeredX[2]),"the axle stays the steered one whatever the roll");
        }
        poseGroups(groups,recorded,.5*pi/2,0,0,out); // a quarter turn
        const auto top=quatRotate(quatMul(out[1].local,out[2].local),{0,.5f,0});
        const auto ahead=quatRotate(steer,{0,0,-.5f});
        check(at(top,ahead[0],ahead[1],ahead[2]),"its top rolls where the wheel points");
        // 0.22.7 turned it about the vehicle's x: the axle then left the steered one.
        const Quat old=quatMul(steer,quatAxisAngle(quatRotate(quatConj(steer),{1,0,0}),float(-pi/2)));
        const auto oldAxle=quatRotate(old,{1,0,0});
        check(!at(oldAxle,steeredX[0],steeredX[1],steeredX[2]),"(the old way wobbled)");
        // An axle given in the wheel's own frame (a spring turned on its node): it turns about that.
        groups[2].rest=quatAxisAngle({0,0,1},float(pi/2));groups[2].axle={0,-1,0}; // its x along the bundle's y; the bundle's x is its -y
        poseGroups(groups,recorded,.7,0,0,out);
        const auto given=quatRotate(quatMul(out[1].local,out[2].local),{0,-1,0});
        check(at(given,steeredX[0],steeredX[1],steeredX[2]),"a given axle is kept");
    }
    { // 0.22.8: fast playback turns a part at most so far a frame
        PartMotion m;
        m.advance(10,20,1,.45*.3,maxPropellerTurn);
        m.advance(10+16.0/90,20,1,.45*.3,maxPropellerTurn); // a frame at 16x: 3.6 m and 107 degrees
        check(near(m.travel,.45*.3),"a frame's travel capped at the smallest wheel's turn");
        check(near(m.spin,maxPropellerTurn),"a frame's spin capped");
        m.advance(10+17.0/90,-20,1,.45*.3,maxPropellerTurn);
        check(near(m.travel,0,1e-6),"backwards too");
        m.advance(10+18.0/90,2,1,.45*.3,maxPropellerTurn); // 1x: 2.2 cm, under the cap
        check(near(m.travel,2.0/90,1e-6),"a frame under the cap is as recorded");
    }
    { // 0.22.8: a part's light in its batch key, and the level's light from init.con
        PartLight blur;blur.lit=false;blur.depthWrite=false;
        const auto key=withPartLight("texture/stka-bf109_propblr",blur);
        check(key!="texture/stka-bf109_propblr","an unlit part keeps a batch of its own");
        auto back=splitPartLight(key);
        check(back.first=="texture/stka-bf109_propblr"&&!back.second.lit&&!back.second.depthWrite,"its texture and light come back");
        PartLight dim;dim.diffuse={.4f,.4f,.4f};
        back=splitPartLight(withPartLight("texture/a",dim));
        check(back.first=="texture/a"&&back.second.lit&&near(back.second.diffuse[0],.4,.003)&&near(back.second.diffuse[2],.4,.003),"a material diffuse kept");
        check(withPartLight("texture/b",PartLight{})=="texture/b","the common case keeps its plain name");
        back=splitPartLight("texture/b");
        check(back.first=="texture/b"&&back.second.lit&&back.second.depthWrite&&near(back.second.diffuse[1],1),"a plain name is lit");
        auto c=consoleColour("0.14/0.12/0.11");
        check(c&&near((*c)[0],.14)&&near((*c)[1],.12)&&near((*c)[2],.11),"r/g/b");
        c=consoleColour("0.3");
        check(c&&near((*c)[0],.3)&&near((*c)[2],.3),"one number for all three");
        check(!consoleColour("")&&!consoleColour("1/2")&&!consoleColour("a/b/c")&&!consoleColour("1/2/3/4"),"not a colour");
        const auto sun=tableSun(.628f,.661f,-.41f); // Midway's sky.sunLightDirectionVec
        const double n=std::sqrt(.628*.628+.661*.661+.41*.41);
        check(near(sun[0],.628/n)&&near(sun[1],.661/n)&&near(sun[2],.41/n),"the sun on the table: unit length, z turned round");
        check(at(tableSun(0,0,0),0,.707,-.707),"no sun: the engine's default");
    }
    { // the propeller law and turning between frames
        check(near(propellerDegreesPerSecond(.05f),600)&&near(propellerDegreesPerSecond(1),600)&&near(propellerDegreesPerSecond(-.5f),-300),
              "400 degrees a tick per rev below 0.08, 20 above, 30 ticks a second");
        check(revsFromSpeed(0)==0&&near(revsFromSpeed(40),1)&&revsFromSpeed(10)>0,"revs from speed");
        PartMotion m;
        m.advance(10,8,1);check(m.travel==0&&m.spin==0,"the first frame moves nothing");
        m.advance(10.1,8,1);check(near(m.travel,.8)&&near(m.spin,60),"a tenth of a second at 8 m/s and 1 rev");
        m.advance(20,8,1);check(near(m.travel,.8),"a seek forward moves nothing");
        m.advance(19,8,1);check(near(m.travel,.8),"nor a seek back");
        m.advance(19.5,-4,1);check(near(m.travel,-1.2),"backwards");
    }
    { // the recording's parts across the C bridge
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":40,\"tmpl\":\"Tiger\",\"maxhp\":100.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[40,0,0,0,0,0,0,1]]}\n"
            "{\"k\":\"jn\",\"t\":0,\"o\":[[40,3,\"Tiger_Turret\",0,1.8,0.1],"
            "[40,4,\"A_name_far_longer_than_the_sixty_three_characters_a_part_pose_can_carry_here\"]]}\n"
            "{\"k\":\"j\",\"t\":0,\"o\":[[40,3,0,0.7071068,0,0.7071068]]}");
        OBRPartPose poses[4];
        const int n=copyPartPoses(r.partsAt(40,0.5),poses,4);
        check(n==2,"two parts");
        const OBRPartPose* turret=nullptr;const OBRPartPose* other=nullptr;
        for(int i=0;i<n;++i){if(poses[i].id==3)turret=&poses[i];if(poses[i].id==4)other=&poses[i];}
        check(turret&&std::string(turret->name)=="Tiger_Turret"&&turret->placed&&turret->valid&&near(turret->y,1.8f)&&near(turret->qy,.7071068),
              "the turret's name, place and rotation");
        check(other&&std::strlen(other->name)==63&&!other->valid&&!other->placed,"a long name cut to fit");
        check(copyPartPoses(r.partsAt(40,0.5),poses,1)==1,"no more than asked");
    }
    if(failures){std::printf("replay_models_parts: %d failed\n",failures);return 1;}
    std::printf("replay_models_parts: all passed\n");return 0;
}
