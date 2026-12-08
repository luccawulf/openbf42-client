// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's weapon in first person (0.22.9), the parts free of the engine: the first-person lens made up for
// in the window's, the near plane, the hip/zoom ease, the zoom bit, when the arms hide, a recorded state's family,
// the fire states a shot starts and how long it holds, and where the arms and the stand-in weapon hang.
// Hand-written values.
#include "replay_viewmodel.hpp"
#include <cstdio>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-4){return std::fabs(a-b)<e;}
using namespace bf::replay::view;

int main(){
    { // the lens: the game's 1p FOV drawn through the window's
        check(near(fovScale(1.f,.47f),std::tan(.5)/std::tan(.235),1e-4),"vanilla: 57.3 degrees over set1pFov 0.47");
        check(near(fovScale(1.f,.47f),2.2818,1e-3),"about 2.28 times across the view");
        check(near(fovScale(.8f,.8f),1),"the same lens: as it is");
        check(fovScale(.6f,.47f*.9f)<fovScale(1.f,.47f),"zoomed (world 0.6, soldierZoomFov 0.9): less stretch");
        check(near(fovScale(.6f,.47f*.9f),std::tan(.3)/std::tan(.2115),1e-4),"zoomed, exactly");
        check(fovScale(0,.47f)==1&&fovScale(1,0)==1&&fovScale(NAN,.47f)==1&&fovScale(4,.47f)==1,"unusable lenses leave it alone");
        // A point the game shows at the top edge of its 1p view lands at the top edge of the window's.
        const float z=.5f,y=z*std::tan(.47f/2),k=fovScale(1.f,.47f);
        check(near(k*y/(z*std::tan(.5f)),1,1e-5),"the 1p view's edge is the window's edge");
        check(near(radians(57.2957795f),1,1e-6),"degrees to radians");
    }
    { // the near plane: a uniform scale about the eye, never smaller, at most as far as the planes are apart
        check(near(nearScale(.5f),1),"nothing near: as it is");
        check(near(nearScale(.2f*nearMargin),1),"just clear already");
        check(near(nearScale(.1f),2*nearMargin,1e-5),"10 cm: twice as far, just past the plane");
        check(near(nearScale(.05f),4*nearMargin,1e-5),"the game's own near plane: four times");
        check(near(nearScale(.01f),4*nearMargin,1e-5),"nearer than the game draws: no further");
        check(nearScale(INFINITY)==1&&nearScale(-1)==1&&nearScale(NAN)==1,"nothing visible: as it is");
        // Scaling about the eye leaves the picture: x/z and y/z do not change.
        const float s=nearScale(.1f),x=.03f,y=-.02f,zz=.1f;
        check(near((s*x)/(s*zz),x/zz)&&near((s*y)/(s*zz),y/zz),"the same picture");
        NearestVisible v;v.tanHalf=std::tan(.235f);
        v.add(0,0,.1f);              // behind the eye
        v.add(0,0,-.03f);            // nearer than the game's plane
        v.add(.5f,0,-.1f);           // off to the side of the 1p view
        check(v.nearest==INFINITY,"nothing the game shows yet");
        v.add(.01f,-.01f,-.12f);
        v.add(0,0,-.4f);
        check(near(v.nearest,.12f),"the nearest the game shows");
        v.add(NAN,0,-.06f);
        check(near(v.nearest,.12f),"a point that is not a number counts for nothing");
    }
    { // the eases, at any frame rate
        check(near(easeShare(.25f,1.0/60),.25),"a 60th of a second: the engine's quarter");
        check(near(easeShare(.25f,1.0/30),1-.75*.75),"a 30th: two steps");
        check(easeShare(.25f,0)==0&&easeShare(.25f,-1)==0&&easeShare(.25f,NAN)==0,"no time: no way");
        check(near(easeShare(.25f,5),easeShare(.25f,1)),"at most a second's worth");
        ViewEase e;
        e.step({.01f,-.04f,.09f},1,1.0/60);
        check(e.started&&near(e.offset[2],.09f)&&near(e.fovModifier,1),"the first step starts at the target");
        e.step({-.02f,0,-.08f},.9f,1.0/60);
        check(near(e.offset[0],.01+(-.02-.01)*.25)&&near(e.offset[2],.09+(-.08-.09)*.25),"a quarter of the way to the zoom");
        check(near(e.fovModifier,1+(.9-1)*.3),"the lens 0.3 of the way");
        for(int i=0;i<200;++i)e.step({-.02f,0,-.08f},.9f,1.0/60);
        check(near(e.offset[2],-.08f)&&e.fovModifier==.9f,"settled at the zoom");
        e.step({-.02f,0,-.08f},.9f,0);
        check(e.fovModifier==.9f,"stays");
    }
    { // the zoom bit (WeaponZoomState::set)
        ZoomParameters mp40;mp40.fieldOfView=.6f;mp40.soldierFieldOfView=.9f;mp40.cameraPosition={.01f,-.04f,.09f};mp40.zoomPosition={-.02f,0,-.08f};
        auto z=zoomTargets(mp40,false);
        check(!z.zoomed&&near(z.offset[2],.09f)&&z.fovModifier==1&&z.fieldOfView<0,"at the hip");
        z=zoomTargets(mp40,true);
        check(z.zoomed&&!z.scope&&near(z.offset[2],-.08f)&&near(z.fovModifier,.9f)&&near(z.fieldOfView,.6f),"zoomed: to the sights");
        ZoomParameters sniper;sniper.fieldOfView=.2f;sniper.useScope=true;sniper.cameraPosition={0,0,.1f};
        z=zoomTargets(sniper,true);
        check(z.zoomed&&z.scope&&near(z.offset[2],.1f)&&z.fovModifier==1,"a scope without soldierZoomFov keeps the hip");
        ZoomParameters knife;
        z=zoomTargets(knife,true);
        check(!z.zoomed&&!z.scope,"a weapon with no zoomFov never zooms");
    }
    { // when the arms hide
        HideInput in;
        check(hiddenBy(in)==Hidden::Shown,"on foot, weapon up");
        in.asked=false;check(hiddenBy(in)==Hidden::NotAsked,"another view");in.asked=true;
        in.present=false;check(hiddenBy(in)==Hidden::Nobody,"not on the battlefield");in.present=true;
        in.onFoot=false;check(hiddenBy(in)==Hidden::InVehicle,"in a vehicle");in.onFoot=true;
        in.lowerFlags=swimmingFlag|hideWeaponFlag;check(hiddenBy(in)==Hidden::Swimming,"swimming");
        in.lowerFlags=climbingFlag|hideWeaponFlag;check(hiddenBy(in)==Hidden::Climbing,"on a ladder");
        in.lowerFlags=0;in.upperFlags=climbingFlag;check(hiddenBy(in)==Hidden::Climbing,"the torso's climbing too");in.upperFlags=0;
        in.bits=parachuteBit|zoomBit;check(hiddenBy(in)==Hidden::Parachute,"under a parachute");in.bits=0;
        in.lowerFlags=hideWeaponFlag|64;check(hiddenBy(in)==Hidden::WeaponAway,"dying, lying");in.lowerFlags=32;
        check(hiddenBy(in)==Hidden::Shown,"crouching shows");
        in.scope=true;check(hiddenBy(in)==Hidden::Scope,"a scoped rifle while zoomed");in.scope=false;
        in.rig=false;check(hiddenBy(in)==Hidden::NoRig,"nothing to draw");in.rig=true;
        in.posed=false;check(hiddenBy(in)==Hidden::NoPose,"no first-person clip taken yet");in.posed=true;
        check(std::string(hiddenName(Hidden::Parachute))=="under a parachute","named for the log");
    }
    { // a recorded state's family (Skandia's table)
        check(armsFamily("Ub_StandAimThompson","Thompson")==Family::Idle,"the aim");
        check(armsFamily("Ub_IdleMp402","Mp40")==Family::Idle,"a fidget, the number after the item");
        check(armsFamily("Ub_RunForwardMp40","MP40")==Family::Run,"case aside");
        check(armsFamily("Ub_TurnThompson","Thompson")==Family::Walk,"a turn plays the walk");
        check(armsFamily("Ub_LieFireMp40","Mp40")==Family::ProneFire,"prone fire");
        check(armsFamily("Ub_FireKnifeAllies3","KnifeAllies")==Family::Fire,"a knife's third swing");
        check(armsFamily("Ub_StandReloadK98","K98")==Family::Reload&&armsFamily("Ub_LieReloadK98","K98")==Family::ProneReload,"reloads");
        check(armsFamily("Ub_StandRaiseWeaponColt","Colt")==Family::Deploy&&armsFamily("Ub_LieRaiseWeaponColt","Colt")==Family::ProneDeploy,"raising");
        check(armsFamily("Ub_StandBoltOperateK98","K98")==Family::Bolt,"a bolt");
        check(armsFamily("Ub_CrouchForwardBar1918","Bar1918")==Family::CrouchWalk&&armsFamily("Ub_LieForwardBar1918","Bar1918")==Family::Crawl,"crouched and crawling");
        check(armsFamily("Ub_CrouchToLieKnifeAllies","KnifeAllies")==Family::None,"a stance change plays nothing of its own");
        check(armsFamily("Ub_StandAimThompson","Mp40")==Family::None,"another weapon's state");
        check(armsFamily("Lb_RunForward","Thompson")==Family::None,"the legs' states are not the arms'");
        check(armsFamily("Ub_StandAimK98Sniper","K98")==Family::None,"K98Sniper is not K98");
        check(armsFamily("Ub_StandAim","")==Family::Idle,"no item: the hub's action");
        check(std::string(familyName(Family::ProneReload))=="prone reload","named for the log");
    }
    { // shots
        check(fireStateName(false,"Thompson")=="Ub_FireThompson"&&fireStateName(true,"Thompson")=="Ub_LieFireThompson","fire states");
        check(raiseStateName(false,true,"Colt")=="Ub_CrouchRaiseWeaponColt"&&raiseStateName(true,true,"Colt")=="Ub_LieRaiseWeaponColt","raise states");
        FireHold h;
        check(!h.holds(0),"nothing fired");
        h.shot(10,true,.1);                 // a Thompson's looping clip, a 10th of a second a round
        check(h.holds(10.3)&&!h.holds(10.4),"at least 0.35 s");
        h.shot(10.3,false,.1);
        check(h.holds(10.6)&&!h.holds(10.7),"a burst runs on");
        h.shot(20,true,1.25);              // a rifle's shot: its clip once through
        check(h.holds(21.2)&&!h.holds(21.3),"a one-shot clip once through");
        h.clear();check(!h.holds(21),"cleared");
        const std::vector<double> shots{1,1.1,1.2,5};
        check(shotsBetween(shots,1,1.2)==2&&shotsBetween(shots,0,10)==4&&shotsBetween(shots,1.2,1.2)==0&&shotsBetween(shots,2,1)==0,"shots between frames");
    }
    { // where things hang
        const auto w=windowPoint({.1f,.2f,.3f});
        check(near(w[0],.1f)&&near(w[1],.2f)&&near(w[2],-.3f),"the window's z is behind");
        const auto b=barePlace({.01f,-.04f,.09f});
        check(near(b[0],.18f)&&near(b[1],-.14f)&&near(b[2],.35f),"Skandia's place plus the hip offset");
        const auto o=armsOffset(vanillaCenter1pHands,{.01f,-.04f,.09f});
        check(near(o[0],-.11f)&&near(o[1],-1.6f)&&near(o[2],.19f),"center1pHands plus the hip offset");
        // The skeleton basis (soldierSkeletonBasis): skeleton y ahead, skeleton z down.
        const auto p=armsPoint({0,1,0},{0,0,0}),q=armsPoint({0,0,1},{0,0,0});
        check(near(p[2],1)&&near(p[1],0)&&near(q[1],-1)&&near(q[2],0),"(x, y, z) to (x, -z, y)");
        const auto r=armsPoint({.2f,.3f,-1.5f},o);
        check(near(r[0],.09f)&&near(r[1],-.1f)&&near(r[2],.49f),"then the offset");
    }
    if(failures){std::printf("%d failed\n",failures);return 1;}
    std::printf("replay_viewmodel: all passed\n");
    return 0;
}
