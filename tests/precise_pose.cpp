// SPDX-License-Identifier: GPL-3.0-or-later
// What rides with the camera (hands, weapon, cockpit) keeps its small offset from the camera exactly,
// however far from the map's origin the player is. Past 16 km a float position moves in 2 mm steps,
// and taking one such position from another in float shakes the hands by several pixels.
// Runs on any machine: g++ -std=c++17 -Isrc tests/precise_pose.cpp (with a simd stand-in off Apple)
#include "precise_pose.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf;
using simd::float3;using simd::float4;using simd::float4x4;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

static float4x4 pose(float yaw,float pitch,float3 at){
    const float cy=std::cos(yaw),sy=std::sin(yaw),cp=std::cos(pitch),sp=std::sin(pitch);
    // Turn about y, then tilt about the turned x: a rigid pose, axes in its columns.
    const float3 right{cy,0,-sy},up{sy*sp,cp,cy*sp},ahead{sy*cp,-sp,cy*cp};
    return float4x4{float4{right.x,right.y,right.z,0},float4{up.x,up.y,up.z,0},float4{ahead.x,ahead.y,ahead.z,0},float4{at.x,at.y,at.z,1}};
}
static float difference(const float4x4& a,const float4x4& b){
    float most=0;
    for(int c=0;c<4;++c)for(int r=0;r<4;++r)most=std::max(most,std::fabs(a.columns[c][r]-b.columns[c][r]));
    return most;
}

// The original's mult(first,second) is second*first in column notation; on() keeps that order.
static void composesInTheOriginalOrder(){
    current="original order";
    const auto a=pose(.3f,-.2f,float3{1,2,3}),b=pose(-1.1f,.4f,float3{-5,7,2});
    CHECK(difference(PrecisePose(a).on(PrecisePose(b)).matrix(),b*a)<1e-5f);
    CHECK(difference(PrecisePose(a).matrix(),a)==0); // a float pose goes in and out unchanged
}
static void theInverseUndoesThePose(){
    current="inverse";
    const auto a=pose(2.f,.7f,float3{30001.37f,81.2f,29876.55f});
    CHECK(difference(PrecisePose(a).on(PrecisePose(a).inverse()).matrix(),matrix_identity_float4x4)<1e-5f);
    CHECK(difference(PrecisePose(a).relativeTo(PrecisePose(a)),matrix_identity_float4x4)<1e-6f);
}
// A soldier on the far side of a 32 km map: camera and hands both hang off his pose. Taken relative to
// the camera in double, the hands are exactly where his own small offsets put them; in float they wander.
static void farFromTheOriginTheHandsStayPut(){
    current="far from the origin";
    const auto cameraLocal=pose(0,.35f,float3{.05f,1.62f,.1f}),handsLocal=pose(.02f,.1f,float3{.18f,-.25f,.42f});
    const auto expected=simd::inverse(cameraLocal)*handsLocal;
    float worstPrecise=0,worstFloat=0;
    for(int step=0;step<200;++step){
        const float along=16000.f+step*80.37f,yaw=step*.173f;
        const auto soldier=pose(yaw,0,float3{along,40.f+step*.11f,32000.f-along*.5f});
        const auto camera=PrecisePose(cameraLocal).on(PrecisePose(soldier));
        const auto hands=PrecisePose(handsLocal).on(PrecisePose(soldier));
        worstPrecise=std::max(worstPrecise,difference(hands.relativeTo(camera),expected));
        worstFloat=std::max(worstFloat,difference(simd::inverse(soldier*cameraLocal)*(soldier*handsLocal),expected));
    }
    CHECK(worstPrecise<2e-6f);  // a micrometre: nothing on screen
    CHECK(worstFloat>2e-4f);    // the float route really does lose a fraction of a millimetre or more here
}
// A cockpit part two nodes below the vehicle's root, found from the relative poses alone.
struct Node {Node* parent=nullptr;float4x4 relative=matrix_identity_float4x4;float4x4 relativeTransform(){return relative;}};
static void aChainOfRelativePosesGivesThePoseInTheRoot(){
    current="pose in ancestor";
    Node root,turret,gun,stranger;
    turret.parent=&root;turret.relative=pose(.4f,0,float3{0,1.5f,.3f});
    gun.parent=&turret;gun.relative=pose(0,-.1f,float3{0,.2f,1.1f});
    const auto inRoot=poseInAncestor(gun,root);
    CHECK(inRoot.has_value());
    CHECK(difference(*inRoot,turret.relative*gun.relative)<1e-6f);
    CHECK(difference(*poseInAncestor(root,root),matrix_identity_float4x4)==0);
    CHECK(!poseInAncestor(gun,stranger).has_value()); // not below it: no answer, rather than a wrong one
}

// A camera worked out from its anchor is only used when it is the game's camera: the same pose
// within the float's rounding, not a stale or different one.
static void anAnchoredCameraMustAgreeWithTheGamesCamera(){
    current="agrees";
    const auto soldier=pose(1.2f,0,float3{30001.37f,81.2f,29876.55f}),cameraLocal=pose(0,.35f,float3{.05f,1.62f,.1f});
    const auto anchored=PrecisePose(cameraLocal).on(PrecisePose(soldier));
    CHECK(anchored.agrees(soldier*cameraLocal));                     // the float camera, rounded: still the same
    CHECK(!anchored.agrees(soldier*pose(0,.35f,float3{.05f,1.72f,.1f})));  // 10 cm higher: another camera
    CHECK(!anchored.agrees(soldier*pose(0,.45f,float3{.05f,1.62f,.1f})));  // tilted further: another camera
}

int main(){
    composesInTheOriginalOrder();
    theInverseUndoesThePose();
    farFromTheOriginTheHandsStayPut();
    aChainOfRelativePosesGivesThePoseInTheRoot();
    anAnchoredCameraMustAgreeWithTheGamesCamera();
    std::cout<<"5 precise pose tests passed\n";
}
