// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.9): the followed player's weapon in first person, the parts free of the engine (checked by
// tests/replay_viewmodel.cpp on any compiler). ios/replay_viewmodel.mm builds the game's first-person arms and
// weapon from the user's own files and poses them from the recording; ios/vision_replay_viewmodel.swift draws them
// under the first-person window's eye. Design: docs/superpowers/specs/2026-12-08-replay-table-0229-design.md, part 4.
//
// How the game draws it (src/soldier_model.cpp SoldierFirstPersonModel, soldier_armed_visual.hpp, viewer.mm's
// first-person pass): the soldier's first-person parts (setIsFirstPersonPart 1: the nation's sleeves and hands) are
// skinned to his skeleton and posed by his upper-body state machine's first-person clips (each state's second clip);
// the skeleton hangs from the camera at soldierFirstPersonRoot, camera x T(center1pHands + hand offset) x the
// skeleton's basis; the held weapon is bound to that skeleton's right hand. The hand offset eases each frame a quarter
// of the way toward the weapon's soldierCameraPosition (its soldierZoomPosition while zoomed). The pass has its own
// projection: set1pFov radians (vertical) times the zoom's soldierZoomFov, near plane 5 cm, drawn over the world.
// Where a weapon has no first-person rig, its third-person mesh stands in at the place Skandia's replay viewer gives
// it (arms-rig.js VIEWMODEL_BASE), as his viewer does.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace bf::replay::view {
constexpr float pi=3.14159265358979323846f;
// The game's first-person pass: its near plane (viewer.mm drawVehicle, metalReversedProjectionMatrix(.., .05f, ..)).
constexpr float gameNear=.05f;
// The first-person window's near plane on foot (the 0.22.9 design, part 3).
constexpr float eyeNear=.2f;
// What a scaled rig keeps clear of the near plane, as a share of it.
constexpr float nearMargin=1.03f;
// The vanilla soldier's constants (Objects/Soldiers/Common/CommonSoldierData.inc), for a template that lacks them.
constexpr std::array<float,3> vanillaCenter1pHands{-.12f,-1.56f,.1f};
constexpr float vanillaFirstPersonFov=.47f;
// Where Skandia's replay viewer hangs a weapon with no first-person rig (arms-rig.js VIEWMODEL_BASE: "chosen so the
// Thompson's hip pose lands where the eyeballed viewmodel used to sit"), in the game's camera frame (x right, y up,
// z ahead; his three.js frame's z turned round). Credit: Skandia's replay viewer (bfstats, MIT).
constexpr std::array<float,3> bareBase{.17f,-.10f,.26f};

// The first-person pass's projection made up for in the window's: the window draws the rig with its own (world) FOV,
// so the rig is stretched across the view (x and y, in the eye's frame) by tan(world/2) / tan(firstPerson/2) and
// lands on the screen where the game's own narrower lens puts it (a point at x, y, depth z shows at x/(z tan(fov/2))).
// Both FOVs vertical, radians. 1 when either is unusable.
inline float fovScale(float worldFov,float firstPersonFov){
    if(!std::isfinite(worldFov)||!std::isfinite(firstPersonFov)||!(worldFov>0)||!(firstPersonFov>0)||worldFov>=pi||firstPersonFov>=pi)return 1;
    const float k=std::tan(worldFov/2)/std::tan(firstPersonFov/2);
    return std::isfinite(k)?std::clamp(k,.05f,20.f):1.f;
}
inline float radians(float degrees){return degrees*pi/180;}

// The window's near plane (0.2 m) is four times the game's first-person one (0.05 m): parts the game shows between
// them would be cut. Scaling the rig about the eye by the same amount on all three axes changes nothing on the screen
// (a perspective projection sees x/z and y/z only), so the rig is pushed out until the nearest part the game shows is
// just beyond the window's near plane: never shrunk, at most as far as the two planes are apart. nearest: the depth of
// that part (NearestVisible), metres.
inline float nearScale(float nearest,float near=eyeNear,float gameNearPlane=gameNear){
    if(!std::isfinite(nearest)||!(nearest>0)||!std::isfinite(near)||!(near>0))return 1;
    const float most=gameNearPlane>0?std::max(1.f,near/gameNearPlane)*nearMargin:1.f;
    return std::clamp(near*nearMargin/nearest,1.f,most);
}
// The nearest depth among the points the game's first-person pass shows: those in front of its near plane and inside
// its view (tanHalf: tan of half its vertical FOV; aspect: as wide as any window, 2.4 : 1). Points in the window's
// camera frame (RealityKit's: x right, y up, -z ahead), before any stretch or scale.
struct NearestVisible {
    float tanHalf=std::tan(vanillaFirstPersonFov/2),aspect=2.4f;
    float nearest=INFINITY;
    void add(float x,float y,float z){
        const float depth=-z;
        if(!std::isfinite(depth)||!(depth>=gameNear)||!std::isfinite(x)||!std::isfinite(y))return;
        const float reach=depth*tanHalf*1.02f;
        if(std::fabs(y)>reach||std::fabs(x)>reach*aspect)return;
        nearest=std::min(nearest,depth);
    }
};

// The engine's per-display-frame eases (frame_share.hpp frameBlend: part of the way each 60th of a second), made
// independent of the window's frame rate. The share of the way to go in `seconds` (at most a second's worth).
inline float easeShare(float part,double seconds){
    if(!std::isfinite(seconds)||!(seconds>0)||!(part>0))return 0;
    if(part>=1)return 1;
    return 1-float(std::pow(1.0-double(part),std::min(seconds,1.0)*60));
}
// The hand offset and the first-person FOV modifier between hip and zoom (soldier_model.cpp soldierHandOffsetStep: a
// quarter of the way a frame; soldierFovModifierStep: 0.3 of the way, the target once within 0.001). In real time:
// it keeps easing while the replay is paused, as the engine's display clock does. The first step starts at the target.
struct ViewEase {
    std::array<float,3> offset{0,0,0};
    float fovModifier=1;
    bool started=false;
    void snap(const std::array<float,3>& o,float m){offset=o;fovModifier=m;started=true;}
    void step(const std::array<float,3>& o,float m,double seconds){
        if(!started){snap(o,m);return;}
        const float a=easeShare(.25f,seconds);
        for(size_t k=0;k<3;++k)offset[k]+=(o[k]-offset[k])*a;
        if(std::fabs(fovModifier-m)<=.001f)fovModifier=m;
        else fovModifier+=(m-fovModifier)*easeShare(.3f,seconds);
    }
};

// A weapon's zoom (hand_weapon.cpp: zoomFov, soldierZoomFov, soldierCameraPosition, soldierZoomPosition, useScope).
struct ZoomParameters {
    float fieldOfView=-1,soldierFieldOfView=-1;
    std::array<float,3> cameraPosition{0,0,0},zoomPosition{0,0,0};
    bool useScope=false;
};
// What the zoom bit asks for, as WeaponZoomState::set does it: a weapon with no zoomFov never zooms; zoomed, the hand
// offset goes to the zoom position and the first-person FOV takes soldierZoomFov, when the weapon has one; a scoped
// weapon shows its scope instead of the arms.
struct ZoomTargets {
    std::array<float,3> offset{0,0,0};
    float fovModifier=1,fieldOfView=-1; // fieldOfView: the world's zoom FOV (radians), -1 unzoomed
    bool zoomed=false,scope=false;
};
inline ZoomTargets zoomTargets(const ZoomParameters& p,bool zoomBit){
    ZoomTargets out;out.offset=p.cameraPosition;
    if(!zoomBit||!(p.fieldOfView>0))return out;
    out.zoomed=true;out.scope=p.useScope;out.fieldOfView=p.fieldOfView;
    if(p.soldierFieldOfView>0){out.fovModifier=p.soldierFieldOfView;out.offset=p.zoomPosition;}
    return out;
}

// When the arms are not drawn. The animation flags (animation_script.cpp's console constants) of the recorded lower
// and upper states, and the recording's bits (replay_recording.hpp SoldierState: 0x10 parachute open, 0x20 zoomed).
constexpr uint32_t hideWeaponFlag=2,swimmingFlag=8,climbingFlag=16; // c_AsmHideWeapon, c_AsmIsSwimming, c_AsmIsClimbing
constexpr int parachuteBit=0x10,zoomBit=0x20;
enum class Hidden:int {Shown=0,NotAsked,Nobody,InVehicle,Swimming,Climbing,Parachute,WeaponAway,Scope,NoRig,NoPose};
struct HideInput {
    bool asked=true;     // the window shows first person on foot (the caller's `visible`)
    bool present=true;   // the player is on the battlefield now
    bool onFoot=true;    // shown on a soldier of his own, not in a vehicle
    uint32_t lowerFlags=0,upperFlags=0;
    int bits=0;
    bool scope=false;    // a scoped weapon, zoomed
    bool rig=true;       // something to draw for him (arms or the stand-in weapon)
    bool posed=true;     // the arms have taken a first-person clip (the engine's hasSampledPose)
};
inline Hidden hiddenBy(const HideInput& in){
    if(!in.asked)return Hidden::NotAsked;
    if(!in.present)return Hidden::Nobody;
    if(!in.onFoot)return Hidden::InVehicle;
    const uint32_t flags=in.lowerFlags|in.upperFlags;
    if(flags&swimmingFlag)return Hidden::Swimming;
    if(flags&climbingFlag)return Hidden::Climbing;
    if(in.bits&parachuteBit)return Hidden::Parachute;
    if(flags&hideWeaponFlag)return Hidden::WeaponAway; // the engine's c_AsmHideWeapon: dying, on a ladder, under a chute
    if(in.scope)return Hidden::Scope;                  // the scope's picture instead (viewer.mm finishSoldierModelFrame)
    if(!in.rig)return Hidden::NoRig;
    if(!in.posed)return Hidden::NoPose;
    return Hidden::Shown;
}
inline const char* hiddenName(Hidden h){
    switch(h){
    case Hidden::Shown:return "shown";
    case Hidden::NotAsked:return "not in first person on foot";
    case Hidden::Nobody:return "not on the battlefield";
    case Hidden::InVehicle:return "in a vehicle";
    case Hidden::Swimming:return "swimming";
    case Hidden::Climbing:return "on a ladder";
    case Hidden::Parachute:return "under a parachute";
    case Hidden::WeaponAway:return "the weapon is put away";
    case Hidden::Scope:return "looking through a scope";
    case Hidden::NoRig:return "nothing to draw for his weapon";
    case Hidden::NoPose:return "no first-person clip yet";
    }
    return "?";
}

// What a recorded upper state plays on the arms, for the log and the tests: its family, as Skandia's replay viewer
// names them (replay-viewmodel.js ARMS_FAMILY, credit: Skandia's replay viewer, bfstats, MIT). The engine itself picks
// the clip (the state's own first-person clip, through its state machine); a state with none leaves the arms as they
// were. Ub_<action><item>[n]; the action decides, the number picks a fidget or a knife's swing.
enum class Family:int {None=0,Idle,Walk,Run,Crouch,CrouchWalk,Prone,Crawl,Fire,ProneFire,Reload,ProneReload,Deploy,CrouchDeploy,ProneDeploy,Bolt,ProneBolt};
inline const char* familyName(Family f){
    static const char* names[]={"none","idle","walk","run","crouch","crouched walk","prone","crawl","fire","prone fire","reload",
        "prone reload","deploy","crouched deploy","prone deploy","bolt","prone bolt"};
    const int i=int(f);
    return i>=0&&i<int(sizeof names/sizeof *names)?names[i]:"?";
}
inline std::string lowered(std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;}
inline Family armsFamily(const std::string& state,const std::string& item){
    const auto s=lowered(state),w=lowered(item);
    if(s.size()<4||s.compare(0,3,"ub_")!=0)return Family::None;
    std::string action=s.substr(3);
    // The item's name at the end, perhaps a number after it (the fidgets Ub_IdleMp402, the swings Ub_FireKnifeAllies3).
    if(!w.empty()){
        const auto at=action.rfind(w);
        if(at==std::string::npos||at==0)return Family::None;
        const auto tail=action.substr(at+w.size());
        if(!std::all_of(tail.begin(),tail.end(),[](char c){return c>='0'&&c<='9';}))return Family::None;
        action=action.substr(0,at);
    }
    static const std::pair<const char*,Family> table[]={
        {"standaim",Family::Idle},{"stand",Family::Idle},{"idle",Family::Idle},
        {"walkforward",Family::Walk},{"walkbackward",Family::Walk},{"turn",Family::Walk},{"standjump",Family::Walk},
        {"runforward",Family::Run},{"runbackward",Family::Run},{"strafeleft",Family::Run},{"straferight",Family::Run},
        {"runjump",Family::Run},{"runjumpbackward",Family::Run},
        {"fire",Family::Fire},{"standreload",Family::Reload},{"standraiseweapon",Family::Deploy},
        {"crouch",Family::Crouch},{"crouchforward",Family::CrouchWalk},{"crouchbackward",Family::CrouchWalk},
        {"crouchstrafeleft",Family::CrouchWalk},{"crouchstraferight",Family::CrouchWalk},{"crouchturn",Family::CrouchWalk},
        {"crouchraiseweapon",Family::CrouchDeploy},
        {"lie",Family::Prone},{"lieforward",Family::Crawl},{"liebackward",Family::Crawl},{"liestrafeleft",Family::Crawl},
        {"liestraferight",Family::Crawl},{"lieturnleft",Family::Crawl},{"lieturnright",Family::Crawl},
        {"liefire",Family::ProneFire},{"liereload",Family::ProneReload},{"lieraiseweapon",Family::ProneDeploy},
        {"standboltoperate",Family::Bolt},{"lieboltoperate",Family::ProneBolt}};
    for(const auto& [name,family]:table)if(action==name)return family;
    return Family::None;
}

// The torso's state a shot starts, as the engine's input would (BFSoldier::triggerFireAnimation: Ub_Fire, lying
// Ub_LieFire, the item's own), and the one a new item in hand raises it with (SoldierArmedVisual::raise).
inline std::string fireStateName(bool lying,const std::string& item){return std::string(lying?"Ub_LieFire":"Ub_Fire")+item;}
inline std::string raiseStateName(bool lying,bool crouching,const std::string& item){
    return std::string(lying?"Ub_LieRaiseWeapon":crouching?"Ub_CrouchRaiseWeapon":"Ub_StandRaiseWeapon")+item;
}

// How long a shot keeps the torso in its fire state (as the third-person soldiers, replay_models.mm 0.22.8): the
// fire clip once through (at least 0.35 s) from the shot that started it; each later shot of the burst keeps it
// 0.35 s more, so a looping fire clip (the Thompson's, the MP40's) runs on through a burst and stops after it.
struct FireHold {
    double until=-1;
    void shot(double t,bool starting,double clipSeconds){
        if(starting)until=t+std::max(.35,std::isfinite(clipSeconds)?clipSeconds:.35);
        else if(until>=0)until=std::max(until,t+.35);
    }
    bool holds(double t)const{return until>=0&&t<=until;}
    void clear(){until=-1;}
};
// The shots in (from, to] of a list in time order.
inline size_t shotsBetween(const std::vector<double>& times,double from,double to){
    if(!(to>from))return 0;
    const auto a=std::upper_bound(times.begin(),times.end(),from),b=std::upper_bound(times.begin(),times.end(),to);
    return size_t(b-a);
}

// Points between the game's camera frame (x right, y up, z ahead: BF's) and the window's (RealityKit's, z behind).
inline std::array<float,3> windowPoint(const std::array<float,3>& bf){return {bf[0],bf[1],-bf[2]};}
// Where the stand-in weapon hangs in the game's camera frame: Skandia's place plus the hand offset (his toCamera).
inline std::array<float,3> barePlace(const std::array<float,3>& handOffset){
    return {bareBase[0]+handOffset[0],bareBase[1]+handOffset[1],bareBase[2]+handOffset[2]};
}
// The skeleton's first-person root offset in the game's camera frame (soldierFirstPersonRoot: center1pHands plus the
// eased hand offset); its basis turns the skeleton's (x, y, z) to (x, -z, y) before it.
inline std::array<float,3> armsOffset(const std::array<float,3>& center,const std::array<float,3>& handOffset){
    return {center[0]+handOffset[0],center[1]+handOffset[1],center[2]+handOffset[2]};
}
inline std::array<float,3> armsPoint(const std::array<float,3>& skeleton,const std::array<float,3>& offset){
    return {skeleton[0]+offset[0],-skeleton[2]+offset[1],skeleton[1]+offset[2]};
}
}
