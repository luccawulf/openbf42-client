// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.9): the camera window's views, as pure maths (tests/replay_camera.cpp). The Vision Pro's
// camera window (ios/vision_replay_eyes.swift) looks at the battle through the followed player's eyes, from the
// game's chase camera, from Skandia's orbit or from the game's fly-by; ios/replay_bridge.mm calls these.
// Everything is in the table's frame: metres, BF x, y above the map's lowest ground, -z (a camera looks down -z).
//
// First person follows Skandia's replay viewer (bfstats tools/bf1942-models/viewer, replay-camera.js eyeAim and
// shotFix, replay-recording.js AIM_PITCH_SCALE, AIM_TWIST_SCALE and eyeLiftAt; MIT): the eye 0.65 / 0.12 / -0.7 m
// along the body's own up from his origin (the soldier template's setPoseCameraPos), the look his body turned by
// three times the recorded torso twist and raised by two and a half times the recorded aim pitch, laid onto his
// own rounds' axes within a quarter of a second of each. The chase and fly-by cameras are the game's
// (src/vehicle_seat.cpp VehicleCameraFrameHistory::transformation, modes 12 and 13 and the fly-by); the orbit is
// Skandia's (replay-camera.js updateOrbit: 6 m from a soldier, 2.4 radii from a hull, pitch -0.25..1.52).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bf::replay::camera {
constexpr float pi=3.14159265358979323846f;

struct Vec3 {float x=0,y=0,z=0;};
inline Vec3 operator+(Vec3 a,Vec3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline Vec3 operator-(Vec3 a,Vec3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline Vec3 operator-(Vec3 a){return {-a.x,-a.y,-a.z};}
inline Vec3 operator*(Vec3 a,float k){return {a.x*k,a.y*k,a.z*k};}
inline float dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline Vec3 cross(Vec3 a,Vec3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline float length(Vec3 a){return std::sqrt(dot(a,a));}
inline bool finite(Vec3 a){return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z);}
// Unit length, or fallback when it has none.
inline Vec3 normalized(Vec3 a,Vec3 fallback={0,0,-1}){
    const float n=length(a);
    return n>1e-6f&&std::isfinite(n)?a*(1/n):fallback;
}

// Quaternions as simd_quatf has them: x, y, z the vector part, Hamilton products, q v q* turning vectors.
struct Quat {float x=0,y=0,z=0,w=1;};
inline Quat operator*(Quat a,Quat b){
    return {a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
            a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
inline Quat conjugate(Quat q){return {-q.x,-q.y,-q.z,q.w};}
inline Quat normalized(Quat q){
    const float n=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
    if(!(n>1e-12f)||!std::isfinite(n))return {};
    return {q.x/n,q.y/n,q.z/n,q.w/n};
}
inline Vec3 rotate(Quat q,Vec3 v){
    const Vec3 u{q.x,q.y,q.z};
    const Vec3 c=cross(u,v);
    return v+c*(2*q.w)+cross(u,c)*2;
}
inline Quat aboutY(float angle){return {0,std::sin(angle/2),0,std::cos(angle/2)};}
inline Quat aboutX(float angle){return {std::sin(angle/2),0,0,std::cos(angle/2)};}
// A rotation from its basis: the columns are where x, y and z go.
inline Quat fromBasis(Vec3 c0,Vec3 c1,Vec3 c2){
    const float m00=c0.x,m10=c0.y,m20=c0.z,m01=c1.x,m11=c1.y,m21=c1.z,m02=c2.x,m12=c2.y,m22=c2.z;
    const float trace=m00+m11+m22;
    Quat q;
    if(trace>0){const float s=std::sqrt(trace+1)*2;q={(m21-m12)/s,(m02-m20)/s,(m10-m01)/s,s/4};}
    else if(m00>m11&&m00>m22){const float s=std::sqrt(1+m00-m11-m22)*2;q={s/4,(m01+m10)/s,(m02+m20)/s,(m21-m12)/s};}
    else if(m11>m22){const float s=std::sqrt(1+m11-m00-m22)*2;q={(m01+m10)/s,s/4,(m12+m21)/s,(m02-m20)/s};}
    else{const float s=std::sqrt(1+m22-m00-m11)*2;q={(m02+m20)/s,(m12+m21)/s,s/4,(m10-m01)/s};}
    return normalized(q);
}
// A camera at eye looking at target (it looks down its -z), its up as near up as the look allows.
inline Quat lookAt(Vec3 eye,Vec3 target,Vec3 up={0,1,0}){
    const Vec3 z=-normalized(target-eye);
    Vec3 x=cross(up,z);
    if(!(length(x)>1e-5f))x=cross(Vec3{0,0,1},z); // looking straight up or down
    x=normalized(x,{1,0,0});
    const Vec3 y=cross(z,x);
    return fromBasis(x,y,z);
}
// The heading of a forward direction, as the orbit's yaw counts it: 0 looking down -z, turning towards -x.
inline float headingOf(Vec3 forward){return std::atan2(-forward.x,-forward.z);}
inline float wrapAngle(float a){return std::atan2(std::sin(a),std::cos(a));}

// The ground under the cameras: the map's heights (table y), rows by BF z (the bridge's grid), and the water.
struct HeightGrid {
    uint32_t side=0;
    float worldSize=0;
    std::vector<float> heights; // side * side
    float water=-INFINITY;      // table y of the water's surface; -inf when the map has none
    // The ground at table x, z (bilinear; clamped at the map's edges). 0 when there is no grid.
    float at(float x,float z) const {
        if(side<2||heights.size()<size_t(side)*side||!(worldSize>0))return 0;
        const float last=float(side-1);
        const float gx=std::clamp((x+worldSize/2)/worldSize*last,0.f,last),gz=std::clamp((worldSize/2-z)/worldSize*last,0.f,last);
        if(!std::isfinite(gx)||!std::isfinite(gz))return 0;
        const uint32_t x0=std::min(uint32_t(gx),side-2),z0=std::min(uint32_t(gz),side-2);
        const float fx=gx-float(x0),fz=gz-float(z0);
        const auto h=[&](uint32_t cx,uint32_t cz){return heights[size_t(cz)*side+cx];};
        const float a=h(x0,z0)+(h(x0+1,z0)-h(x0,z0))*fx,b=h(x0,z0+1)+(h(x0+1,z0+1)-h(x0,z0+1))*fx;
        return a+(b-a)*fz;
    }
    // The ground or the water, whichever is higher.
    float floorAt(float x,float z) const {return std::max(at(x,z),water);}
};

// First person on foot -------------------------------------------------------------------------------------
enum class Stance:int {Stand=0,Crouch=1,Prone=2};
// The stance a recorded lower-body state declares, by its name (the recording's `anim` table): a transition
// takes the stance it goes to (Lb_StandToLie lies, Lb_LieToStand stands), then lying (Lb_Lie..., Lb_DieLie),
// crouching (Lb_Crouch...), else standing (running, swimming, falling, an unknown state).
inline Stance stanceOf(std::string_view state){
    std::string name(state);
    for(auto& c:name)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
    const auto ends=[&](std::string_view tail){return name.size()>=tail.size()&&name.compare(name.size()-tail.size(),tail.size(),tail)==0;};
    if(ends("tolie")||ends("toprone"))return Stance::Prone;
    if(ends("tocrouch"))return Stance::Crouch;
    if(ends("tostand"))return Stance::Stand;
    if(name.find("lie")!=std::string::npos||name.find("prone")!=std::string::npos)return Stance::Prone;
    if(name.find("crouch")!=std::string::npos)return Stance::Crouch;
    return Stance::Stand;
}
// The eye from his origin along his body's own up, per stance (setPoseCameraPos: 1.65 / 1.12 / 0.30 m over his feet,
// his origin a metre over them). Lying on a slope his up is the slope's (Skandia's eyeLiftAt).
constexpr float standingEye=.65f,crouchingEye=.12f,lyingEye=-.70f;
inline float eyeLift(Stance s){return s==Stance::Prone?lyingEye:s==Stance::Crouch?crouchingEye:standingEye;}
// A change of stance moves the eye over this long (seconds; about the engine's own transitions).
constexpr double stanceEase=.2;
// The eye's lift `since` seconds after his stance went from `from` to `to`.
inline float easedEyeLift(Stance from,Stance to,double since,double ease=stanceEase){
    if(from==to||!(ease>0)||!std::isfinite(since))return eyeLift(to);
    const float k=float(std::clamp(since/ease,0.0,1.0));
    return eyeLift(from)+(eyeLift(to)-eyeLift(from))*k;
}
// His eye: the origin plus the lift along the body's up.
inline Vec3 eyePosition(Vec3 origin,Quat body,float lift){return origin+rotate(body,{0,1,0})*lift;}

// The view's turn off his body (radians): yaw about the body's up, then pitch about its right.
struct Look {float yaw=0,pitch=0;};
// Radians of view per recorded degree (Skandia's replay viewer, AIM_TWIST_SCALE 3 and AIM_PITCH_SCALE 2.5: the
// recorded torso twist is a third of the view's turn, the aim pitch 0.4 of its raise, measured on the rounds).
constexpr float twistScale=3.f,pitchScale=2.5f;
inline Look recordedLook(float pitchDegrees,float twistDegrees){
    const float k=pi/180;
    return {std::isfinite(twistDegrees)?twistDegrees*twistScale*k:0.f,std::isfinite(pitchDegrees)?pitchDegrees*pitchScale*k:0.f};
}
// The camera's rotation: his body turned by the look's yaw about its up, raised by its pitch about its right.
inline Quat viewRotation(Quat body,Look look){return normalized(body*aboutY(look.yaw)*aboutX(look.pitch));}

// The shot snap. A hand weapon fires along the camera, so at a round the recording has exactly where he looked:
// within shotHold seconds of one the view is laid on its axis, whole at the round, eased across a burst (rounds
// closer than twice shotHold), gone shotHold from the nearest. A round further than 30 degrees of yaw or 20 of
// pitch off his recorded aim is not his view's (a respawn's first sample, a hand he no longer holds).
constexpr double shotHold=.25;
constexpr float shotMaxYaw=30*pi/180,shotMaxPitch=20*pi/180;
// What he throws or lays leaves above his view, not along it.
inline bool thrownWeapon(std::string_view weapon){
    std::string name(weapon);
    for(auto& c:name)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
    for(const char* word:{"grenade","dynamite","satchel","mine","tnt","exppack","explosivepack","charge","molotov","smoke"})
        if(name.find(word)!=std::string::npos)return true;
    return false;
}
// A round's axis as an offset from the recorded look at the round (body: his body then; look: his recorded look
// then; direction: the round's, table frame). None when it is too far off to be his view's.
inline std::optional<Look> shotOffset(Quat body,Look look,Vec3 direction){
    const float n=length(direction);
    if(!(n>.1f)||!std::isfinite(n))return std::nullopt;
    const Vec3 v=rotate(conjugate(normalized(body)),direction*(1/n));
    const Look off{wrapAngle(std::atan2(-v.x,-v.z)-look.yaw),std::asin(std::clamp(v.y,-1.f,1.f))-look.pitch};
    if(!(std::fabs(off.yaw)<=shotMaxYaw)||!(std::fabs(off.pitch)<=shotMaxPitch))return std::nullopt;
    return off;
}
struct ShotAxis {double t=0;Look offset;};
// The view's offset at t from the recorded look onto the rounds' axes (sorted by time).
inline Look shotFix(const std::vector<ShotAxis>& axes,double t){
    if(axes.empty())return {};
    const auto after=std::upper_bound(axes.begin(),axes.end(),t,[](double v,const ShotAxis& a){return v<a.t;});
    const ShotAxis* before=after==axes.begin()?nullptr:&*(after-1);
    const ShotAxis* next=after==axes.end()?nullptr:&*after;
    if(before&&next&&next->t-before->t<=2*shotHold){
        const float k=float((t-before->t)/(next->t-before->t));
        return {before->offset.yaw+(next->offset.yaw-before->offset.yaw)*k,before->offset.pitch+(next->offset.pitch-before->offset.pitch)*k};
    }
    const ShotAxis* nearest=!next||(before&&t-before->t<=next->t-t)?before:next;
    const float w=float(std::max(0.0,1-std::fabs(t-nearest->t)/shotHold));
    return {nearest->offset.yaw*w,nearest->offset.pitch*w};
}

// A soldier's eyes at t from a recording (bf::replay::Recording: soldierStateAt, animationStateNames, shotsBetween,
// objectPoseAt with its Pose): lift by his stance, eased from the state before over stanceEase; the look from the
// recorded twist and pitch, laid onto his own rounds' axes (every round his body fired along the camera within twice
// the hold of t). recorded: he has a state then (otherwise a standing eye looking along his body).
struct EyeLook {float lift=standingEye;Look look;Stance stance=Stance::Stand;bool zoomed=false,recorded=false;int item=-1,bits=0;};
template<class Pose> Quat tableRotation(const Pose& p){return normalized(Quat{-p.qx,-p.qy,p.qz,p.qw});} // BF's, z turned round
template<class Recording,class Pose> std::vector<ShotAxis> roundAxes(const Recording& rec,uint32_t body,double t){
    std::vector<ShotAxis> axes;
    for(const auto& shot:rec.shotsBetween(t-2*shotHold,t+2*shotHold+1e-6)){
        if(shot.object!=body||thrownWeapon(shot.weapon))continue;
        Pose pose;
        if(!rec.objectPoseAt(body,shot.t,pose))continue;
        const auto state=rec.soldierStateAt(body,shot.t);
        const Look look=state.valid?recordedLook(state.pitch,state.twist):Look{};
        if(const auto offset=shotOffset(tableRotation(pose),look,Vec3{shot.dx,shot.dy,-shot.dz}))axes.push_back({shot.t,*offset});
    }
    return axes; // the recording's shots are in time order
}
template<class Recording,class Pose> EyeLook eyeLookAt(const Recording& rec,uint32_t body,double t){
    EyeLook out;
    const auto s=rec.soldierStateAt(body,t);
    if(!s.valid)return out;
    const auto& names=rec.animationStateNames();
    const auto stanceAt=[&](int lower){return lower>=0&&size_t(lower)<names.size()?stanceOf(names[size_t(lower)]):Stance::Stand;};
    out.stance=stanceAt(s.lower);
    Stance from=out.stance;
    if(s.lowerSince>s.born){ // the state before this one, for the eye's travel between stances
        const auto before=rec.soldierStateAt(body,s.lowerSince-1e-4);
        if(before.valid)from=stanceAt(before.lower);
    }
    out.lift=easedEyeLift(from,out.stance,t-s.lowerSince);
    const Look recorded=recordedLook(s.pitch,s.twist);
    const Look fix=shotFix(roundAxes<Recording,Pose>(rec,body,t),t);
    out.look={recorded.yaw+fix.yaw,recorded.pitch+fix.pitch};
    out.zoomed=(s.bits&0x20)!=0;out.item=s.item;out.bits=s.bits;out.recorded=true;
    return out;
}

// The lens ------------------------------------------------------------------------------------------------
// The game's: one radian (57.3 degrees, vertical) on foot and in a seat; the near plane 0.2 m on foot, 0.1 m in a
// seat (a tank's interior is 9 cm ahead of its eye). Skandia's viewer uses the same.
constexpr float worldFovDegrees=57.2958f,footNear=.2f,seatNear=.1f;
// A zoom eases 0.3 of the way a 60 Hz frame (Skandia's ZOOM_EASE, the arms' own law) and snaps within 0.001 degrees.
inline float easeFov(float current,float target,float dt){
    if(!std::isfinite(current)||!std::isfinite(target))return target;
    const float k=1-std::pow(.7f,std::clamp(dt,0.f,1.f)*60);
    const float next=current+(target-current)*k;
    return std::fabs(target-next)<=.001f?target:next;
}
// A weapon's zoomFov (the game's FOV scalar: radians, the world's being 1) in degrees, or the world's when it has none.
inline float zoomFovDegrees(float zoomFov){
    return std::isfinite(zoomFov)&&zoomFov>.01f&&zoomFov<3?zoomFov*180/pi:worldFovDegrees;
}
// The far plane: the level's view distance or its fog's end, whichever is further, and a little more.
inline float farPlane(float viewDistance,float fogEnd){
    float d=std::max(std::isfinite(viewDistance)?viewDistance:0.f,std::isfinite(fogEnd)?fogEnd:0.f);
    if(!(d>1))d=500;
    return d*1.05f;
}
// The picture's pixels: the window's picture area at the display's scale, at most 2560 x 1440 (the game's own cap
// on the headset), keeping its shape; even sides, 16 at least.
inline void pictureSize(float widthPoints,float heightPoints,float scale,uint32_t& width,uint32_t& height){
    float w=widthPoints*(std::isfinite(scale)&&scale>0?scale:1),h=heightPoints*(std::isfinite(scale)&&scale>0?scale:1);
    if(!(w>=16)||!(h>=16)||!std::isfinite(w)||!std::isfinite(h)){width=1280;height=720;return;}
    const float k=std::min({1.f,2560/w,1440/h});
    width=std::max(16u,uint32_t(std::lround(w*k/2))*2);
    height=std::max(16u,uint32_t(std::lround(h*k/2))*2);
}

// The game's chase camera (mode 12) and front chase (mode 13) -----------------------------------------------
// vehicle_seat.cpp:221-237: d = the root's bounding radius x 1.2; the offset from the seat's Camera node eases
// towards -forward d + up 0.3 d - velocity 0.6 (front: forward and velocity turned round) by 1 - exp(-2 dt); the eye
// at least a metre over the ground; it looks at the Camera node with the world's up. A soldier (the game has no chase
// on foot): d = 3.6 m, looking at his eye.
struct ChaseState {Vec3 offset;bool ready=false;};
inline float chaseDistance(bool soldier,float radius){
    return soldier?3.6f:std::max(std::isfinite(radius)?radius:0.f,1.f)*1.2f;
}
inline Vec3 chaseEye(ChaseState& state,bool front,float dt,Vec3 anchor,Vec3 forward,Vec3 up,Vec3 velocity,float distance,
                     const HeightGrid* ground){
    if(!finite(velocity))velocity={};
    const Vec3 target=(front?forward:-forward)*distance+up*(distance*.3f)+(front?velocity*.6f:-velocity*.6f);
    if(!state.ready||!finite(state.offset)){state.offset=target;state.ready=true;}
    else{
        const float blend=1-std::exp(-2*std::clamp(dt,0.f,1.f));
        state.offset=state.offset+(target-state.offset)*blend;
    }
    Vec3 eye=anchor+state.offset;
    if(ground)eye.y=std::max(eye.y,ground->at(eye.x,eye.z)+1);
    return eye;
}

// The game's fly-by ------------------------------------------------------------------------------------------
// vehicle_seat.cpp:238-257: a point (forward x 1.2 radii + velocity x 0.3) x 3.2 ahead of the Camera node, at least
// a metre over the water, held (the game holds it 480 s) while the vehicle goes by; the eye at least 0.5 m over the
// ground, looking at the Camera node. Here it is renewed once the vehicle has gone as far past it as it was ahead.
// On foot: a point 8 m ahead and 3 m to the side, renewed once he is 20 m beyond it.
struct FlybyState {bool valid=false;Vec3 point,heading;float lead=0;double since=0;};
constexpr double flybyHold=480;
constexpr float footFlybyAhead=8,footFlybySide=3,footFlybyBeyond=20;
inline Vec3 flybyEye(FlybyState& state,bool soldier,double now,Vec3 anchor,Vec3 forward,Vec3 velocity,float radius,
                     const HeightGrid* ground){
    if(!finite(velocity))velocity={};
    const Vec3 heading=normalized(Vec3{forward.x,0,forward.z});
    bool renew=!state.valid||!(now>=state.since)||now-state.since>=flybyHold||!finite(state.point);
    if(!renew){
        const Vec3 d=anchor-state.point;
        const float beyond=soldier?footFlybyBeyond:std::max(state.lead,5.f);
        const float far=soldier?3*footFlybyBeyond:4*state.lead+100;
        renew=dot(Vec3{d.x,0,d.z},state.heading)>beyond||length(d)>far;
    }
    if(renew){
        Vec3 point;
        if(soldier){
            const Vec3 right{-heading.z,0,heading.x};
            point=anchor+heading*footFlybyAhead+right*footFlybySide;
        }else{
            const float r=std::max(std::isfinite(radius)?radius:0.f,1.f);
            point=anchor+(forward*(1.2f*r)+velocity*.3f)*3.2f;
        }
        if(ground&&std::isfinite(ground->water))point.y=std::max(point.y,ground->water+1);
        state.valid=true;state.point=point;state.heading=heading;state.since=now;
        state.lead=std::max(length(Vec3{point.x-anchor.x,0,point.z-anchor.z}),1.f);
    }
    Vec3 eye=state.point;
    if(ground)eye.y=std::max(eye.y,ground->at(eye.x,eye.z)+.5f);
    return eye;
}

// Skandia's orbit ------------------------------------------------------------------------------------------
// replay-camera.js: 6 m from a soldier, looking 1.2 m over his feet; 2.4 radii from a hull (8..400 m), looking
// 0.15 radii over its root; zoom 0.25..25 (1.5..1500 m); pitch -0.25..1.52 rad, starting 0.35 up and behind;
// the eye at least 0.6 m over the ground or the water. A drag turns it 0.005 rad a point and tilts it 0.004.
constexpr float orbitPitchMin=-.25f,orbitPitchMax=1.52f,orbitStartPitch=.35f,orbitClearance=.6f;
constexpr float orbitZoomMin=.25f,orbitZoomMax=25,orbitDistanceMin=1.5f,orbitDistanceMax=1500;
constexpr float orbitTurn=.005f,orbitTilt=.004f,orbitSmooth=.05f;
constexpr float soldierOrigin=1.f; // his origin over his feet (the soldier template's character height)
inline float orbitBase(bool soldier,float radius){
    return soldier?6.f:std::clamp((std::isfinite(radius)?radius:4.f)*2.4f,8.f,400.f);
}
inline float clampOrbitPitch(float pitch){return std::isfinite(pitch)?std::clamp(pitch,orbitPitchMin,orbitPitchMax):orbitStartPitch;}
inline float clampOrbitZoom(float zoom){return std::isfinite(zoom)?std::clamp(zoom,orbitZoomMin,orbitZoomMax):1.f;}
inline float orbitDistance(float base,float zoom){return std::clamp(base*clampOrbitZoom(zoom),orbitDistanceMin,orbitDistanceMax);}
inline Vec3 orbitTarget(bool soldier,Vec3 origin,float radius){
    return soldier?origin+Vec3{0,1.2f-soldierOrigin,0}:origin+Vec3{0,(std::isfinite(radius)?radius:4.f)*.15f,0};
}
inline Vec3 orbitEye(Vec3 target,float yaw,float pitch,float distance,const HeightGrid* ground){
    const float p=clampOrbitPitch(pitch);
    Vec3 eye=target+Vec3{std::sin(yaw)*std::cos(p),std::sin(p),std::cos(yaw)*std::cos(p)}*distance;
    if(ground)eye.y=std::max(eye.y,ground->floorAt(eye.x,eye.z)+orbitClearance);
    return eye;
}
// The orbit's input eases over orbitSmooth seconds.
inline float easeOrbit(float current,float target,float dt){
    if(!std::isfinite(current))return target;
    return current+(target-current)*(1-std::exp(-std::clamp(dt,0.f,1.f)/orbitSmooth));
}
}
