// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.7): the game's own effects as RealityKit particle emitters, and its projectiles' flights.
// The parts free of the engine's types, so tests/replay_effects_math.cpp checks them on any compiler;
// ios/replay_effects.mm feeds them from ParticleEffects::describe, the weapon catalogue and the terrain.
// Design: docs/superpowers/specs/2026-12-07-replay-table-0227-design.md ("The game's effects and projectiles").
#pragma once
#include "replay_json.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bf::replay::fx {
constexpr float pi=3.14159265358979f;
using Vec3=std::array<float,3>;

// ---- The engine's distributions and curves (src/particle_effects.hpp) as plain numbers ----

// ParticleDistribution: None keeps `first`; Uniform first..second; Exponential mean first; Normal mean first,
// deviation second; signedValue flips the sign at random.
struct Distribution {
    enum Kind:int {None=0,Uniform=1,Exponential=2,Normal=3};
    int kind=None;float first=0,second=0;bool signedValue=false;
};
// A value as RealityKit takes it: mean ± variation.
struct Spread {float mean=0,variation=0;};
inline Spread spreadOf(const Distribution& d){
    Spread s{d.first,0};
    if(d.kind==Distribution::Uniform)s={(d.first+d.second)/2,std::fabs(d.second-d.first)/2};
    else if(d.kind==Distribution::Exponential)s={d.first,std::fabs(d.first)};
    else if(d.kind==Distribution::Normal)s={d.first,std::fabs(d.second)};
    if(d.signedValue)s={0,std::fabs(s.mean)+s.variation}; // either sign: centred on zero
    return s;
}
// The size of a value whatever its sign (an intensity's rate uses its absolute value).
inline float magnitudeOf(const Distribution& d){Distribution u=d;u.signedValue=false;return std::fabs(spreadOf(u).mean);}

// ParticleCurve: 101 samples over a particle's life (0 at birth, 100 at its end).
using Curve=std::array<float,101>;
inline Curve flat(float value){Curve c;c.fill(value);return c;}
inline float curveAt(const Curve& c,float fraction){ // ParticleCurve::at
    const float position=100*std::clamp(fraction,0.f,1.f);const size_t index=size_t(position);
    if(index>=100)return c[100];
    const float t=position-float(index);return (1-t)*c[index]+t*c[index+1];
}
inline float curveMean(const Curve& c){double sum=0;for(size_t i=0;i<100;++i)sum+=(double(c[i])+c[i+1])*.5;return float(sum/100);}
inline float curvePeak(const Curve& c){return *std::max_element(c.begin(),c.end());}

// ---- Mapping one sprite emitter onto RealityKit's ParticleEmitterComponent ----

// RealityKit grows a particle linearly (to a power) from size to size × endMultiplier. `start` is the curve's
// value used as the birth size: a curve starting at nothing starts at a tenth of its peak; one that swells in
// the middle and shrinks again keeps its mean size throughout.
struct SizeShape {float start=1,endMultiplier=1,power=1;};
inline SizeShape sizeShape(const Curve& c){
    const float peak=curvePeak(c);
    if(!(peak>0))return {0,1,1};
    const float first=std::max(c[0],0.f),last=std::max(c[100],0.f);
    if(peak>1.5f*std::max(first,last))return {curveMean(c),1,1};
    SizeShape s;s.start=std::max(first,.1f*peak);s.endMultiplier=last/s.start;
    const float span=last-s.start;
    if(std::fabs(span)>1e-4f*peak){
        const float fraction=(curveAt(c,.5f)-s.start)/span; // how far it has come by half its life
        if(fraction>1e-3f&&fraction<1-1e-3f)s.power=std::clamp(float(std::log(double(fraction))/std::log(.5)),.1f,10.f);
    }
    return s;
}

// RealityKit's opacity presets, chosen by the alpha curve's shape; the colour's alpha carries its peak.
enum class Opacity:int32_t {Constant=0,LinearFadeOut=1,LinearFadeIn=2,GradualFadeInOut=3,QuickFadeInOut=4,EaseFadeIn=5,EaseFadeOut=6};
struct OpacityFit {Opacity shape=Opacity::Constant;float peak=0;}; // peak: 0..255
inline OpacityFit opacityFit(const Curve& alpha){
    OpacityFit f;f.peak=std::clamp(curvePeak(alpha),0.f,255.f);
    if(!(f.peak>0))return f;
    const float a0=std::max(alpha[0],0.f)/f.peak,a1=std::max(alpha[100],0.f)/f.peak;
    const float area=std::max(curveMean(alpha),0.f)/f.peak; // 1/2 for a straight fade, more when it holds
    const bool startHigh=a0>=.7f,endHigh=a1>=.7f,startLow=a0<.35f,endLow=a1<.35f;
    if(startHigh&&endHigh)f.shape=Opacity::Constant;
    else if(!startLow&&endLow)f.shape=area>.6f?Opacity::EaseFadeOut:Opacity::LinearFadeOut;
    else if(startLow&&!endLow)f.shape=area>.6f?Opacity::EaseFadeIn:Opacity::LinearFadeIn;
    else if(startLow&&endLow)f.shape=area>.6f?Opacity::QuickFadeInOut:Opacity::GradualFadeInOut;
    else f.shape=a1<a0?Opacity::LinearFadeOut:Opacity::LinearFadeIn; // in between: the way it leans
    return f;
}

// The way an emitter throws its particles, from its positionalSpeedIn{Right,Up,Dof} (its own axes): the mean
// velocity's direction and size, how much the speed varies along it, and the cone the sideways variation makes.
// No mean direction (every axis centred on zero, an explosion's burst): every way at once.
struct Emission {Vec3 direction{0,1,0};float speed=0,speedVariation=0,spreadingAngle=0;};
inline Emission emission(Spread right,Spread up,Spread forward){
    Emission e;
    const float m[3]={right.mean,up.mean,forward.mean},h[3]={right.variation,up.variation,forward.variation};
    const float length=std::sqrt(m[0]*m[0]+m[1]*m[1]+m[2]*m[2]),range=std::sqrt(h[0]*h[0]+h[1]*h[1]+h[2]*h[2]);
    if(length<1e-3f){
        e.speed=range*.6f;e.speedVariation=range*.4f;e.spreadingAngle=range>0?pi:0;
        return e;
    }
    float across=0,along=0;
    for(int i=0;i<3;++i){const float d=m[i]/length;e.direction[size_t(i)]=d;across+=h[i]*h[i]*(1-d*d);along+=h[i]*h[i]*d*d;}
    e.speed=length;e.speedVariation=std::sqrt(along);e.spreadingAngle=std::atan2(std::sqrt(std::max(across,0.f)),length);
    return e;
}

// How many particles one emitting cycle makes, as ParticleScene's schedule: the first at once, then one every
// 1/|intensity × curve(age)| seconds (100 s when the rate is nothing) while the emitter is younger than its life.
inline int emissionCount(float intensity,const Curve& curve,float lifetime,int cap=4000){
    if(!(lifetime>0)||!std::isfinite(lifetime))return 0;
    int count=0;double next=0;
    const double end=double(lifetime)*(1-1e-5); // the float clock's rounding does not add one at the very end
    while(next<end&&count<cap){
        ++count;
        const float rate=std::fabs(intensity*curveAt(curve,float(next/lifetime)));
        next+=rate<1.1920928955078125e-7f||!std::isfinite(rate)?100.0:1.0/rate;
    }
    return count;
}

// A sprite's animation frames (originalParticleUV): a grid of floor(√frames) cells a side, one more when frames
// does not divide by it; the cell is floor(frame × grid), and frame grows by animationSpeed/frames a second.
struct ImageGrid {int side=0;float frameRate=0,frameRateVariation=0;int initialFrame=0,initialFrameVariation=0;};
inline ImageGrid imageGrid(unsigned frames,Spread animationSpeed,float animationCurveMean,Spread initialFrame){
    ImageGrid g;if(frames==0)return g;
    unsigned side=unsigned(std::sqrt(double(frames)));if(side==0)side=1;if(frames%side)++side;
    if(side<2)return g; // one picture: no sequence
    g.side=int(side);
    const float cellsPerFrame=float(side)/float(frames);
    g.frameRate=std::fabs(animationSpeed.mean*animationCurveMean)*cellsPerFrame;
    g.frameRateVariation=animationSpeed.variation*std::fabs(animationCurveMean)*cellsPerFrame;
    const int cells=int(side*side);
    g.initialFrame=((int(std::floor(initialFrame.mean*float(side)))%cells)+cells)%cells;
    g.initialFrameVariation=std::min(cells,int(std::ceil(initialFrame.variation*float(side))));
    return g;
}

// How the game blends a sprite, as RealityKit can draw it (0.22.8). The game draws texel × colour with the
// texel's alpha (SrcAlpha, or InvSrcAlpha) as the source factor and One (additive), InvSrcAlpha or DestAlpha as
// the destination's (viewer.mm's particle pipelines); DestAlpha adds, as the frame's alpha is 1 wherever
// something was drawn (viewer.mm draws it emissive). Nearly every BF1942 sprite texture is white throughout
// with its shape only in its alpha, so a blend that leaves that alpha out draws a square. RealityKit offers
// alpha and additive modes and premultiplies: the textures go up premultiplied (alpha-blended sprites), or with
// the alpha worked into the colour and made opaque (additive ones), which reads the same in either mode.
// InvSrcAlpha as the source factor adds the colour weighted by one less the alpha where the alpha is not 0
// (the game discards a texel whose alpha is 0).
enum class SpriteTexture:int32_t {Premultiplied=0,Additive=1,InverseAdditive=2};
struct SpriteBlend {bool additive=false;SpriteTexture texture=SpriteTexture::Premultiplied;};
inline SpriteBlend spriteBlend(bool destinationOne,bool inverseSourceAlpha,bool destinationAlpha){
    if(inverseSourceAlpha)return {true,SpriteTexture::InverseAdditive};
    if(destinationOne||destinationAlpha)return {true,SpriteTexture::Additive};
    return {false,SpriteTexture::Premultiplied};
}
// RGBA bytes made ready for RealityKit, in place (as spriteBlend says).
inline void prepareSpriteTexture(std::vector<uint8_t>& rgba,SpriteTexture kind){
    for(size_t i=0;i+3<rgba.size();i+=4){
        const unsigned a=rgba[i+3];
        unsigned weight=a;
        if(kind==SpriteTexture::InverseAdditive)weight=a==0?0:255-a;
        for(size_t c=0;c<3;++c)rgba[i+c]=uint8_t((unsigned(rgba[i+c])*weight+127)/255);
        if(kind!=SpriteTexture::Premultiplied)rgba[i+3]=255;
    }
}

// One emitter as ParticleEffects::describe gives it (ParticleEmitterSummary), in plain numbers.
struct EmitterSource {
    std::array<float,12> relative{1,0,0, 0,1,0, 0,0,1, 0,0,0}; // its right, up, forward axes and origin in the effect's frame
    std::vector<Distribution> bundleLifetimes;                   // enclosing bundles' timeToLive, outermost first
    Distribution delay,lifetime{Distribution::None,10,0,false},intensity{Distribution::None,1,0,false};
    Curve intensityCurve=flat(1);
    std::array<Distribution,3> position,speed;                   // in dof (forward), up, right, the engine's order
    float startProbability=1;bool looping=false,overDamage=false;
    Distribution particleLifetime{Distribution::None,10,0,false},gravity{Distribution::None,1,0,false},drag,
        size{Distribution::None,1,0,false},rotation{Distribution::None,1,0,false},rotationSpeed{Distribution::None,1,0,false},
        frame{Distribution::None,1,0,false},animationSpeed{Distribution::None,1,0,false},colorOffset;
    Curve sizeCurve=flat(1),gravityCurve=flat(1),dragCurve=flat(1),rotationCurve=flat(1),animationCurve=flat(1);
    std::array<Curve,4> color{flat(255),flat(255),flat(255),flat(255)}; // RGBA 0..255
    unsigned frames=0;bool additive=false,staticColor=false;
    bool inverseSourceAlpha=false,destinationAlpha=false; // srcBlendMode BMInvSourceAlpha, destBlendMode BMDestAlpha (0.22.8)
    float intensityAtSpeed=0;    // its rate is times the carrier's speed over this (0: none; wheel dust, 0.22.8)
};
// The emitter as RealityKit takes it, in BF metres and seconds, in the effect's frame (x right, y up, z forward).
struct EmitterNumbers {
    bool visible=true;                // false: the game would draw nothing (no particle, or alpha 8 or less throughout)
    Vec3 origin{0,0,0};               // where it emits from
    Vec3 direction{0,1,0};            // the way it emits (unit)
    Vec3 box{0,0,0};                  // half-extents of its birth box along the effect's axes; 0: a point
    float speed=0,speedVariation=0,spreadingAngle=0; // m/s, radians
    float birthRate=0;                // particles a second while it emits
    float delay=0,emitDuration=0;     // when it starts after the effect, and for how long one cycle emits
    bool looping=false;float idle=0;  // looping: it emits again after `idle` (the delay sampled anew)
    float stopAfter=-1;               // its bundle's life ends it (s); -1 none
    float probability=1;              // the chance it starts at all
    float lifeSpan=0,lifeSpanVariation=0;
    float size=0,sizeVariation=0,sizeEnd=1,sizePower=1; // full width at birth; end multiplier and its power
    float accelerationY=0,damping=0;  // m/s² (gravity), RealityKit's damping (the game's drag)
    float angle=0,angleVariation=0,angularSpeed=0,angularSpeedVariation=0; // radians, radians a second
    Vec3 start{1,1,1},end{1,1,1};     // colour at birth and at the end of life, 0..1
    Vec3 damaged{1,1,1};bool damageColour=false; // hasStaticColor with hasOverDamage: the colour at damage 1
    float alpha=1,colourVariation=0;  // the alpha curve's peak (0..1); colorVariation, 0..1 either way
    Opacity opacity=Opacity::Constant;
    bool additive=false;              // RealityKit's additive mode (spriteBlend)
    SpriteTexture texture=SpriteTexture::Premultiplied; // how its texture is made ready (0.22.8)
    float intensityAtSpeed=0;         // birthRate is for this speed of its carrier (m/s; 0: any speed)
    ImageGrid grid;
};
inline Vec3 axisTimes(const std::array<float,12>& m,float right,float up,float forward){
    return {m[0]*right+m[3]*up+m[6]*forward,m[1]*right+m[4]*up+m[7]*forward,m[2]*right+m[5]*up+m[8]*forward};
}
inline EmitterNumbers mapEmitter(const EmitterSource& s){
    EmitterNumbers n;
    n.probability=std::clamp(s.startProbability,0.f,1.f);
    n.delay=std::max(spreadOf(s.delay).mean,0.f);
    for(const auto& life:s.bundleLifetimes){const float l=spreadOf(life).mean;if(l>0&&(n.stopAfter<0||l<n.stopAfter))n.stopAfter=l;}
    n.looping=s.looping;
    float life=spreadOf(s.lifetime).mean;
    if(s.looping){life=std::max(life,.01f);n.idle=n.delay;}
    else if(n.stopAfter>0)life=std::min(life,n.stopAfter);
    int count=emissionCount(magnitudeOf(s.intensity),s.intensityCurve,life);
    if(s.looping){
        // Later cycles restart with the next emission one interval away, not at once, and a cycle shorter than
        // the game's 1/30 s update ends before it emits: only the first cycle's particle at its start is left.
        const int perCycle=life<1.f/30?0:std::max(count-1,0);
        if(perCycle==0){n.looping=false;n.idle=0;count=std::min(count,1);}
        else count=perCycle;
    }
    n.emitDuration=std::max(life,1.f/60);
    n.birthRate=count>0?float(count)/n.emitDuration:0;
    if(count==0||n.probability<=0)n.visible=false;
    // Where: the emitter's origin and its mean offset; the offsets' spread as a box along the effect's axes.
    const auto& r=s.relative;
    const Spread pr=spreadOf(s.position[2]),pu=spreadOf(s.position[1]),pf=spreadOf(s.position[0]);
    const Vec3 offset=axisTimes(r,pr.mean,pu.mean,pf.mean);
    for(size_t i=0;i<3;++i){
        n.origin[i]=r[9+i]+offset[i];
        n.box[i]=std::fabs(r[i])*pr.variation+std::fabs(r[3+i])*pu.variation+std::fabs(r[6+i])*pf.variation;
    }
    // Which way: the speed's mean direction in the emitter's axes, turned into the effect's.
    const Emission e=emission(spreadOf(s.speed[2]),spreadOf(s.speed[1]),spreadOf(s.speed[0]));
    Vec3 d=axisTimes(r,e.direction[0],e.direction[1],e.direction[2]);
    const float length=std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
    if(length>1e-6f)for(auto& x:d)x/=length;else d={0,1,0};
    n.direction=d;n.speed=e.speed;n.speedVariation=e.speedVariation;n.spreadingAngle=e.spreadingAngle;
    // The particle.
    const Spread lifeSpan=spreadOf(s.particleLifetime);
    n.lifeSpan=std::max(lifeSpan.mean,.01f);n.lifeSpanVariation=std::min(lifeSpan.variation,n.lifeSpan);
    const Spread size=spreadOf(s.size);const SizeShape shape=sizeShape(s.sizeCurve);
    n.size=2*std::fabs(size.mean)*shape.start; // the game's size is half the sprite's side
    n.sizeVariation=2*size.variation*shape.start;n.sizeEnd=shape.endMultiplier;n.sizePower=shape.power;
    n.accelerationY=-9.819999694824219f*spreadOf(s.gravity).mean*curveMean(s.gravityCurve);
    n.damping=std::max(spreadOf(s.drag).mean*curveMean(s.dragCurve),0.f);
    const float radians=pi/180;
    const Spread rotation=spreadOf(s.rotation),spin=spreadOf(s.rotationSpeed);const float spinCurve=curveMean(s.rotationCurve);
    n.angle=rotation.mean*radians;n.angleVariation=rotation.variation*radians;
    n.angularSpeed=spin.mean*spinCurve*radians;n.angularSpeedVariation=spin.variation*std::fabs(spinCurve)*radians;
    // Colour: by age, plus colorVariation on every channel; hasStaticColor samples the curve by damage instead.
    const auto channel=[](float v){return std::clamp(v,0.f,255.f)/255.f;};
    if(s.staticColor){
        for(size_t i=0;i<3;++i){n.start[i]=n.end[i]=channel(s.color[i][0]);n.damaged[i]=channel(s.color[i][100]);}
        n.damageColour=s.overDamage;
    }else{
        const Spread offsetBy=spreadOf(s.colorOffset);
        for(size_t i=0;i<3;++i){n.start[i]=channel(s.color[i][0]+offsetBy.mean);n.end[i]=channel(s.color[i][100]+offsetBy.mean);}
        n.colourVariation=offsetBy.variation/255;
    }
    const OpacityFit opacity=opacityFit(s.color[3]);
    n.alpha=opacity.peak/255;n.opacity=opacity.shape;
    if(opacity.peak<=8||!(n.size>0))n.visible=false; // ParticleScene::sprites skips alpha 8 or less
    const SpriteBlend blend=spriteBlend(s.additive,s.inverseSourceAlpha,s.destinationAlpha);
    n.additive=blend.additive;n.texture=blend.texture;
    // ParticleScene::interval: the rate scales by the carrier's speed over intensityAtSpeed when it is set.
    n.intensityAtSpeed=s.intensityAtSpeed>=1.1920928955078125e-7f?s.intensityAtSpeed:0.f;
    n.grid=imageGrid(s.frames,spreadOf(s.animationSpeed),curveMean(s.animationCurve),spreadOf(s.frame));
    return n;
}

// ---- Projectiles ----

// fireBarrel (vehicle_weapons.cpp): the weapon's speed along the barrel, plus the firing object's own when
// addRootSpeed, whose upward part makes up for two frames of gravity.
inline Vec3 launchVelocity(Vec3 direction,float speed,Vec3 root,bool addRootSpeed,float gravity=-14.729999542236328f,float fps=30){
    const float length=std::sqrt(direction[0]*direction[0]+direction[1]*direction[1]+direction[2]*direction[2]);
    if(length>1e-6f&&std::isfinite(length))for(auto& x:direction)x/=length;else direction={0,0,1};
    Vec3 v{direction[0]*speed,direction[1]*speed,direction[2]*speed};
    if(addRootSpeed){for(size_t i=0;i<3;++i)v[i]+=root[i];v[1]=std::fma(-(2.f/fps),gravity,v[1]);}
    return v;
}
// Right, up and forward of a direction in the game's left-handed frame (right = up × forward, as
// collisionEffectTransform builds its axes); a straight up or down direction takes world z as its up.
inline std::array<Vec3,3> basisFromForward(Vec3 forward){
    const auto cross=[](Vec3 a,Vec3 b){return Vec3{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
    const auto normal=[](Vec3 v,Vec3 fallback){const float l=std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);
        return !(l>1e-6f)||!std::isfinite(l)?fallback:Vec3{v[0]/l,v[1]/l,v[2]/l};};
    forward=normal(forward,{0,0,1});
    Vec3 up{0,1,0};if(std::fabs(forward[1])>.999f)up={0,0,1};
    const Vec3 right=normal(cross(up,forward),{1,0,0});
    return {right,normal(cross(forward,right),{0,1,0}),forward};
}
// Projectile tracer stretch (originalProjectileTracerScale): 20 × the distance flown, at most speed/tracerScale.
inline float tracerLength(float speed,double age,float tracerScale){
    if(!(tracerScale>0))return 1;
    const float maximum=speed/tracerScale,length=float(20.0*double(speed)*age);
    return std::min(length,maximum);
}

// What a projectile's sweep met: a point, its surface normal and material, and whether it was an object.
// target: what was struck (0.22.8): an object's net id, 0 the ground or water.
struct Contact {Vec3 point{0,0,0},normal{0,1,0};uint32_t material=0;bool object=false,silent=false;float cosine=1;bool soldier=false;uint32_t target=0;};
struct FlightSample {double t;Vec3 position;};
struct Flight {
    enum class End {TimedOut,Hit,Lost};
    End end=End::TimedOut;double t=0;Contact contact;Vec3 last{0,0,0},velocity{0,0,0};
    std::vector<FlightSample> samples; // one per step, the launch first
};
// The engine's projectile loop: each fixed step integrates the body (`step`, returning the new position and
// velocity), then sweeps back along this step for a contact (`hit`, given the new state and the time). It ends
// at a contact, when the lifetime runs out, or when it is lost (a non-finite state, a silent contact, or still
// flying after maxSteps). Lifetime: the TTL message posted at launch; steps completed before it count.
template<class Step,class Hit>
Flight fly(Vec3 position,Vec3 velocity,double start,float lifetime,float dt,Step&& step,Hit&& hit,bool keepSamples,int maxSteps=900){
    Flight f;f.last=position;f.velocity=velocity;
    if(keepSamples)f.samples.push_back({start,position});
    if(!(lifetime>0)||!(dt>0)){f.end=Flight::End::TimedOut;f.t=start;return f;}
    const double wanted=std::floor(double(lifetime)/dt+1e-4);
    const int steps=int(std::min(wanted,double(maxSteps)));
    for(int i=1;i<=steps;++i){
        const std::array<float,6> state=step();
        const double t=start+double(i)*dt;
        const Vec3 p{state[0],state[1],state[2]},v{state[3],state[4],state[5]};
        if(!std::isfinite(p[0])||!std::isfinite(p[1])||!std::isfinite(p[2])){f.end=Flight::End::Lost;f.t=t;return f;}
        if(auto c=hit(state,t)){
            f.t=t;f.contact=*c;f.velocity=v;
            if(c->silent){f.end=Flight::End::Lost;return f;}
            f.end=Flight::End::Hit;f.last=c->point;
            if(keepSamples)f.samples.push_back({t,c->point});
            return f;
        }
        f.last=p;f.velocity=v;
        if(keepSamples)f.samples.push_back({t,p});
    }
    if(wanted>maxSteps){f.end=Flight::End::Lost;f.t=start+double(steps)*dt;return f;}
    f.end=Flight::End::TimedOut;f.t=start+double(lifetime);
    return f;
}
// Where a recorded flight is at t (samples evenly dt apart from t0), and the way it is heading.
struct FlightPoint {Vec3 position{0,0,0},direction{0,0,1};float speed=0;};
inline std::optional<FlightPoint> flightAt(const float* xyz,size_t count,double t0,float dt,double t){
    if(count==0||t<t0)return std::nullopt;
    const double steps=(t-t0)/dt;
    if(steps>double(count-1)+1e-9)return std::nullopt;
    FlightPoint out;
    const size_t a=std::min(size_t(steps),count-1),b=std::min(a+1,count-1);
    const float f=float(steps-double(a));
    for(size_t k=0;k<3;++k)out.position[k]=xyz[a*3+k]+(xyz[b*3+k]-xyz[a*3+k])*f;
    const size_t from=b>a?a:(a>0?a-1:a),to=b>a?b:a; // the step it is on, or the last one at the very end
    Vec3 d{xyz[to*3]-xyz[from*3],xyz[to*3+1]-xyz[from*3+1],xyz[to*3+2]-xyz[from*3+2]};
    const float length=std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
    if(length>1e-6f){for(auto& x:d)x/=length;out.direction=d;out.speed=length/dt;}
    return out;
}

// A segment against a box turned by the quaternion q (x, y, z, w: its own axes into the world's) about centre,
// lo..hi in its own axes: the fraction along the segment where it enters, and that face's outward normal.
struct BoxHit {float fraction=0;Vec3 normal{0,1,0};};
inline Vec3 rotate(const std::array<float,4>& q,Vec3 v){
    const Vec3 u{q[0],q[1],q[2]};const float w=q[3];
    const auto cross=[](Vec3 a,Vec3 b){return Vec3{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
    const Vec3 t=cross(u,v);const Vec3 t2{2*t[0],2*t[1],2*t[2]};const Vec3 c=cross(u,t2);
    return {v[0]+w*t2[0]+c[0],v[1]+w*t2[1]+c[1],v[2]+w*t2[2]+c[2]};
}
inline std::optional<BoxHit> segmentBox(Vec3 from,Vec3 to,Vec3 centre,std::array<float,4> q,Vec3 lo,Vec3 hi){
    const float length=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);
    if(!(length>0))q={0,0,0,1};else for(auto& x:q)x/=length;
    const std::array<float,4> inverse{-q[0],-q[1],-q[2],q[3]};
    const Vec3 a=rotate(inverse,{from[0]-centre[0],from[1]-centre[1],from[2]-centre[2]});
    const Vec3 b=rotate(inverse,{to[0]-centre[0],to[1]-centre[1],to[2]-centre[2]});
    float enter=0,leave=1;int axis=-1;float side=0;
    for(int i=0;i<3;++i){
        const float d=b[size_t(i)]-a[size_t(i)];
        if(std::fabs(d)<1e-9f){if(a[size_t(i)]<lo[size_t(i)]||a[size_t(i)]>hi[size_t(i)])return std::nullopt;continue;}
        float t0=(lo[size_t(i)]-a[size_t(i)])/d,t1=(hi[size_t(i)]-a[size_t(i)])/d;float s=-1;
        if(t0>t1){std::swap(t0,t1);s=1;}
        if(t0>enter){enter=t0;axis=i;side=s;}
        leave=std::min(leave,t1);
        if(enter>leave)return std::nullopt;
    }
    BoxHit hit;hit.fraction=enter;
    Vec3 n{0,0,0};
    if(axis>=0)n[size_t(axis)]=side;
    else{const Vec3 back{a[0]-b[0],a[1]-b[1],a[2]-b[2]};const float l=std::sqrt(back[0]*back[0]+back[1]*back[1]+back[2]*back[2]);
        if(l>0)n={back[0]/l,back[1]/l,back[2]/l};else n={0,1,0};} // it starts inside: face back along it
    hit.normal=rotate(q,n);
    return hit;
}

// ---- Soldiers as targets (0.22.8) ----

// A soldier's body as a capsule: up from his feet to his height, or along his heading when he lies down. Heights
// by the recording's lower-body animation state (`st`, named by its `anim` table), lower case: lying (Lb_Lie...,
// ...ToLie), crouched (Lb_Crouch..., ...ToCrouch, getting up from lying), swimming, dead (not a target), standing.
enum class Posture:int {Standing=0,Crouching=1,Prone=2,Swimming=3,Dead=4};
inline Posture postureOf(const std::string& state){
    const auto has=[&](const char* w){return state.find(w)!=std::string::npos;};
    if(has("die")||has("dead"))return Posture::Dead;
    if(has("swim")||has("floating"))return Posture::Swimming;
    if(has("lieto"))return Posture::Crouching;
    if(has("lie"))return Posture::Prone;
    if(has("crouch"))return Posture::Crouching;
    return Posture::Standing;
}
struct Capsule {Vec3 a{0,0,0},b{0,0,0};float radius=.5f;};
// feet: where his marker stands; forward: his heading (for lying down).
inline Capsule soldierCapsule(Vec3 feet,Posture posture,Vec3 forward={0,0,1}){
    Capsule c;
    const auto up=[&](float y){return Vec3{feet[0],feet[1]+y,feet[2]};};
    switch(posture){
    case Posture::Prone:{
        float fx=forward[0],fz=forward[2];const float l=std::sqrt(fx*fx+fz*fz);
        if(l>1e-4f){fx/=l;fz/=l;}else{fx=0;fz=1;}
        c.radius=.3f;c.a={feet[0]-fx*.6f,feet[1]+.3f,feet[2]-fz*.6f};c.b={feet[0]+fx*.6f,feet[1]+.3f,feet[2]+fz*.6f};
        return c;}
    case Posture::Swimming:c.radius=.4f;c.a=c.b=up(.2f);return c;
    case Posture::Crouching:c.a=up(.5f);c.b=up(.7f);return c;   // 1.2 m tall
    default:c.a=up(.5f);c.b=up(1.3f);return c;                    // 1.8 m tall
    }
}
// Closest points of segments p0..p1 and q0..q1: their parameters (Ericson, Real-Time Collision Detection 5.1.9).
inline std::pair<float,float> closestOnSegments(Vec3 p0,Vec3 p1,Vec3 q0,Vec3 q1){
    const auto dot=[](Vec3 a,Vec3 b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
    const Vec3 d1{p1[0]-p0[0],p1[1]-p0[1],p1[2]-p0[2]},d2{q1[0]-q0[0],q1[1]-q0[1],q1[2]-q0[2]},r{p0[0]-q0[0],p0[1]-q0[1],p0[2]-q0[2]};
    const float a=dot(d1,d1),e=dot(d2,d2),f=dot(d2,r);
    float s=0,t=0;
    if(a<=1e-12f&&e<=1e-12f)return {0,0};
    if(a<=1e-12f){t=std::clamp(f/e,0.f,1.f);return {0,t};}
    const float c=dot(d1,r);
    if(e<=1e-12f){s=std::clamp(-c/a,0.f,1.f);return {s,0};}
    const float b=dot(d1,d2),denominator=a*e-b*b;
    s=denominator>1e-12f?std::clamp((b*f-c*e)/denominator,0.f,1.f):0.f;
    t=(b*s+f)/e;
    if(t<0){t=0;s=std::clamp(-c/a,0.f,1.f);}
    else if(t>1){t=1;s=std::clamp((b-c)/a,0.f,1.f);}
    return {s,t};
}
inline float pointSegmentDistance(Vec3 p,Vec3 a,Vec3 b,Vec3* closest=nullptr){
    const Vec3 ab{b[0]-a[0],b[1]-a[1],b[2]-a[2]};
    const float l2=ab[0]*ab[0]+ab[1]*ab[1]+ab[2]*ab[2];
    float t=l2>1e-12f?((p[0]-a[0])*ab[0]+(p[1]-a[1])*ab[1]+(p[2]-a[2])*ab[2])/l2:0.f;
    t=std::clamp(t,0.f,1.f);
    const Vec3 c{a[0]+ab[0]*t,a[1]+ab[1]*t,a[2]+ab[2]*t};
    if(closest)*closest=c;
    return std::sqrt((p[0]-c[0])*(p[0]-c[0])+(p[1]-c[1])*(p[1]-c[1])+(p[2]-c[2])*(p[2]-c[2]));
}
// A segment against a capsule: where along it it enters, the surface's normal there, and the point struck.
struct CapsuleHit {float fraction=0;Vec3 normal{0,1,0},point{0,0,0};};
inline std::optional<CapsuleHit> segmentCapsule(Vec3 from,Vec3 to,const Capsule& c){
    const auto at=[&](float u){return Vec3{from[0]+(to[0]-from[0])*u,from[1]+(to[1]-from[1])*u,from[2]+(to[2]-from[2])*u};};
    CapsuleHit hit;
    if(pointSegmentDistance(from,c.a,c.b)<=c.radius){ // it starts inside: at once, facing back along it
        Vec3 back{from[0]-to[0],from[1]-to[1],from[2]-to[2]};const float l=std::sqrt(back[0]*back[0]+back[1]*back[1]+back[2]*back[2]);
        hit.normal=l>1e-6f?Vec3{back[0]/l,back[1]/l,back[2]/l}:Vec3{0,1,0};hit.point=from;return hit;
    }
    const float nearest=closestOnSegments(from,to,c.a,c.b).first;
    if(pointSegmentDistance(at(nearest),c.a,c.b)>c.radius)return std::nullopt;
    float lo=0,hi=nearest; // the distance to the axis falls along the way to the nearest point: halve to the surface
    for(int i=0;i<24;++i){const float mid=(lo+hi)/2;if(pointSegmentDistance(at(mid),c.a,c.b)>c.radius)lo=mid;else hi=mid;}
    hit.fraction=hi;hit.point=at(hi);
    Vec3 axis;pointSegmentDistance(hit.point,c.a,c.b,&axis);
    Vec3 n{hit.point[0]-axis[0],hit.point[1]-axis[1],hit.point[2]-axis[2]};const float l=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
    hit.normal=l>1e-6f?Vec3{n[0]/l,n[1]/l,n[2]/l}:Vec3{0,1,0};
    return hit;
}
// The material struck (materialmanagerdefine.con's infantry targets: 40 the head, 41 the body, 42 the legs), by
// how high above his feet it is; lying down or swimming, the body.
inline uint32_t soldierMaterial(Posture posture,float height){
    if(posture==Posture::Prone||posture==Posture::Swimming)return 41;
    const float tall=posture==Posture::Crouching?1.2f:1.8f;
    const float f=height/tall;
    return f>=.82f?40u:f>=.45f?41u:42u;
}

// ---- A full body's bounce (0.22.8) ----

// A projectile with a body of its own (a grenade: setHasPointPhysics 0, dieAfterColl 0) bounces as the engine's
// response does for a root with one contact: VehicleResponse::bodyImpulse takes the normal speed off times
// (1 + elasticity) / 2, then friction (vehicleContactLimits' sticking and sliding limits, sticking remembered)
// and resistance work on the slip, the contact's velocity with one gravity step less its normal part. The two
// materials are averaged (contactMaterialAverage). Here for a point: no turning.
struct SurfaceMaterial {float friction=1,elasticity=0,resistance=.01f;};
inline Vec3 bounceVelocity(Vec3 v,Vec3 normal,SurfaceMaterial a,SurfaceMaterial b,float fps,float gravity,bool& sticking){
    const auto dot=[](Vec3 x,Vec3 y){return x[0]*y[0]+x[1]*y[1]+x[2]*y[2];};
    const float l=std::sqrt(dot(normal,normal));
    if(!(l>1e-6f)||!(fps>0))return v;
    const Vec3 n{normal[0]/l,normal[1]/l,normal[2]/l};
    const SurfaceMaterial m{(a.friction+b.friction)*.5f,(a.elasticity+b.elasticity)*.5f,(a.resistance+b.resistance)*.5f};
    Vec3 out=v;
    const float into=dot(v,n);
    if(into<0)for(size_t k=0;k<3;++k)out[k]-=n[k]*into*(1+m.elasticity)*.5f;
    Vec3 slip=v;slip[1]+=gravity/fps;
    const float along=dot(slip,n);
    for(size_t k=0;k<3;++k)slip[k]-=n[k]*along;
    if(m.resistance>0)for(size_t k=0;k<3;++k)out[k]-=slip[k]*m.resistance/fps;
    const float stick=std::fabs(2.25f*m.friction*9.819999694824219f/fps*n[1]),slide=std::fabs(1.5f*m.friction*9.819999694824219f/fps*n[1]);
    Vec3 correction{-slip[0],-slip[1],-slip[2]};
    const auto limit=[&](float most){
        const float s=dot(correction,correction);
        if(s>most*most&&s>1.0000001111620804e-6f){const float k=most/std::sqrt(s);for(auto& x:correction)x*=k;return true;}
        return false;};
    if(sticking){if(limit(stick)){sticking=false;limit(slide);}}
    else if(!limit(slide))sticking=true;
    for(size_t k=0;k<3;++k)out[k]+=correction[k];
    return out;
}
// Its speed along the surface (the normal's part taken off): a body that presses on the ground with a low
// elasticity keeps some speed into it, so it is at rest when this, not its whole speed, is nothing.
inline float slideSpeed(Vec3 v,Vec3 normal){
    const float l2=normal[0]*normal[0]+normal[1]*normal[1]+normal[2]*normal[2];
    const float along=l2>1e-12f?(v[0]*normal[0]+v[1]*normal[1]+v[2]*normal[2])/l2:0.f;
    const Vec3 t{v[0]-normal[0]*along,v[1]-normal[1]*along,v[2]-normal[2]*along};
    return std::sqrt(t[0]*t[0]+t[1]*t[1]+t[2]*t[2]);
}
// The engine's projectile loop for a body that bounces: as fly(), but a contact that respond(contact, state, t)
// keeps going from (it moves the body off the surface and gives it its new velocity) is a bounce; one it does not is
// where the flight ends. It also ends when the body comes to rest (rest(contact, state) says so after a bounce), and
// when its steps run out while it is still touching something (a body that never quite settles: a low elasticity
// leaves it pressing on the ground): it lies there until its lifetime runs out. bounces: how many it made; the
// contact kept is the last one.
template<class Step,class Hit,class Respond,class Rest>
Flight flyBouncing(Vec3 position,Vec3 velocity,double start,float lifetime,float dt,Step&& step,Hit&& hit,Respond&& respond,Rest&& rest,
                   bool keepSamples,int& bounces,int maxSteps=900){
    Flight f;f.last=position;f.velocity=velocity;bounces=0;
    if(keepSamples)f.samples.push_back({start,position});
    if(!(lifetime>0)||!(dt>0)){f.end=Flight::End::TimedOut;f.t=start;return f;}
    const double wanted=std::floor(double(lifetime)/dt+1e-4);
    const int steps=int(std::min(wanted,double(maxSteps)));
    int touching=-1000; // the last step it bounced on
    for(int i=1;i<=steps;++i){
        std::array<float,6> state=step();
        const double t=start+double(i)*dt;
        if(!std::isfinite(state[0])||!std::isfinite(state[1])||!std::isfinite(state[2])){f.end=Flight::End::Lost;f.t=t;return f;}
        if(auto c=hit(state,t)){
            f.t=t;f.contact=*c;
            if(c->silent){f.end=Flight::End::Lost;return f;}
            if(!respond(*c,state,t)){
                f.end=Flight::End::Hit;f.last=c->point;f.velocity={state[3],state[4],state[5]};
                if(keepSamples)f.samples.push_back({t,c->point});
                return f;
            }
            ++bounces;touching=i;
            f.last={state[0],state[1],state[2]};f.velocity={state[3],state[4],state[5]};
            if(keepSamples)f.samples.push_back({t,f.last});
            if(rest(*c,state)){f.end=Flight::End::TimedOut;f.t=start+double(lifetime);return f;}
            continue;
        }
        f.last={state[0],state[1],state[2]};f.velocity={state[3],state[4],state[5]};
        if(keepSamples)f.samples.push_back({t,f.last});
    }
    // out of steps: touching something in its last few (it bounces every other step as it presses down), it lies
    // there; in the air, it is lost
    if(wanted>maxSteps&&steps-touching>3){f.end=Flight::End::Lost;f.t=start+double(steps)*dt;return f;}
    f.end=Flight::End::TimedOut;f.t=start+double(lifetime);
    return f;
}

// ---- Projectile paths a recording keeps (0.22.8) ----

// A player's file (bf42plus) sends a networked projectile (grenades, rifle grenades, mines, charges) as an
// object: `o` names it (its template), `s` places it on change, `d` ends it. The server recorder writes every
// projectile's flight: `pn` names it [[id, "template"]], `pj` places it each sample [[id, x, y, z]], `pd` ends it
// [id] (its own ids, not the objects'). Read from the recording's lines; `wanted` picks the templates (lower case).
// A place within stillMetres of the last one kept is not kept: a path keeps its movements, not a body's rest
// (a mine's pj for minutes, a grenade's jitter on the ground), so its last place is where it last moved.
struct RecordedPoint {double t=0;Vec3 p{0,0,0};};
struct RecordedFlight {
    std::string tmpl;            // lower case
    double end=-1;               // when it ended (-1: the recording never says)
    std::vector<RecordedPoint> path;
    bool server=false,claimed=false;
};
class RecordedFlights {
    std::function<bool(const std::string&)> wanted_;
    std::unordered_map<uint32_t,size_t> objects_,flights_; // open ones: id → index
    std::map<std::string,std::vector<size_t>> byTemplate_; // by start, after finish()
    static constexpr float stillMetres=.15f;
    static std::string keyOf(std::string_view line){
        const auto at=line.find("\"k\":\"");
        if(at==std::string_view::npos)return {};
        const auto end=line.find('"',at+5);
        return end==std::string_view::npos?std::string():std::string(line.substr(at+5,end-at-5));
    }
    static std::string lower(std::string s){for(char& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;}
    static bool idOf(const JsonValue& v,uint32_t& id){
        if(!v.isNumber()||!(v.number>=0&&v.number<4294967296.0))return false;
        id=uint32_t(v.number);return true;
    }
    // A number at text[i] (strtod's syntax), i moved past it; false when there is none.
    static bool number(std::string_view text,size_t& i,double& out){
        while(i<text.size()&&(text[i]==' '||text[i]==','))++i;
        if(i>=text.size())return false;
        const char c=text[i];
        if(!(c=='-'||c=='+'||c=='.'||(c>='0'&&c<='9')))return false;
        char buffer[40];size_t n=0;
        while(i<text.size()&&n<sizeof(buffer)-1){
            const char d=text[i];
            if(!((d>='0'&&d<='9')||d=='-'||d=='+'||d=='.'||d=='e'||d=='E'))break;
            buffer[n++]=d;++i;
        }
        buffer[n]=0;char* end=nullptr;out=std::strtod(buffer,&end);
        return end!=buffer&&std::isfinite(out);
    }
    static bool idAt(std::string_view text,size_t& i,uint32_t& id){
        double v;if(!number(text,i,v)||!(v>=0&&v<4294967296.0))return false;
        id=uint32_t(v);return true;
    }
    // The record's time ("t") without reading the rest of it.
    static double timeOf(std::string_view text){
        const auto at=text.find("\"t\":");
        if(at==std::string_view::npos)return 0;
        size_t i=at+4;double t=0;
        return number(text,i,t)?t:0;
    }
    void close(std::unordered_map<uint32_t,size_t>& open,uint32_t id,double t){
        auto found=open.find(id);if(found==open.end())return;
        flights[found->second].end=t;open.erase(found);
    }
    void place(size_t index,double t,Vec3 p){
        auto& path=flights[index].path;
        if(!path.empty()){
            const Vec3 q=path.back().p;
            const float d2=(p[0]-q[0])*(p[0]-q[0])+(p[1]-q[1])*(p[1]-q[1])+(p[2]-q[2])*(p[2]-q[2]);
            if(d2<stillMetres*stillMetres)return; // at rest: it is where it last moved to
            if(t<=path.back().t){path.back().p=p;return;}
        }
        path.push_back({t,p});
    }
    // One pass over a line's "o": [[id, ...], ...] (s, pj) or [id, ...] (pd): each entry whose id is open, the
    // first three numbers after it placed. No full parse: a big server file has a pj line every sample.
    void entries(std::string_view text,double t,std::unordered_map<uint32_t,size_t>& open,bool ends){
        if(open.empty())return;
        const auto at=text.find("\"o\":[");
        if(at==std::string_view::npos)return;
        size_t i=at+5;
        while(i<text.size()){
            while(i<text.size()&&(text[i]==' '||text[i]==','))++i;
            if(i>=text.size()||text[i]==']')return;
            uint32_t id=0;
            if(ends){if(!idAt(text,i,id))return;close(open,id,t);continue;}
            if(text[i]!='[')return;
            ++i;
            if(!idAt(text,i,id))return;
            if(auto found=open.find(id);found!=open.end()){
                Vec3 p;bool ok=true;
                for(size_t k=0;k<3&&ok;++k){double v;ok=number(text,i,v);p[k]=float(v);}
                if(ok)place(found->second,t,p);
            }
            const auto after=text.find(']',i);
            if(after==std::string_view::npos)return;
            i=after+1;
        }
    }
    bool cut_=false;
public:
    std::vector<RecordedFlight> flights;
    explicit RecordedFlights(std::function<bool(const std::string&)> wanted):wanted_(std::move(wanted)){}
    void line(std::string_view text){
        const auto k=keyOf(text);
        if(k=="s"){entries(text,timeOf(text),objects_,false);return;}  // most lines: nothing of ours is in them
        if(k=="pj"){entries(text,timeOf(text),flights_,false);return;}
        if(k=="pd"){entries(text,timeOf(text),flights_,true);return;}
        if(k=="d"){
            if(objects_.empty())return;
            JsonValue r;uint32_t id;
            if(parseJson(text,r)&&r.type==JsonValue::Type::Object)if(const auto* v=r.get("id");v&&idOf(*v,id))close(objects_,id,r.num("t"));
            return;
        }
        if(k!="o"&&k!="pn")return;
        JsonValue r;
        if(!parseJson(text,r)||r.type!=JsonValue::Type::Object)return;
        const double t=r.num("t");
        if(k=="o"){
            uint32_t id;const auto* v=r.get("id");if(!v||!idOf(*v,id))return;
            close(objects_,id,t); // a reused id starts a new life
            const auto name=lower(r.str("tmpl"));
            if(name.empty()||!wanted_(name))return;
            RecordedFlight f;f.tmpl=name;flights.push_back(std::move(f));objects_[id]=flights.size()-1;
            return;
        }
        const auto* list=r.get("o");
        if(!list||list->type!=JsonValue::Type::Array)return;
        for(const auto& entry:list->items){ // pn
            uint32_t id;
            if(entry.type!=JsonValue::Type::Array||entry.items.size()<2||!idOf(entry.items[0],id)||entry.items[1].type!=JsonValue::Type::String)continue;
            close(flights_,id,t);
            const auto name=lower(entry.items[1].text);
            if(name.empty()||!wanted_(name))continue;
            RecordedFlight f;f.tmpl=name;f.server=true;flights.push_back(std::move(f));flights_[id]=flights.size()-1;
        }
    }
    // Reading stopped part-way (the load's time ran out): what was still in the air is left out, and nothing
    // after `t` is known.
    void cut(){
        for(const auto* open:{&objects_,&flights_})for(const auto& entry:*open)flights[entry.second].path.clear();
        cut_=true;
    }
    bool wasCut() const {return cut_;}
    // Once every line is read: the flights by template, in the order they started (none without a place).
    void finish(){
        objects_.clear();flights_.clear();byTemplate_.clear();
        for(size_t i=0;i<flights.size();++i)if(!flights[i].path.empty())byTemplate_[flights[i].tmpl].push_back(i);
        for(auto& entry:byTemplate_)std::stable_sort(entry.second.begin(),entry.second.end(),
            [&](size_t a,size_t b){return flights[a].path.front().t<flights[b].path.front().t;});
    }
    // The flight a shot made: the projectile template's, unclaimed, first seen from just before the shot to
    // `window` after it, nearest the muzzle and no further than it could have gone (speed, m/s; the first place a
    // server writes is after its first step). Claims it.
    RecordedFlight* match(const std::string& tmpl,double t,Vec3 muzzle,float speed,double window=.25){
        auto list=byTemplate_.find(lower(tmpl));
        if(list==byTemplate_.end())return nullptr;
        const auto& order=list->second;
        auto it=std::lower_bound(order.begin(),order.end(),t-.05,[&](size_t i,double v){return flights[i].path.front().t<v;});
        RecordedFlight* best=nullptr;float nearest=INFINITY;
        for(;it!=order.end()&&flights[*it].path.front().t<=t+window;++it){
            auto& f=flights[*it];if(f.claimed)continue;
            const Vec3 p=f.path.front().p;
            const float d=std::sqrt((p[0]-muzzle[0])*(p[0]-muzzle[0])+(p[1]-muzzle[1])*(p[1]-muzzle[1])+(p[2]-muzzle[2])*(p[2]-muzzle[2]));
            const float reach=5+std::fabs(speed)*(float(std::fabs(f.path.front().t-t))+.05f)*1.5f;
            if(d<=reach&&d<nearest){nearest=d;best=&f;}
        }
        if(best)best->claimed=true;
        return best;
    }
};
// How a recorded path ends. end: when (its last place's time when the recording never ends it); early: before
// its fuse (it struck something, or something set it off); moving: it was still moving at its end, so it is
// flown on from its last place to find what it struck. A player's file writes a pose only on change and a path
// keeps only movements: more than `still` seconds between its last place and its end means it lay there (a
// mine, a charge) and is not flown on. velocity: from its last two places (known: there were two).
struct RecordedEnding {double end=0;bool early=false,moving=false,known=false;Vec3 velocity{0,0,0};};
inline RecordedEnding recordedEnding(const RecordedFlight& f,double fuse,double still=.25){
    RecordedEnding e;
    if(f.path.empty())return e;
    const auto& last=f.path.back();
    e.end=f.end>=0?f.end:last.t;
    e.early=f.end>=0&&f.end<fuse-.1;
    if(f.path.size()>=2){
        const auto& before=f.path[f.path.size()-2];
        const double span=last.t-before.t;
        if(span>1e-4){e.known=true;for(size_t k=0;k<3;++k)e.velocity[k]=float((last.p[k]-before.p[k])/span);}
    }
    const float speed=std::sqrt(e.velocity[0]*e.velocity[0]+e.velocity[1]*e.velocity[1]+e.velocity[2]*e.velocity[2]);
    e.moving=e.end-last.t<=still&&(!e.known||speed>2);
    return e;
}
// How long a recorded flight is flown on from `start` (the last place on the even steps) to find what it struck:
// to a little after its end, never more than `still` past its last place.
inline float flyOnSeconds(const RecordedEnding& e,double start,float dt,double still=.25){
    if(!e.early||!e.moving)return 0;
    return float(std::clamp(e.end-start,0.0,still+double(dt)))+2*dt;
}
// A recorded path at even steps of dt from its first point to `until` (at most its last), straight between points.
inline std::vector<Vec3> resampled(const std::vector<RecordedPoint>& path,float dt,double until){
    std::vector<Vec3> out;
    if(path.empty()||!(dt>0))return out;
    const double t0=path.front().t,t1=std::min(until,path.back().t);
    const size_t count=t1>t0?size_t(std::floor((t1-t0)/dt+1e-6))+1:1;
    out.reserve(count);size_t j=0;
    for(size_t i=0;i<count;++i){
        const double t=t0+double(i)*dt;
        while(j+1<path.size()&&path[j+1].t<=t)++j;
        if(j+1>=path.size()){out.push_back(path.back().p);continue;}
        const double span=path[j+1].t-path[j].t;
        const float f=span>0?float((t-path[j].t)/span):0.f;
        Vec3 p;for(size_t k=0;k<3;++k)p[k]=path[j].p[k]+(path[j+1].p[k]-path[j].p[k])*std::clamp(f,0.f,1.f);
        out.push_back(p);
    }
    return out;
}

// ---- The material manager's effect matrix (bf1942/game/materialmanagersettings.con) ----

inline std::string lowerName(std::string s){for(char& c:s){if(c=='\\')c='/';if(c>='A'&&c<='Z')c=char(c-'A'+'a');}return s;}
// The game's console lines, as gameplay_audio.cpp reads effect scripts: lower-case command, its arguments
// trimmed and unquoted, rem lines and beginRem..endRem blocks skipped.
template<class F> void conCommands(const std::string& text,F&& f){
    std::istringstream lines(text);std::string line;bool block=false;
    while(std::getline(lines,line)){
        std::istringstream in(line);std::string key,args;in>>key;key=lowerName(key);
        if(key=="beginrem"){block=true;continue;}
        if(key=="endrem"){block=false;continue;}
        if(block||key.empty()||key=="rem")continue;
        std::getline(in,args);
        const auto first=args.find_first_not_of(" \t\r");
        if(first==std::string::npos)args.clear();else args=args.substr(first,args.find_last_not_of(" \t\r")-first+1);
        if(key!="objecttemplate.setposition"&&key!="objecttemplate.setrotation"&&args.size()>1&&args.front()=='"'&&args.back()=='"')
            args=args.substr(1,args.size()-2);
        f(key,args);
    }
}
// "a/b/../c.con" → "a/c.con"; "." parts dropped.
inline std::string normalPath(const std::string& path){
    std::vector<std::string> parts;std::string part;std::istringstream in(path);
    while(std::getline(in,part,'/')){
        if(part.empty()||part==".")continue;
        if(part==".."){if(!parts.empty())parts.pop_back();continue;}
        parts.push_back(part);
    }
    std::string out;for(const auto& p:parts){if(!out.empty())out+='/';out+=p;}
    return out;
}
struct MaterialMatrix {
    std::map<uint32_t,std::pair<uint32_t,uint32_t>> groups; // material → its attack and defence groups
    std::map<std::pair<uint32_t,uint32_t>,std::map<float,std::string>> cells; // (attack, defence) → angle → effect
    // VehicleEffectSounds::collisionTemplate: unknown materials fall back to material 0; the first angle key at
    // or above the contact's (clamped 0..1), else the largest. Empty: no effect.
    std::string effect(uint32_t attacker,uint32_t defender,float angle) const {
        auto a=groups.find(attacker),d=groups.find(defender);
        if(a==groups.end())a=groups.find(0);
        if(d==groups.end())d=groups.find(0);
        if(a==groups.end()||d==groups.end())return {};
        const auto cell=cells.find({a->second.first,d->second.second});
        if(cell==cells.end()||cell->second.empty())return {};
        auto chosen=cell->second.lower_bound(std::clamp(angle,0.f,1.f));
        if(chosen==cell->second.end())chosen=std::prev(cell->second.end());
        return chosen->second;
    }
    // Every effect an attacking material can make (collisionTemplateNames).
    std::vector<std::string> names(uint32_t attacker) const {
        auto a=groups.find(attacker);if(a==groups.end())a=groups.find(0);
        if(a==groups.end())return {};
        std::set<std::string> out;
        for(const auto& [cell,angles]:cells)if(cell.first==a->second.first)for(const auto& entry:angles)out.insert(entry.second);
        return {out.begin(),out.end()};
    }
    // VehicleEffectSounds::load's readMatrix: `run` includes (relative to the including file, ".con" added),
    // attGroup/defGroup select the cell, setEffectTemplate adds an effect at an angle (default 1) unless the
    // cell already has that angle; effects that are not templates (`known`) are skipped. text(path): the file,
    // or nothing when it is not there.
    void read(const std::function<std::optional<std::string>(const std::string&)>& text,const std::function<bool(const std::string&)>& known,
              const std::string& entry="bf1942/game/materialmanagersettings.con"){
        std::optional<uint32_t> attack,defence;std::set<std::string> active;
        std::function<void(std::string)> readFile=[&](std::string file){
            file=lowerName(file);
            const auto slash=file.find_last_of('/');
            if(file.find('.',slash==std::string::npos?0:slash)==std::string::npos)file+=".con";
            file=normalPath(file);
            if(active.size()>=32||!active.insert(file).second)return; // the game stops a recursive include
            if(const auto body=text(file)){
                const auto folder=file.find_last_of('/')==std::string::npos?std::string():file.substr(0,file.find_last_of('/')+1);
                conCommands(*body,[&](const std::string& key,const std::string& args){
                    std::istringstream in(args);std::string value,second;in>>value>>second;
                    if(key=="run")readFile(folder+value);
                    else if(key=="materialmanager.attgroup")attack=uint32_t(std::strtoul(value.c_str(),nullptr,10));
                    else if(key=="materialmanager.defgroup")defence=uint32_t(std::strtoul(value.c_str(),nullptr,10));
                    else if(key=="materialmanager.seteffecttemplate"&&attack&&defence){
                        const auto name=lowerName(value);
                        if(known(name))cells[{*attack,*defence}].try_emplace(second.empty()?1.f:float(std::strtod(second.c_str(),nullptr)),name);
                    }
                });
            }
            active.erase(file);
        };
        readFile(entry);
    }
};
}
