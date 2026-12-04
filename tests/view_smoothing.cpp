// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Isrc tests/view_smoothing.cpp
#include "view_smoothing.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}
static ViewPose at(float x,float yaw=0){ // columns: right, up, ahead
    ViewPose p;p.position={x,0,0};p.rotation={std::cos(yaw),0,-std::sin(yaw),0,1,0,std::sin(yaw),0,std::cos(yaw)};return p;
}
static float yawOf(const ViewPose& p){return std::atan2(p.rotation[6],p.rotation[8]);}

static void withoutAStepThePoseIsUnchanged(){
    ViewSmoother view;const auto p=view.apply(at(5,.3f),.5f);CHECK(near(p.position[0],5));CHECK(near(yawOf(p),.3f));
}
static void walkingBecomesContinuous(){ // 4 drawn frames per step, 0.2 m each step
    ViewSmoother view;float last=0;
    for(int step=1;step<20;++step){
        view.step(view.apply(at(.2f*(step-1)),1),at(.2f*step));
        for(int frame=0;frame<4;++frame){
            const float x=view.apply(at(.2f*step),frame/4.f).position[0];
            if(step>1||frame)CHECK(near(x-last,.05f,2e-3f));
            last=x;
        }
    }
}
static void aTurnFadesInOverOneStep(){
    ViewSmoother view;view.step(at(0,0),at(0,.4f));
    CHECK(near(yawOf(view.apply(at(0,.4f),0)),0));CHECK(near(yawOf(view.apply(at(0,.4f),.5f)),.2f));CHECK(near(yawOf(view.apply(at(0,.4f),1)),.4f));
}
static void aCorrectPredictionLeavesNothingToFade(){ // the mouse was already shown
    ViewSmoother view;view.step(at(0,.4f),at(0,.4f));CHECK(near(yawOf(view.apply(at(0,.4f),0)),.4f));
}
static void respawnsAndTeleportsAreNotSwept(){
    ViewSmoother view;view.step(at(0),at(50,2));auto p=view.apply(at(50,2),0);CHECK(near(p.position[0],50));CHECK(near(yawOf(p),2));
}
static void onAMovingDeckOnlyTheTurnFades(){
    ViewSmoother view;view.step(at(0,0),at(1,.2f),false);const auto p=view.apply(at(1,.2f),0);CHECK(near(p.position[0],1));CHECK(near(yawOf(p),0));
}
static void resetForgetsTheFade(){
    ViewSmoother view;view.step(at(0),at(1));view.reset();CHECK(near(view.apply(at(1),0).position[0],1));
}
static void theResultStaysARotation(){
    ViewSmoother view;view.step(at(0,-1),at(0,.5f));const auto p=view.apply(at(0,.5f),.37f);
    for(int c=0;c<3;++c){float n=0;for(int r=0;r<3;++r)n+=p.rotation[c*3+r]*p.rotation[c*3+r];CHECK(near(n,1));}
}

static void aFastPlaneIsStillSmoothed(){ // 250 km/h is about 2.3 m a step; fast jets reach 10
    ViewSmoother vehicle(ViewSmoother::vehicleReach);vehicle.step(at(0),at(9));CHECK(near(vehicle.apply(at(9),.5f).position[0],4.5f));
    ViewSmoother foot;foot.step(at(0),at(9));CHECK(near(foot.apply(at(9),.5f).position[0],9)); // on foot 9 m is a respawn
    vehicle.step(at(0),at(40));CHECK(near(vehicle.apply(at(40),.5f).position[0],40));
}
static void aStandingCameraTurnsToTheShownVehicle(){ // flyby: the camera stays, its aim follows
    const std::array<float,3> from{0,0,1},to{.6f,0,.8f};const auto m=turnBetween(from,to);
    float out[3]={};for(int r=0;r<3;++r)for(int i=0;i<3;++i)out[r]+=m[i*3+r]*from[i];
    CHECK(near(out[0],.6f));CHECK(near(out[1],0));CHECK(near(out[2],.8f));
    const auto same=turnBetween(from,from);CHECK(near(same[0],1)&&near(same[4],1)&&near(same[8],1)&&near(same[1],0));
    for(int c=0;c<3;++c){float length=0;for(int r=0;r<3;++r)length+=m[c*3+r]*m[c*3+r];CHECK(near(length,1));}
}
static ViewPose lookingAt(std::array<float,3> eye,std::array<float,3> target){ // level, no roll
    float f[3]={target[0]-eye[0],target[1]-eye[1],target[2]-eye[2]};const float l=std::sqrt(f[0]*f[0]+f[1]*f[1]+f[2]*f[2]);for(float& v:f)v/=l;
    float r[3]={f[2],0,-f[0]};const float rl=std::sqrt(r[0]*r[0]+r[2]*r[2]);r[0]/=rl;r[2]/=rl;
    const float u[3]={f[1]*r[2]-f[2]*r[1],f[2]*r[0]-f[0]*r[2],f[0]*r[1]-f[1]*r[0]};
    ViewPose p;p.rotation={r[0],r[1],r[2],u[0],u[1],u[2],f[0],f[1],f[2]};p.position=eye;return p;
}
static void aChaseCameraTravelsWithoutTurning(){ // the vehicle is drawn 1 m to the side: the camera follows, still level
    const auto camera=lookingAt({0,2,-10},{0,0,0});const auto moved=aimAtShown(camera,{0,0,0},{1,0,0},true);
    CHECK(near(moved.position[0],1));CHECK(near(moved.position[1],2));CHECK(near(moved.position[2],-10));
    for(int i=0;i<9;++i)CHECK(near(moved.rotation[i],camera.rotation[i]));
}
static void aStandingCameraOnlyAims(){
    const auto camera=lookingAt({0,2,-10},{0,0,0});const auto aimed=aimAtShown(camera,{0,0,0},{1,0,0},false);
    CHECK(near(aimed.position[0],0));CHECK(near(aimed.position[2],-10));
    const float fx=aimed.rotation[6],fy=aimed.rotation[7],fz=aimed.rotation[8],l=std::sqrt(1+4+100.f);
    CHECK(near(fx,1/l));CHECK(near(fy,-2/l));CHECK(near(fz,10/l));
    CHECK(std::fabs(aimed.rotation[1])<1e-5f); // its right side stays level: no roll at all
}
static void aStandingCameraStaysLevelWhileTheVehicleClimbs(){ // the shown vehicle is above and to the side: still no roll
    const auto camera=lookingAt({0,2,-10},{0,0,0});const auto aimed=aimAtShown(camera,{0,0,0},{6,5,3},false);
    CHECK(std::fabs(aimed.rotation[1])<1e-5f);CHECK(aimed.rotation[4]>0); // level, and not upside down
}
static void aCameraRightAboveTheVehicleKeepsItsAim(){ // straight down has no level heading: keep the old one
    const auto camera=lookingAt({0,2,-10},{0,0,0});const auto aimed=aimAtShown(camera,{0,0,0},{0,-50,-10},false);
    for(int i=0;i<9;++i)CHECK(near(aimed.rotation[i],camera.rotation[i]));
}
// The player's vehicle parts: docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md
static ViewPose turnedAt(std::array<float,3> position,float yaw){auto p=at(0,yaw);p.position=position;return p;}
static void aPoseRelativeToItselfIsIdentity(){
    const auto root=turnedAt({3,1,-2},.7f);const auto r=poseRelativeTo(root,root);
    for(int i=0;i<3;++i)CHECK(near(r.position[i],0));
    const std::array<float,9> identity{1,0,0,0,1,0,0,0,1};for(int i=0;i<9;++i)CHECK(near(r.rotation[i],identity[i]));
}
static void relativeThenOnGivesTheSamePose(){
    const auto root=turnedAt({3,1,-2},.7f);auto part=turnedAt({0,0,0},.7f+.52f); // 30 degrees more than the root
    for(int i=0;i<3;++i)part.position[i]=root.position[i]+2*root.rotation[6+i]; // 2 m ahead of it
    const auto relative=poseRelativeTo(part,root);
    CHECK(near(relative.position[0],0));CHECK(near(relative.position[1],0));CHECK(near(relative.position[2],2));CHECK(near(yawOf(relative),.52f));
    const auto back=poseOn(relative,root);
    for(int i=0;i<3;++i)CHECK(near(back.position[i],part.position[i]));
    for(int i=0;i<9;++i)CHECK(near(back.rotation[i],part.rotation[i]));
}
static void aTurretTurningOnAMovingHullBlendsByItsOwnTurn(){ // the hull moves 1 m while the turret turns 20 degrees
    const auto hull0=turnedAt({0,0,0},0),hull1=turnedAt({1,0,0},0);
    const auto turret0=turnedAt({0,1,0},0),turret1=turnedAt({1,1,0},.35f);
    ViewSmoother part(ViewSmoother::vehicleReach);part.step(poseRelativeTo(turret0,hull0),poseRelativeTo(turret1,hull1));
    const auto half=part.apply(poseRelativeTo(turret1,hull1),.5f);
    CHECK(near(yawOf(half),.175f));CHECK(near(half.position[0],0));CHECK(near(half.position[1],1));
}
// Bots' vehicles: each one's hull is spread over the frames between steps, like the player's.
static void aBotsPlaneIsDrawnBetweenSteps(){
    FleetSmoother fleet;fleet.record({at(0),at(10)});fleet.step({at(3),at(10)});
    CHECK(near(fleet.apply(0,at(3),0).position[0],0));CHECK(near(fleet.apply(0,at(3),.5f).position[0],1.5f));
    CHECK(near(fleet.apply(0,at(3),1).position[0],3));CHECK(near(fleet.apply(1,at(10),.5f).position[0],10)); // a parked one stays
}
static void aBotsVehicleTurnsHalfWayMidStep(){
    FleetSmoother fleet;fleet.record({at(0,0)});fleet.step({at(0,.3f)});CHECK(near(yawOf(fleet.apply(0,at(0,.3f),.5f)),.15f));
}
static void aVehicleNewSinceTheRecordIsDrawnAsStepped(){
    FleetSmoother fleet;fleet.record({at(0)});fleet.step({at(1),at(50)});
    CHECK(near(fleet.apply(1,at(50),.5f).position[0],50));CHECK(near(fleet.apply(7,at(4),.5f).position[0],4)); // and one never seen
}
static void aRespawnedVehicleIsNotSwept(){FleetSmoother fleet;fleet.record({at(0)});fleet.step({at(100)});CHECK(near(fleet.apply(0,at(100),.5f).position[0],100));}
static void clearingForgetsEveryVehicle(){FleetSmoother fleet;fleet.record({at(0)});fleet.step({at(3)});fleet.clear();CHECK(near(fleet.apply(0,at(3),0).position[0],3));}
// Ships, which soldiers stand on, and whatever the player stands on keep stepping with the soldiers on them.
static void shipsAndWhatThePlayerStandsOnStayStepped(){CHECK(fleetSmooths(false,false));CHECK(!fleetSmooths(true,false));CHECK(!fleetSmooths(false,true));}
int main(){
#define RUN(test) current=#test;test()
    RUN(withoutAStepThePoseIsUnchanged);
    RUN(walkingBecomesContinuous);
    RUN(aTurnFadesInOverOneStep);
    RUN(aCorrectPredictionLeavesNothingToFade);
    RUN(respawnsAndTeleportsAreNotSwept);
    RUN(onAMovingDeckOnlyTheTurnFades);
    RUN(resetForgetsTheFade);
    RUN(theResultStaysARotation);
    RUN(aFastPlaneIsStillSmoothed);
    RUN(aStandingCameraTurnsToTheShownVehicle);
    RUN(aChaseCameraTravelsWithoutTurning);
    RUN(aStandingCameraOnlyAims);
    RUN(aStandingCameraStaysLevelWhileTheVehicleClimbs);
    RUN(aCameraRightAboveTheVehicleKeepsItsAim);
    RUN(aPoseRelativeToItselfIsIdentity);
    RUN(relativeThenOnGivesTheSamePose);
    RUN(aTurretTurningOnAMovingHullBlendsByItsOwnTurn);
    RUN(aBotsPlaneIsDrawnBetweenSteps);
    RUN(aBotsVehicleTurnsHalfWayMidStep);
    RUN(aVehicleNewSinceTheRecordIsDrawnAsStepped);
    RUN(aRespawnedVehicleIsNotSwept);
    RUN(clearingForgetsEveryVehicle);
    RUN(shipsAndWhatThePlayerStandsOnStayStepped);
    std::cout<<"23 view tests passed"<<std::endl;
}
