// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's camera window (0.22.9): the eye by stance, the look from the recorded twist and pitch, the
// shot snap, the lens, the game's chase, front chase and fly-by, Skandia's orbit and the ground under them.
#include "replay_camera.hpp"
#include "replay_recording.hpp"
#include <cmath>
#include <cstdio>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-4){return std::fabs(a-b)<e;}
static bool near(bf::replay::camera::Vec3 a,bf::replay::camera::Vec3 b,double e=1e-4){return near(a.x,b.x,e)&&near(a.y,b.y,e)&&near(a.z,b.z,e);}
using namespace bf::replay::camera;
static const float deg=pi/180;

int main(){
    { // stances by the recorded lower state's name
        check(stanceOf("Lb_Stand")==Stance::Stand&&stanceOf("Lb_RunForward")==Stance::Stand,"standing and running stand");
        check(stanceOf("Lb_Crouch")==Stance::Crouch&&stanceOf("Lb_CrouchStrafeLeft")==Stance::Crouch,"crouching");
        check(stanceOf("Lb_Lie")==Stance::Prone&&stanceOf("Lb_LieForward")==Stance::Prone&&stanceOf("Lb_LieTurnRight")==Stance::Prone,"lying");
        check(stanceOf("Lb_StandToLie")==Stance::Prone&&stanceOf("Lb_RunStandToLie")==Stance::Prone&&stanceOf("Lb_CrouchToLie")==Stance::Prone,
              "going down to lie is lying");
        check(stanceOf("Lb_LieToStand")==Stance::Stand&&stanceOf("Lb_CrouchToStand")==Stance::Stand,"getting up is standing");
        check(stanceOf("Lb_LieToCrouch")==Stance::Crouch&&stanceOf("Lb_StandToCrouch")==Stance::Crouch,"to crouch is crouching");
        check(stanceOf("LB_LIE")==Stance::Prone,"case aside");
        check(stanceOf("Lb_SwimForward")==Stance::Stand&&stanceOf("")==Stance::Stand&&stanceOf("Lb_ParachuteFall")==Stance::Stand,
              "swimming, nothing and falling stand");
    }
    { // the eye from his origin
        check(near(eyeLift(Stance::Stand),.65)&&near(eyeLift(Stance::Crouch),.12)&&near(eyeLift(Stance::Prone),-.70),"setPoseCameraPos from the origin");
        check(near(eyeLift(Stance::Stand)+soldierOrigin,1.65)&&near(eyeLift(Stance::Prone)+soldierOrigin,.30),"1.65 and 0.30 m over his feet");
        check(near(easedEyeLift(Stance::Stand,Stance::Prone,0),.65),"a change starts where the eye was");
        check(near(easedEyeLift(Stance::Stand,Stance::Prone,.1),(.65-.70)/2),"halfway at 0.1 s");
        check(near(easedEyeLift(Stance::Stand,Stance::Prone,.2),-.70)&&near(easedEyeLift(Stance::Stand,Stance::Prone,5),-.70),"there after 0.2 s");
        check(near(easedEyeLift(Stance::Crouch,Stance::Crouch,0),.12),"no change, no ease");
        check(near(easedEyeLift(Stance::Stand,Stance::Crouch,-1),.65),"before the change, where it was");
        // Lying on a slope, along the body's own up.
        const Quat slope=aboutX(30*deg);
        const auto eye=eyePosition({10,5,-3},slope,-.7f);
        check(near(eye,Vec3{10,5-.7f*std::cos(30*deg),-3-.7f*std::sin(30*deg)}),"along the body's up");
        check(near(eyePosition({1,2,3},{},.65f),Vec3{1,2.65f,3}),"standing: straight up");
    }
    { // the look from the recorded twist and pitch
        const auto look=recordedLook(4,10);
        check(near(look.yaw,30*deg)&&near(look.pitch,10*deg),"twist x 3, pitch x 2.5");
        const auto none=recordedLook(NAN,INFINITY);
        check(none.yaw==0&&none.pitch==0,"no numbers, no turn");
        // Facing -z, a positive yaw turns the view towards -x; a positive pitch raises it.
        const auto forward=rotate(viewRotation({},{90*deg,0}),{0,0,-1});
        check(near(forward,Vec3{-1,0,0}),"yaw turns left");
        const auto up=rotate(viewRotation({},{0,30*deg}),{0,0,-1});
        check(near(up,Vec3{0,std::sin(30*deg),-std::cos(30*deg)}),"pitch raises");
        // In the body's own frame: a body turned to face -x, with a twist of 30 degrees view, faces -x turned left.
        const Quat body=aboutY(90*deg);
        const auto turned=rotate(viewRotation(body,{30*deg,0}),{0,0,-1});
        check(near(turned,Vec3{-std::cos(30*deg),0,std::sin(30*deg)}),"turned in the body's frame");
        // Yaw then pitch: the pitch is about the turned right.
        const auto both=rotate(viewRotation({},{90*deg,45*deg}),{0,0,-1});
        check(near(both,Vec3{-std::cos(45*deg),std::sin(45*deg),0}),"pitch after yaw");
    }
    { // the shot snap
        check(thrownWeapon("GermanGrenade")&&thrownWeapon("ATMine")&&thrownWeapon("Exppack_ger")&&thrownWeapon("Dynamite"),"thrown and laid");
        check(!thrownWeapon("K98")&&!thrownWeapon("Thompson")&&!thrownWeapon("Bazooka"),"fired along the view");
        const Quat body=aboutY(20*deg);
        const Look look{5*deg,2*deg};
        // A round along the view exactly: no offset.
        const auto along=rotate(viewRotation(body,look),{0,0,-1});
        const auto zero=shotOffset(body,look,along*7);
        check(zero&&near(zero->yaw,0)&&near(zero->pitch,0),"a round along the view");
        // A round 10 degrees right and 5 up of the view (in the body's frame).
        const auto aside=rotate(viewRotation(body,{look.yaw-10*deg,look.pitch+5*deg}),{0,0,-1});
        const auto off=shotOffset(body,look,aside);
        check(off&&near(off->yaw,-10*deg)&&near(off->pitch,5*deg),"the offset from the recorded look");
        check(!shotOffset(body,look,rotate(viewRotation(body,{look.yaw+31*deg,look.pitch}),{0,0,-1})),"over 30 degrees of yaw is not his");
        check(!shotOffset(body,look,rotate(viewRotation(body,{look.yaw,look.pitch-21*deg}),{0,0,-1})),"over 20 degrees of pitch is not his");
        check(!shotOffset(body,look,{0,0,0}),"no direction");
        const std::vector<ShotAxis> axes{{10,{.1f,.05f}},{10.3,{.2f,-.05f}},{12,{-.1f,0}}};
        auto fix=shotFix(axes,10);
        check(near(fix.yaw,.1)&&near(fix.pitch,.05),"whole at a round");
        fix=shotFix(axes,10.15);
        check(near(fix.yaw,.15)&&near(fix.pitch,0),"eased across a burst");
        fix=shotFix(axes,9.9);
        check(near(fix.yaw,.1*.6)&&near(fix.pitch,.05*.6),"fading in before the first");
        fix=shotFix(axes,10.425);
        check(near(fix.yaw,.2*.5)&&near(fix.pitch,-.05*.5),"fading out after the burst");
        fix=shotFix(axes,11);
        check(near(fix.yaw,0)&&near(fix.pitch,0),"gone between rounds far apart");
        fix=shotFix(axes,11.9);
        check(near(fix.yaw,-.1*.6),"the nearest round alone");
        check(near(shotFix({},3).yaw,0),"no rounds, no fix");
    }
    { // the lens
        check(near(worldFovDegrees,57.2958,1e-3),"one radian");
        check(near(farPlane(800,500),840)&&near(farPlane(300,450),472.5)&&near(farPlane(NAN,0),525),"the far plane");
        check(near(zoomFovDegrees(.5f),28.6479,1e-3)&&near(zoomFovDegrees(-1),worldFovDegrees),"a zoom's lens");
        float fov=57.3f;
        fov=easeFov(fov,20,1.f/60);
        check(near(fov,57.3-37.3*.3,1e-3),"0.3 of the way a 60 Hz frame");
        check(easeFov(20.0005f,20,1.f/60)==20,"snaps when there");
        check(near(easeFov(57.3f,20,1.f/30),57.3-37.3*.51,1e-3),"two frames' worth at 30 Hz");
        uint32_t w=0,h=0;
        pictureSize(960,540,2,w,h);
        check(w==1920&&h==1080,"a window at its pixels");
        pictureSize(1600,900,2,w,h);
        check(w==2560&&h==1440,"capped at 2560 x 1440");
        pictureSize(1400,1100,2,w,h);
        check(h==1440&&w<=2560&&near(double(w)/h,1400.0/1100,.01),"a tall window: capped by its height, shape kept");
        pictureSize(0,0,2,w,h);
        check(w==1280&&h==720,"no window yet");
    }
    HeightGrid ground;
    ground.side=3;ground.worldSize=200;ground.heights={0,0,0, 10,10,10, 20,20,20}; // rising with BF z
    { // the ground under the cameras
        check(near(ground.at(0,0),10),"the middle");
        check(near(ground.at(0,100),0)&&near(ground.at(0,-100),20),"table z is BF z turned round");
        check(near(ground.at(30,50),5),"between the grid's points");
        check(near(ground.at(0,500),0)&&near(ground.at(0,-500),20),"clamped at the edges");
        HeightGrid none;
        check(none.at(1,2)==0,"no grid, no ground");
        HeightGrid wet=ground;wet.water=12;
        check(near(wet.floorAt(0,100),12)&&near(wet.floorAt(0,-100),20),"the water or the ground");
    }
    { // the game's chase camera (mode 12) and front chase (13)
        check(near(chaseDistance(true,9),3.6)&&near(chaseDistance(false,5),6),"3.6 m on foot, 1.2 radii in a vehicle");
        ChaseState state;
        const Vec3 forward{0,0,-1},up{0,1,0};
        auto eye=chaseEye(state,false,1.f/60,{0,50,0},forward,up,{0,0,0},6,&ground);
        check(near(eye,Vec3{0,51.8f,6}),"behind and above by 0.3 d");
        eye=chaseEye(state,false,1.f/60,{0,50,0},forward,up,{0,0,-10},6,&ground);
        const float blend=1-std::exp(-2.f/60);
        check(near(eye,Vec3{0,51.8f,6+6*blend},1e-3),"eases towards velocity x 0.6 further back");
        for(int i=0;i<600;++i)eye=chaseEye(state,false,1.f/60,{0,50,0},forward,up,{0,0,-10},6,&ground);
        check(near(eye,Vec3{0,51.8f,12},1e-3),"settles there");
        ChaseState front;
        eye=chaseEye(front,true,1.f/60,{0,50,0},forward,up,{0,0,-10},6,&ground);
        check(near(eye,Vec3{0,51.8f,-12}),"the front chase: ahead, the velocity turned round");
        ChaseState low;
        eye=chaseEye(low,false,1.f/60,{0,8,0},forward,up,{0,0,0},6,&ground);
        check(near(eye.y,ground.at(0,6)+1),"at least a metre over the ground");
        // A tilted body: the offset is along its own axes.
        ChaseState tilted;
        const Quat pitchUp=aboutX(90*deg);
        eye=chaseEye(tilted,false,1.f/60,{0,100,0},rotate(pitchUp,{0,0,-1}),rotate(pitchUp,{0,1,0}),{0,0,0},10,nullptr);
        check(near(eye,Vec3{0,100-10,3}),"the root's own forward and up");
    }
    { // the game's fly-by
        FlybyState state;
        const Vec3 forward{0,0,-1};
        auto eye=flybyEye(state,false,0,{0,50,0},forward,{0,0,-10},5,&ground);
        check(near(eye,Vec3{0,50,-(6+3)*3.2f}),"(forward 1.2 r + v 0.3) x 3.2 ahead");
        eye=flybyEye(state,false,1,{0,50,-10},forward,{0,0,-10},5,&ground);
        check(near(eye,Vec3{0,50,-28.8f}),"held while it comes");
        eye=flybyEye(state,false,4,{0,50,-50},forward,{0,0,-10},5,&ground);
        check(near(eye,Vec3{0,50,-28.8f}),"held while it goes by");
        eye=flybyEye(state,false,7,{0,50,-60},forward,{0,0,-10},5,&ground);
        check(near(eye,Vec3{0,50,-88.8f}),"renewed once as far past as it was ahead");
        FlybyState held;
        flybyEye(held,false,0,{0,50,0},forward,{0,0,0},5,nullptr);
        eye=flybyEye(held,false,flybyHold+1,{0,50,0},forward,{0,0,0},5,nullptr);
        check(near(held.since,flybyHold+1),"the game's 480 s at most");
        HeightGrid wet=ground;wet.water=40;
        FlybyState sea;
        eye=flybyEye(sea,false,0,{0,30,0},forward,{0,0,0},5,&wet);
        check(near(eye.y,41),"a metre over the water");
        FlybyState lowState;
        eye=flybyEye(lowState,false,0,{0,5,0},forward,{0,0,0},5,&ground);
        check(near(eye.y,ground.at(eye.x,eye.z)+.5f),"half a metre over the ground");
        // On foot: 8 m ahead and 3 to the side, renewed 20 m beyond.
        FlybyState foot;
        eye=flybyEye(foot,true,0,{0,50,0},forward,{0,0,-2},0,nullptr);
        check(near(eye,Vec3{3,50,-8}),"8 m ahead, 3 to the right");
        eye=flybyEye(foot,true,5,{0,50,-27},forward,{0,0,-2},0,nullptr);
        check(near(eye,Vec3{3,50,-8}),"held until 20 m beyond");
        eye=flybyEye(foot,true,6,{0,50,-29},forward,{0,0,-2},0,nullptr);
        check(near(eye,Vec3{3,50,-37}),"renewed past it");
        FlybyState turned;
        flybyEye(turned,true,0,{0,50,0},forward,{0,0,0},0,nullptr);
        eye=flybyEye(turned,true,1,{0,50,70},Vec3{0,0,1},{0,0,0},0,nullptr);
        check(near(eye,Vec3{-3,50,78}),"renewed when he has gone far the other way");
    }
    { // Skandia's orbit
        check(near(orbitBase(true,99),6)&&near(orbitBase(false,2),8)&&near(orbitBase(false,10),24)&&near(orbitBase(false,500),400),
              "6 m on foot, 2.4 radii within 8..400 m");
        check(near(orbitDistance(6,.1f),1.5)&&near(orbitDistance(400,25),1500)&&near(orbitDistance(6,2),12),"zoom and its bounds");
        check(near(clampOrbitPitch(2),1.52)&&near(clampOrbitPitch(-1),-.25)&&near(clampOrbitPitch(NAN),.35),"pitch bounds");
        check(near(clampOrbitZoom(.1f),.25)&&near(clampOrbitZoom(30),25),"zoom bounds");
        check(near(orbitTarget(true,{1,10,2},0),Vec3{1,10.2f,2}),"1.2 m over a soldier's feet");
        check(near(orbitTarget(false,{1,10,2},10),Vec3{1,11.5f,2}),"0.15 radii over a hull's root");
        // Behind: the heading of his forward puts the eye on the far side from it.
        const Vec3 forward=normalized(Vec3{-1,0,-1});
        const float yaw=headingOf(forward);
        const auto eye=orbitEye({0,50,0},yaw,0,10,nullptr);
        check(near(normalized(eye-Vec3{0,50,0}),-forward),"starts behind");
        const auto high=orbitEye({0,50,0},0,orbitStartPitch,10,nullptr);
        check(near(high,Vec3{0,50+10*std::sin(.35f),10*std::cos(.35f)}),"0.35 up");
        HeightGrid wet=ground;wet.water=60;
        const auto dry=orbitEye({0,50,0},0,-.25f,10,&wet);
        check(near(dry.y,60.6),"0.6 m over the water");
        check(near(easeOrbit(0,1,orbitSmooth),1-std::exp(-1.f)),"the input eases over 0.05 s");
    }
    { // looking at a point
        const auto q=lookAt({0,0,0},{10,0,0});
        check(near(rotate(q,{0,0,-1}),Vec3{1,0,0})&&near(rotate(q,{0,1,0}),Vec3{0,1,0}),"looks along -z, world up");
        const auto down=lookAt({0,10,0},{0,0,0});
        check(near(rotate(down,{0,0,-1}),Vec3{0,-1,0}),"straight down");
        check(near(headingOf({0,0,-1}),0)&&near(headingOf({-1,0,0}),90*deg),"headings");
    }
    { // from a recording: where a player sits, and a soldier's eyes (stance eased, look, the shot snap, the zoom bit)
        const std::string text=
            "{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"anim\",\"t\":0,\"states\":[[0,\"Lb_Stand\",0],[1,\"Lb_StandToLie\",0],[2,\"Lb_Lie\",0],[3,\"Ub_StandAim\",0]]}\n"
            "{\"k\":\"o\",\"t\":1,\"id\":7,\"tmpl\":\"USSoldier\"}\n"
            "{\"k\":\"o\",\"t\":1,\"id\":50,\"tmpl\":\"Willy\"}\n"
            "{\"k\":\"o\",\"t\":1,\"id\":51,\"tmpl\":\"Willy_Passenger\"}\n"
            "{\"k\":\"s\",\"t\":1,\"o\":[[7,0,0,0,0,0,0,1],[50,10,0,10,0,0,0,1],[51,10,0,10,0,0,0,1]]}\n"
            "{\"k\":\"p\",\"t\":1,\"p\":[[2,2,7,7,0,0],[3,2,51,50,0,0]]}\n"
            "{\"k\":\"st\",\"t\":1,\"o\":[[7,0,3,4,10,2,0]]}\n"
            "{\"k\":\"st\",\"t\":3,\"o\":[[7,1,3,4,10,2,32]]}\n"
            "{\"k\":\"st\",\"t\":4,\"o\":[[7,2,3,4,10,2,32]]}\n"
            "{\"k\":\"f\",\"t\":2,\"id\":7,\"pid\":2,\"w\":\"Thompson\",\"p\":[0,1,0],\"d\":[0,0,1]}\n"
            "{\"k\":\"f\",\"t\":2.05,\"id\":7,\"pid\":2,\"w\":\"GermanGrenade\",\"p\":[0,1,0],\"d\":[0,1,0]}\n"
            "{\"k\":\"p\",\"t\":6,\"p\":[[2,2,50,50,0,0]]}\n";
        const auto rec=bf::replay::Recording::parse(text);
        uint32_t seat=0,root=0;
        check(rec.playerSeatAt(2,1.5,seat,root)&&seat==7&&root==7,"on foot: his body is his seat and its root");
        check(rec.playerSeatAt(3,1.5,seat,root)&&seat==51&&root==50,"a passenger: his seat and its vehicle");
        check(rec.templateAt(51,1.5)=="Willy_Passenger"&&rec.templateAt(99,1.5).empty(),"a seat's template");
        check(rec.playerSeatAt(2,6.5,seat,root)&&seat==50&&root==50,"a driver: the vehicle is his seat");
        check(!rec.playerSeatAt(2,.5,seat,root)&&!rec.playerSeatAt(9,2,seat,root),"nowhere before he is there, or never");
        using Rec=bf::replay::Recording;using Pose=bf::replay::Pose;
        auto eye=eyeLookAt<Rec,Pose>(rec,7,1.5);
        check(eye.recorded&&eye.stance==Stance::Stand&&near(eye.lift,.65),"standing");
        check(near(eye.look.yaw,30*deg)&&near(eye.look.pitch,10*deg)&&!eye.zoomed&&eye.item==2,"the recorded look, no zoom, the item");
        // His round at t 2 left along +z in BF's frame (-z on the table): straight ahead of his body, so 30 degrees of
        // yaw and 10 of pitch off his recorded look, within the bounds: at the round the view is on its axis.
        eye=eyeLookAt<Rec,Pose>(rec,7,2);
        check(near(eye.look.yaw,0,1e-3)&&near(eye.look.pitch,0,1e-3),"at his round the view is along it (the grenade not)");
        eye=eyeLookAt<Rec,Pose>(rec,7,2.125);
        check(near(eye.look.yaw,15*deg,1e-3)&&near(eye.look.pitch,5*deg,1e-3),"halfway back an eighth of a second after");
        eye=eyeLookAt<Rec,Pose>(rec,7,3.1);
        check(eye.stance==Stance::Prone&&near(eye.lift,(.65-.70)/2)&&eye.zoomed,"going down: halfway at 0.1 s, zoomed");
        eye=eyeLookAt<Rec,Pose>(rec,7,4.5);
        check(eye.stance==Stance::Prone&&near(eye.lift,-.70),"lying: no ease from a state of the same stance");
        eye=eyeLookAt<Rec,Pose>(rec,8,2);
        check(!eye.recorded&&near(eye.lift,.65)&&eye.look.yaw==0,"no state: a standing eye along his body");
    }
    if(failures){std::printf("%d failures\n",failures);return 1;}
    std::printf("replay_camera: all passed\n");
    return 0;
}
