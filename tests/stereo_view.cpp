// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Isrc tests/stereo_view.cpp (with a simd stand-in off Apple)
#include "stereo_view.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf::stereo;
using simd::float4;using simd::float3;using simd::float4x4;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}
static float4x4 translation(float3 t){float4x4 m=matrix_identity_float4x4;m.columns[3]=float4{t.x,t.y,t.z,1};return m;}
static float4x4 yawRH(float a){ // a right-handed turn to the left about +y (visionOS)
    float4x4 m=matrix_identity_float4x4;
    m.columns[0]=float4{std::cos(a),0,-std::sin(a),0};m.columns[2]=float4{std::sin(a),0,std::cos(a),0};return m;
}
// A right-handed reverse-Z projection like the headset's (looking down -z), lopsided like one eye.
static float4x4 eyeProjectionRH(float left,float right,float top,float bottom,float n,float f){
    float4x4 p{};
    p.columns[0]=float4{2/(left+right),0,0,0};p.columns[1]=float4{0,2/(top+bottom),0,0};
    p.columns[2]=float4{(right-left)/(left+right),(top-bottom)/(top+bottom),n/(f-n),-1};
    p.columns[3]=float4{0,0,n*f/(f-n),0};
    return p;
}
static float3 ndc(const float4x4& p,float3 v){const float4 c=p*float4{v.x,v.y,v.z,1};return float3{c.x/c.w,c.y/c.w,c.z/c.w};}

static void aHeadsetPoseBecomesTheGamesHandedness(){
    current="handedness";
    // One metre ahead of the headset (-z) is one metre ahead in the game (+z).
    const auto pose=leftHandedPose(translation(float3{.2f,1.5f,-1}));
    CHECK(near(pose.columns[3].x,.2f));CHECK(near(pose.columns[3].y,1.5f));CHECK(near(pose.columns[3].z,1));
    // Turning the head left keeps the game's forward axis (+z) turning left too (towards -x).
    const auto turned=leftHandedPose(yawRH(.5f));
    CHECK(turned.columns[2].x<-.4f);CHECK(near(turned.columns[2].z,std::cos(.5f)));
}
static void theEyesProjectionWorksOnTheGamesForwardAxis(){
    current="projection";
    const auto rh=eyeProjectionRH(1.2f,.9f,1,1.1f,.05f,1000);
    const auto lh=leftHandedProjection(rh);
    // A point the headset sees at (x,y,-z) is the game's (x,y,+z), and lands on the same pixel and depth.
    const float3 a=ndc(rh,float3{.3f,-.2f,-7}),b=ndc(lh,float3{.3f,-.2f,7});
    CHECK(near(a.x,b.x));CHECK(near(a.y,b.y));CHECK(near(a.z,b.z,1e-5f));
    CHECK(near(ndc(lh,float3{0,0,.05f}).z,1));CHECK(near(ndc(lh,float3{0,0,1000}).z,0,1e-4f)); // reverse Z: near 1, far 0
}
static void aNewDepthRangeKeepsThePictureAndMovesOnlyDepth(){
    current="depth range";
    const auto lh=leftHandedProjection(eyeProjectionRH(1.2f,.9f,1,1.1f,.05f,1000));
    const auto sky=withReverseDepthRange(lh,.05f,30000);
    const float3 a=ndc(lh,float3{1,2,20}),b=ndc(sky,float3{1,2,20});
    CHECK(near(a.x,b.x));CHECK(near(a.y,b.y));
    CHECK(near(ndc(sky,float3{0,0,.05f}).z,1));CHECK(near(ndc(sky,float3{0,0,30000}).z,0,1e-4f));
}
static void screenRaysFindTheViewDirectionOfAPixelInALopsidedView(){
    current="screen rays";
    const auto lh=leftHandedProjection(eyeProjectionRH(1.2f,.9f,1,1.1f,.05f,1000));
    const float width=800,height=600;const float3 v{.4f,-.3f,2};
    const float3 d=ndc(lh,v);const float px=(d.x+1)/2*width,py=(1-d.y)/2*height;
    const float4 s=screenRays(lh,width,height); // view direction at z=1: (px*s.x+s.z, py*s.y+s.w)
    CHECK(near(px*s.x+s.z,v.x/v.z));CHECK(near(py*s.y+s.w,v.y/v.z));
    // A centred projection gives the game's old numbers.
    float4x4 centred{};centred.columns[0]=float4{1.5f,0,0,0};centred.columns[1]=float4{0,2,0,0};centred.columns[2]=float4{0,0,0,1};
    const float4 old{2/(width*1.5f),-2/(height*2),-1/1.5f,1/2.f},now=screenRays(centred,width,height);
    CHECK(near(now.x,old.x,1e-6f));CHECK(near(now.y,old.y,1e-6f));CHECK(near(now.z,old.z));CHECK(near(now.w,old.w));
}
static void skyRaysPointAtWhatEachCornerSees(){
    current="sky rays";
    const auto lh=leftHandedProjection(eyeProjectionRH(1.2f,.9f,1,1.1f,.05f,1000));
    float4x4 camera=matrix_identity_float4x4;
    const auto rays=skyRays(camera,lh);
    const float3 v{-.7f,.25f,1.5f};const float3 d=ndc(lh,v); // where that direction lands on the screen
    const float4 dir=rays[0]*d.x+rays[1]*d.y+rays[2];
    CHECK(near(dir.x/dir.z,v.x/v.z));CHECK(near(dir.y/dir.z,v.y/v.z));
}
static void aLevelCameraKeepsItsHeadingAndPlaceButNotItsTilt(){
    current="level";
    // Looking 30 degrees down and to the right, rolled a little.
    const float pitch=.52f,yaw=.8f;
    const float3 forward{std::sin(yaw)*std::cos(pitch),-std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
    float4x4 camera=matrix_identity_float4x4;
    const float3 right=simd::normalize(simd::cross(float3{.1f,1,0},forward)),up=simd::cross(forward,right);
    camera.columns[0]=float4{right.x,right.y,right.z,0};camera.columns[1]=float4{up.x,up.y,up.z,0};
    camera.columns[2]=float4{forward.x,forward.y,forward.z,0};camera.columns[3]=float4{5,6,7,1};
    const auto level=levelCamera(camera);
    CHECK(near(level.columns[1].y,1));CHECK(near(level.columns[2].y,0));CHECK(near(level.columns[0].y,0));
    CHECK(near(std::atan2(level.columns[2].x,level.columns[2].z),yaw));
    CHECK(near(level.columns[3].x,5));CHECK(near(level.columns[3].y,6));CHECK(near(level.columns[3].z,7));
    // Looking straight down still has a heading: the camera's up gives it.
    float4x4 down=matrix_identity_float4x4;
    down.columns[1]=float4{0,0,1,0};down.columns[2]=float4{0,-1,0,0};
    CHECK(near(levelCamera(down).columns[2].z,1));
}
static void theEyeSitsOnTheGameCameraAsTheHeadMovedSinceTheStart(){
    current="eye";
    // The surround started with the head 1.6 m up, turned 90 degrees left; it has since stepped 0.3 m ahead.
    const auto start=translation(float3{0,1.6f,0})*yawRH(1.5707963f);
    const auto head=start*translation(float3{0,0,-.3f}); // ahead along the head's own forward (-z)
    const auto eye=translation(float3{-.032f,0,0});      // the left eye
    const auto relative=headRelativeEye(start,head,eye);
    CHECK(near(relative.columns[3].x,-.032f));CHECK(near(relative.columns[3].y,0));CHECK(near(relative.columns[3].z,.3f));
    // The yaw of the start is taken out, but a start that looked up is not: only the heading counts.
    const auto lookingUp=translation(float3{0,1.6f,0})*yawRH(.3f);
    const auto same=headRelativeEye(lookingUp,lookingUp,matrix_identity_float4x4);
    CHECK(near(same.columns[2].z,1));CHECK(near(same.columns[3].y,0));
}
static void startHeadingIgnoresTiltAndHeight(){
    current="start heading";
    float4x4 tilted=yawRH(.6f);
    const float c=std::cos(.4f),s=std::sin(.4f); // and pitched up
    float4x4 pitch=matrix_identity_float4x4;pitch.columns[1]=float4{0,c,s,0};pitch.columns[2]=float4{0,-s,c,0};
    tilted=translation(float3{1,1.7f,2})*tilted*pitch;
    const auto start=startHeading(tilted);
    CHECK(near(start.columns[1].y,1)); // level
    CHECK(near(start.columns[3].x,1));CHECK(near(start.columns[3].y,1.7f));CHECK(near(start.columns[3].z,2)); // standing height is taken out later
    CHECK(near(std::atan2(start.columns[2].x,start.columns[2].z),.6f));
}

int main(){
    aHeadsetPoseBecomesTheGamesHandedness();
    theEyesProjectionWorksOnTheGamesForwardAxis();
    aNewDepthRangeKeepsThePictureAndMovesOnlyDepth();
    screenRaysFindTheViewDirectionOfAPixelInALopsidedView();
    skyRaysPointAtWhatEachCornerSees();
    aLevelCameraKeepsItsHeadingAndPlaceButNotItsTilt();
    theEyeSitsOnTheGameCameraAsTheHeadMovedSinceTheStart();
    startHeadingIgnoresTiltAndHeight();
    std::cout<<"8 stereo view tests passed\n";
}
