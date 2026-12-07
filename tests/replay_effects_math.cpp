// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's game effects (0.22.7): emitter parameters mapped for RealityKit, projectile flights,
// object boxes and the material manager's effect matrix (src/replay_effects_math.hpp).
#include "replay_effects_math.hpp"
#include <cstdio>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-4){return std::fabs(a-b)<e;}

using namespace bf::replay::fx;

static Curve ramp(float from,float to){Curve c;for(size_t i=0;i<=100;++i)c[i]=from+(to-from)*float(i)/100;return c;}

int main(){
    { // distributions
        const auto none=spreadOf({Distribution::None,3,9,false});
        check(near(none.mean,3)&&near(none.variation,0),"none keeps first");
        const auto uniform=spreadOf({Distribution::Uniform,2,6,false});
        check(near(uniform.mean,4)&&near(uniform.variation,2),"uniform: centre and half range");
        const auto normal=spreadOf({Distribution::Normal,5,1.5f,false});
        check(near(normal.mean,5)&&near(normal.variation,1.5),"normal: mean and deviation");
        const auto exponential=spreadOf({Distribution::Exponential,2,0,false});
        check(near(exponential.mean,2)&&near(exponential.variation,2),"exponential: mean either way");
        const auto either=spreadOf({Distribution::Uniform,30,60,true});
        check(near(either.mean,0)&&near(either.variation,60),"signed: centred on zero, up to the largest");
        check(near(magnitudeOf({Distribution::None,-4,0,true}),4),"magnitude ignores the sign");
    }
    { // curves
        const auto c=ramp(0,100);
        check(near(curveAt(c,.255f),25.5,1e-3)&&near(curveAt(c,2),100),"curve sampled between keys, clamped");
        check(near(curveMean(c),50,1e-3)&&near(curvePeak(c),100),"curve mean and peak");
    }
    { // sizes
        const auto steady=sizeShape(flat(1));
        check(near(steady.start,1)&&near(steady.endMultiplier,1)&&near(steady.power,1),"a flat size curve");
        const auto grow=sizeShape(ramp(1,3));
        check(near(grow.start,1)&&near(grow.endMultiplier,3)&&near(grow.power,1,1e-3),"growing linearly 1 to 3");
        const auto fromNothing=sizeShape(ramp(0,1));
        check(near(fromNothing.start,.1)&&near(fromNothing.endMultiplier,10,1e-3)&&fromNothing.power>1,"from nothing: a tenth of the peak");
        Curve bump;for(size_t i=0;i<=100;++i)bump[i]=float(i<=50?i:100-i)/50;
        const auto swell=sizeShape(bump);
        check(near(swell.start,.5,1e-3)&&near(swell.endMultiplier,1),"swelling and shrinking: its mean size");
        check(near(sizeShape(flat(0)).start,0),"no size");
    }
    { // opacity
        const auto steady=opacityFit(flat(200));
        check(steady.shape==Opacity::Constant&&near(steady.peak,200),"constant alpha");
        const auto out=opacityFit(ramp(255,0));
        check(out.shape==Opacity::LinearFadeOut&&near(out.peak,255),"linear fade out");
        check(opacityFit(ramp(0,128)).shape==Opacity::LinearFadeIn,"linear fade in");
        Curve triangle;for(size_t i=0;i<=100;++i)triangle[i]=255.f*float(i<=50?i:100-i)/50;
        check(opacityFit(triangle).shape==Opacity::GradualFadeInOut,"triangle: gradual in and out");
        Curve hold=flat(255);for(size_t i=0;i<5;++i){hold[i]=255.f*float(i)/5;hold[100-i]=255.f*float(i)/5;}
        check(opacityFit(hold).shape==Opacity::QuickFadeInOut,"held: quick in and out");
        Curve late=flat(255);for(size_t i=60;i<=100;++i)late[i]=255.f*float(100-i)/40;
        check(opacityFit(late).shape==Opacity::EaseFadeOut,"held then faded: ease out");
    }
    { // emission direction
        const auto forward=emission({0,0},{0,0},{10,0});
        check(near(forward.direction[2],1)&&near(forward.speed,10)&&near(forward.spreadingAngle,0),"straight ahead");
        const auto cone=emission({0,5},{0,0},{10,0});
        check(near(cone.spreadingAngle,std::atan2(5.f,10.f))&&near(cone.speedVariation,0),"sideways variation: a cone");
        const auto along=emission({0,0},{4,2},{0,0});
        check(near(along.direction[1],1)&&near(along.speed,4)&&near(along.speedVariation,2)&&near(along.spreadingAngle,0),"variation along: speed varies");
        const auto burst=emission({0,6},{0,6},{0,6});
        check(near(burst.spreadingAngle,pi)&&burst.speed>0,"centred on zero: every way");
        check(near(emission({0,0},{0,0},{0,0}).spreadingAngle,0),"no speed at all");
    }
    { // emission schedule
        check(emissionCount(10,flat(1),1)==10,"ten a second for a second");
        check(emissionCount(0,flat(1),1)==1,"no rate: the first particle only");
        check(emissionCount(10,flat(1),0)==0,"no life: nothing");
        check(emissionCount(1e9f,flat(1),1,500)==500,"capped");
        check(emissionCount(-10,flat(1),.5f)==5,"a negative intensity emits by its size");
    }
    { // animation grid (originalParticleUV)
        check(imageGrid(16,{4,0},1,{0,0}).side==4,"16 frames: 4 x 4");
        check(imageGrid(6,{1,0},1,{0,0}).side==2,"6 frames: the engine's 2 x 2");
        check(imageGrid(5,{1,0},1,{0,0}).side==3,"5 frames: 3 x 3");
        check(imageGrid(1,{1,0},1,{0,0}).side==0&&imageGrid(0,{1,0},1,{0,0}).side==0,"one picture: no sequence");
        const auto g=imageGrid(16,{8,2},.5f,{.5f,0});
        check(near(g.frameRate,8*.5f*4/16.f)&&near(g.frameRateVariation,2*.5f*4/16.f),"cells a second");
        check(g.initialFrame==2,"first cell: floor(frame x side)");
        check(imageGrid(4,{1,0},1,{1,0}).initialFrame==2,"the default frame of 1 starts on the second row");
    }
    { // a whole emitter
        EmitterSource s;
        // turned to face +x: right is -z, up y, forward +x; at (1, 2, 3) in the effect
        s.relative={0,0,-1, 0,1,0, 1,0,0, 1,2,3};
        s.lifetime={Distribution::None,.5f,0,false};
        s.intensity={Distribution::None,20,0,false};
        s.speed[0]={Distribution::Uniform,8,12,false}; // forward 10 ± 2
        s.position[1]={Distribution::Uniform,-1,1,false}; // up 0 ± 1
        s.particleLifetime={Distribution::None,2,0,false};
        s.size={Distribution::None,.5f,0,false};s.sizeCurve=ramp(1,4);
        s.gravity={Distribution::None,.5f,0,false};
        s.drag={Distribution::None,1.5f,0,false};
        s.rotationSpeed={Distribution::Uniform,90,90,true};
        s.color={flat(255),flat(128),flat(0),ramp(255,0)};
        s.colorOffset={Distribution::Uniform,-20,20,false};
        s.additive=true;s.frames=16;
        s.bundleLifetimes={{Distribution::None,3,0,false},{Distribution::None,.25f,0,false}};
        const auto n=mapEmitter(s);
        check(n.visible,"visible");
        check(near(n.origin[0],1)&&near(n.origin[1],2)&&near(n.origin[2],3),"origin from its placement");
        check(near(n.direction[0],1)&&near(n.direction[2],0),"forward turned with its placement");
        check(near(n.speed,10)&&near(n.speedVariation,2),"speed along");
        check(near(n.box[1],1)&&near(n.box[0],0),"birth box along the effect's axes");
        check(near(n.stopAfter,.25f),"the shortest bundle life caps it");
        check(near(n.emitDuration,.25f)&&near(n.birthRate,5/.25f),"one cycle: five particles in a quarter second");
        check(near(n.size,1)&&near(n.sizeEnd,4),"full width: twice the game's size");
        check(near(n.accelerationY,-9.82f*.5f,1e-3)&&near(n.damping,1.5f),"gravity and drag");
        check(near(n.angularSpeed,0)&&near(n.angularSpeedVariation,90*pi/180,1e-4),"spin either way");
        check(near(n.start[0],1)&&near(n.start[1],128/255.f)&&near(n.colourVariation,20/255.f),"colour and its variation");
        check(near(n.alpha,1)&&n.opacity==Opacity::LinearFadeOut&&n.additive,"alpha, fade and blend");
        check(n.grid.side==4,"animated");
        s.color[3]=flat(8);
        check(!mapEmitter(s).visible,"alpha 8 or less is never drawn");
        s.color[3]=flat(255);s.lifetime={Distribution::None,0,0,false};s.bundleLifetimes.clear();
        check(!mapEmitter(s).visible,"no life, no particles");
        s.looping=true;s.delay={Distribution::None,.3f,0,false};
        const auto blink=mapEmitter(s);
        check(blink.visible&&!blink.looping&&near(blink.birthRate*blink.emitDuration,1,1e-3),"a loop too short to emit again: its first particle only");
        s.lifetime={Distribution::None,.5f,0,false};
        const auto loop=mapEmitter(s);
        check(loop.visible&&loop.looping&&near(loop.idle,.3f)&&near(loop.delay,.3f),"looping idles by its delay");
        check(near(loop.emitDuration,.5f)&&near(loop.birthRate,9/.5f,1e-3),"a cycle's emissions after its first");
        s.staticColor=true;s.overDamage=true;s.color[0]=ramp(0,255);
        const auto damaged=mapEmitter(s);
        check(damaged.damageColour&&near(damaged.start[0],0)&&near(damaged.damaged[0],1),"hasStaticColor: by damage");
    }
    { // launch
        const auto plain=launchVelocity({0,0,2},100,{5,5,5},false);
        check(near(plain[2],100)&&near(plain[0],0)&&near(plain[1],0),"barrel speed only");
        const auto moving=launchVelocity({1,0,0},100,{0,0,10},true);
        check(near(moving[0],100)&&near(moving[2],10)&&near(moving[1],2.f/30*14.73f,1e-4),"plus the vehicle, and two frames of gravity up");
    }
    { // axes
        const auto ahead=basisFromForward({0,0,5});
        check(near(ahead[0][0],1)&&near(ahead[1][1],1)&&near(ahead[2][2],1),"forward z: the world's axes");
        const auto east=basisFromForward({1,0,0});
        check(near(east[0][2],-1)&&near(east[1][1],1),"facing x: right is -z (left-handed)");
        const auto down=basisFromForward({0,-1,0});
        check(near(down[2][1],-1)&&std::isfinite(down[0][0])&&near(std::fabs(down[1][2]),1),"straight down keeps finite axes");
        check(near(tracerLength(600,1,30),20)&&near(tracerLength(600,.001,30),12,1e-3)&&near(tracerLength(600,1,0),1),"tracer stretch: 20 x the distance, at most speed/scale");
    }
    { // flight: a shell fired level at 100 m/s from 10 m, falling at 14.73 m/s² onto flat ground at 0
        const float dt=1.f/30;
        Vec3 p{0,10,0},v{0,0,100};
        auto step=[&]{for(int part=0;part<4;++part){v[1]+=-14.73f*dt/4;for(size_t k=0;k<3;++k)p[k]+=v[k]*dt/4;}return std::array<float,6>{p[0],p[1],p[2],v[0],v[1],v[2]};};
        auto ground=[&](const std::array<float,6>& s,double)->std::optional<Contact>{
            if(s[1]>0)return std::nullopt;
            Contact c;const float back=s[1]/s[4]; // seconds back to y 0
            c.point={s[0]-s[3]*back,0,s[2]-s[5]*back};c.material=7;return c;};
        const auto f=fly({0,10,0},v,0,5,dt,step,ground,true);
        check(f.end==Flight::End::Hit&&f.contact.material==7,"it lands");
        check(near(f.t,std::ceil(std::sqrt(2*10/14.73)/dt)*dt,1e-6),"on the step it reaches the ground");
        check(near(f.contact.point[2],100*std::sqrt(2*10/14.73),3),"about 116 m on");
        check(f.samples.size()==size_t(std::lround(f.t/dt))+1&&near(f.samples.back().position[1],0),"a sample a step, the last at the ground");
        p={0,1000,0};v={0,0,100};
        const auto air=fly(p,v,2,1,dt,step,ground,false);
        check(air.end==Flight::End::TimedOut&&near(air.t,3)&&air.samples.empty(),"timed out in the air");
        auto never=[](const std::array<float,6>&,double)->std::optional<Contact>{return std::nullopt;};
        const auto far=fly(p,v,0,60,dt,step,never,true,90);
        check(far.end==Flight::End::Lost&&far.samples.size()==91&&near(far.t,3,1e-6),"still flying after the last step it may take: lost");
        auto off=[&](const std::array<float,6>&,double)->std::optional<Contact>{Contact c;c.silent=true;return c;};
        check(fly(p,v,0,1,dt,step,off,false).end==Flight::End::Lost,"a silent contact: lost");
    }
    { // flight samples
        const float xyz[]={0,0,0, 0,0,10, 0,0,20};
        const auto mid=flightAt(xyz,3,1,.5f,1.25);
        check(mid&&near(mid->position[2],5)&&near(mid->direction[2],1)&&near(mid->speed,20),"between samples");
        const auto end=flightAt(xyz,3,1,.5f,2);
        check(end&&near(end->position[2],20)&&near(end->direction[2],1),"the last sample keeps the last heading");
        check(!flightAt(xyz,3,1,.5f,.9)&&!flightAt(xyz,3,1,.5f,2.1),"outside the flight");
    }
    { // boxes
        const std::array<float,4> level{0,0,0,1};
        const auto hit=segmentBox({-5,0,0},{5,0,0},{0,0,0},level,{-1,-1,-1},{1,1,1});
        check(hit&&near(hit->fraction,.4)&&near(hit->normal[0],-1),"enters the near face");
        check(!segmentBox({-5,3,0},{5,3,0},{0,0,0},level,{-1,-1,-1},{1,1,1}),"passes over");
        check(!segmentBox({-5,0,0},{-2,0,0},{0,0,0},level,{-1,-1,-1},{1,1,1}),"stops short");
        // a long box (z -4..4) turned 90 degrees about y lies along x
        const float s=std::sqrt(.5f);
        const auto turned=segmentBox({-10,0,0},{10,0,0},{0,0,0},{0,s,0,s},{-1,-1,-4},{1,1,4});
        check(turned&&near(turned->fraction,.3,1e-4)&&near(turned->normal[0],-1,1e-4),"turned box");
        const auto inside=segmentBox({0,0,0},{2,0,0},{0,0,0},level,{-1,-1,-1},{1,1,1});
        check(inside&&near(inside->fraction,0)&&near(inside->normal[0],-1),"starting inside: at once, facing back");
        check(segmentBox({.5f,0,0},{.5f,0,0},{0,0,0},level,{-1,-1,-1},{1,1,1})&&!segmentBox({3,0,0},{3,0,0},{0,0,0},level,{-1,-1,-1},{1,1,1}),
              "a point: inside or not (a muzzle in its own vehicle)");
        const auto moved=segmentBox({0,10,-5},{0,10,5},{0,10,0},level,{-1,-1,-1},{1,1,1});
        check(moved&&near(moved->fraction,.4)&&near(moved->normal[2],-1),"about its centre");
    }
    { // console lines
        std::vector<std::pair<std::string,std::string>> seen;
        conCommands("rem a comment\nObjectTemplate.Create Emitter \"Em_Fire\"\nbeginRem\nskip me\nendRem\n  MaterialManager.attGroup 3 \r\n",
            [&](const std::string& k,const std::string& a){seen.push_back({k,a});});
        check(seen.size()==2&&seen[0].first=="objecttemplate.create"&&seen[0].second=="Emitter \"Em_Fire\""&&seen[1].second=="3","commands, comments and blocks");
        check(normalPath("bf1942/game/../game/./mm/x.con")=="bf1942/game/mm/x.con","paths");
    }
    { // the material manager's effect matrix
        const std::map<std::string,std::string> files={
            {"bf1942/game/materialmanagersettings.con",
             "rem effects\nrun materialEffects\nMaterialManager.attGroup 9\nMaterialManager.defGroup 9\nMaterialManager.setEffectTemplate e_Metal 1\n"},
            {"bf1942/game/materialeffects.con",
             "MaterialManager.attGroup 2\nMaterialManager.defGroup 5\n"
             "MaterialManager.setEffectTemplate e_Ricochet .3\nMaterialManager.setEffectTemplate e_Dust\n"
             "MaterialManager.setEffectTemplate e_Missing .5\nMaterialManager.setEffectTemplate e_Second 1\n"
             "run ../game/materialEffects\n"}};
        MaterialMatrix m;
        m.groups={{0,{9,9}},{40,{2,2}},{70,{5,5}}};
        m.read([&](const std::string& path)->std::optional<std::string>{auto f=files.find(path);if(f==files.end())return std::nullopt;return f->second;},
               [](const std::string& name){return name!="e_missing";});
        check(m.effect(40,70,.1f)=="e_ricochet","a glancing hit: the first angle at or above");
        check(m.effect(40,70,1)=="e_dust","head on: the first template at angle 1 stays");
        check(m.effect(40,70,.5f)=="e_dust","a template that is not there is skipped");
        check(m.effect(123,456,1)=="e_metal","unknown materials fall back to material 0");
        check(m.effect(40,0,1).empty(),"an empty cell: no effect");
        const auto names=m.names(40);
        check(names.size()==2&&names[0]=="e_dust"&&names[1]=="e_ricochet","what a material can make");
    }
    { // blends (0.22.8): the game's source and destination factors as RealityKit's two modes
        check(!spriteBlend(false,false,false).additive&&spriteBlend(false,false,false).texture==SpriteTexture::Premultiplied,"InvSrcAlpha: alpha, premultiplied");
        check(spriteBlend(true,false,false).additive&&spriteBlend(true,false,false).texture==SpriteTexture::Additive,"One: additive, alpha in the colour");
        check(spriteBlend(false,false,true).additive,"DestAlpha adds");
        check(spriteBlend(false,true,false).texture==SpriteTexture::InverseAdditive&&spriteBlend(true,true,false).additive,"InvSrcAlpha source: weighted by one less the alpha");
        // white throughout, the shape in the alpha (as e_richoGitt_I, e_muz1_I, e_smoke5...)
        std::vector<uint8_t> white{255,255,255,0, 255,255,255,128, 255,255,255,255};
        auto pre=white;prepareSpriteTexture(pre,SpriteTexture::Premultiplied);
        check(pre[0]==0&&pre[3]==0&&pre[4]==128&&pre[7]==128&&pre[8]==255,"premultiplied: clear stays clear, alpha kept");
        auto add=white;prepareSpriteTexture(add,SpriteTexture::Additive);
        check(add[0]==0&&add[3]==255&&add[4]==128&&add[8]==255&&add[11]==255,"additive: the alpha in the colour, opaque (no square)");
        auto inverse=white;prepareSpriteTexture(inverse,SpriteTexture::InverseAdditive);
        check(inverse[0]==0&&inverse[4]==127&&inverse[8]==0&&inverse[3]==255,"inverse: clear texels discarded, solid ones add nothing");
        EmitterSource s;s.lifetime={Distribution::None,1,0,false};s.destinationAlpha=true;
        const auto n=mapEmitter(s);
        check(n.additive&&n.texture==SpriteTexture::Additive,"a DestAlpha emitter draws additive");
        s.intensityAtSpeed=20;
        check(near(mapEmitter(s).intensityAtSpeed,20)&&near(n.intensityAtSpeed,0),"wheel dust: its rate is for a speed");
    }
    { // soldiers (0.22.8)
        check(postureOf("lb_stand")==Posture::Standing&&postureOf("lb_crouchforward")==Posture::Crouching&&postureOf("lb_lieforward")==Posture::Prone,"postures");
        check(postureOf("lb_runstandtolie")==Posture::Prone&&postureOf("lb_lietostand")==Posture::Crouching&&postureOf("lb_diechestcrouch")==Posture::Dead,"getting down, up, dying");
        check(postureOf("lb_swimforward")==Posture::Swimming&&postureOf("")==Posture::Standing,"swimming; none known: standing");
        const auto standing=soldierCapsule({10,0,10},Posture::Standing);
        const auto chest=segmentCapsule({0,1.2f,10},{20,1.2f,10},standing);
        check(chest&&near(chest->fraction,9.5/20,1e-3)&&near(chest->normal[0],-1,1e-3)&&near(chest->point[0],9.5,1e-2),"a shot at his chest stops on his front");
        check(!segmentCapsule({0,2.f,10},{20,2.f,10},standing),"over his head");
        check(bool(segmentCapsule({0,1.6f,10},{20,1.6f,10},standing)),"head height");
        const auto lying=soldierCapsule({10,0,10},Posture::Prone,{1,0,0});
        check(segmentCapsule({0,.4f,10},{20,.4f,10},lying)&&!segmentCapsule({0,1,10},{20,1,10},lying),"low along a lying man, not over him");
        check(!segmentCapsule({10,.4f,0},{10,.4f,9.f},lying)&&segmentCapsule({10.5f,.4f,0},{10.5f,.4f,20},lying),"he lies along his heading");
        check(!segmentCapsule({0,1.6f,10},{20,1.6f,10},soldierCapsule({10,0,10},Posture::Crouching)),"over a crouching man");
        check(!segmentCapsule({0,1.2f,0},{20,1.2f,0},standing),"passes beside him");
        const auto inside=segmentCapsule({10,1,10},{20,1,10},standing);
        check(inside&&near(inside->fraction,0)&&near(inside->normal[0],-1),"starting inside");
        const auto down=segmentCapsule({10,5,10},{10,-1,10},standing);
        check(down&&near(down->point[1],1.8,1e-2)&&near(down->normal[1],1,1e-3),"from above: the top of his head");
        check(soldierMaterial(Posture::Standing,1.7f)==40&&soldierMaterial(Posture::Standing,1.1f)==41&&soldierMaterial(Posture::Standing,.4f)==42,"head, body, legs");
        check(soldierMaterial(Posture::Prone,.2f)==41,"lying down: the body");
    }
    { // a grenade's bounce (0.22.8): grenade material 70 (friction 2, elasticity 2) on dry grass (0.8, 0)
        const SurfaceMaterial grenade{2,2,2},grass{.8f,0,.06f},metal{.5f,1.5f,0};
        bool stick=false;
        const auto flat=bounceVelocity({10,-8,0},{0,1,0},grenade,grass,30,-14.73f,stick);
        check(near(flat[1],0,1e-4),"elasticity 1 on average: the downward speed is taken off, no bounce up");
        check(flat[0]<10&&flat[0]>8,"friction slows its slide");
        stick=false;
        const auto hard=bounceVelocity({0,-8,0},{0,1,0},grenade,metal,30,-14.73f,stick);
        check(near(hard[1],8*(1.75f*.5f+.5f-1),1e-3)&&hard[1]>0,"off something springier it bounces back up");
        stick=false;
        const auto slow=bounceVelocity({.3f,-.5f,0},{0,1,0},grenade,grass,30,-14.73f,stick);
        check(stick&&near(slow[0],0,.02),"slow enough: it sticks");
        // a flight that lands and slides to rest, then lies until its fuse is out
        const float dt=1.f/30;Vec3 p{0,2,0},v{6,4,0};
        auto step=[&]{for(int part=0;part<4;++part){v[1]+=-14.73f*dt/4;for(size_t k=0;k<3;++k)p[k]+=v[k]*dt/4;}return std::array<float,6>{p[0],p[1],p[2],v[0],v[1],v[2]};};
        auto ground=[&](const std::array<float,6>& s,double)->std::optional<Contact>{
            if(s[1]>0)return std::nullopt;
            Contact c;c.point={s[0],0,s[2]};c.normal={0,1,0};c.material=2;return c;};
        bool sticking=false;
        auto respond=[&](const Contact& c,std::array<float,6>& s,double){
            v=bounceVelocity({s[3],s[4],s[5]},c.normal,grenade,grass,30,-14.73f,sticking);
            p={c.point[0],c.point[1]+.02f,c.point[2]};s={p[0],p[1],p[2],v[0],v[1],v[2]};return true;};
        auto rest=[&](const Contact&,const std::array<float,6>& s){return s[3]*s[3]+s[4]*s[4]+s[5]*s[5]<.01f;};
        int bounces=0;
        const auto f=flyBouncing({0,2,0},{6,4,0},0,3,dt,step,ground,respond,rest,true,bounces);
        check(f.end==Flight::End::TimedOut&&near(f.t,3)&&bounces>=1,"lands, slides, lies until its fuse is out");
        check(f.last[0]>4&&f.last[0]<12&&near(f.last[1],.02f,.05f),"it rests a few metres past where it landed");
        auto stop=[&](const Contact&,std::array<float,6>&,double){return false;};
        p={0,2,0};v={6,4,0};
        check(flyBouncing({0,2,0},{6,4,0},0,3,dt,step,ground,stop,rest,false,bounces).end==Flight::End::Hit&&bounces==0,"a contact it does not bounce from ends it");
        // 0.22.8 review: a body with no elasticity (half its speed into the ground taken off a contact) presses on
        // the ground and never has its whole speed fall to nothing: at rest by its slide, and kept when its steps run out
        const SurfaceMaterial dull{1,0,.02f};
        auto pressing=[&](const Contact& c,std::array<float,6>& s,double){
            v=bounceVelocity({s[3],s[4],s[5]},c.normal,dull,dull,30,-14.73f,sticking);
            p={c.point[0],c.point[1]+.02f,c.point[2]};s={p[0],p[1],p[2],v[0],v[1],v[2]};return true;};
        float lowest=1e9f;
        auto whole=[&](const Contact&,const std::array<float,6>& s){lowest=std::min(lowest,s[3]*s[3]+s[4]*s[4]+s[5]*s[5]);return false;};
        p={0,1,0};v={3,0,0};sticking=false;
        const auto never=flyBouncing({0,1,0},{3,0,0},0,60,dt,step,ground,pressing,whole,false,bounces);
        check(lowest>=.0025f,"pressing down, its whole speed never reaches the old test's .05 m/s");
        check(never.end==Flight::End::TimedOut&&near(never.t,60)&&bounces>100,"out of steps while touching the ground: it lies there, not lost");
        auto sliding=[&](const Contact& c,const std::array<float,6>& s){return sticking&&slideSpeed({s[3],s[4],s[5]},c.normal)<.05f;};
        p={0,1,0};v={3,0,0};sticking=false;
        const auto settled=flyBouncing({0,1,0},{3,0,0},0,60,dt,step,ground,pressing,sliding,true,bounces);
        check(settled.end==Flight::End::TimedOut&&near(settled.t,60)&&settled.samples.size()<60,"at rest by its slide, soon after it lands");
        auto air=[&](const std::array<float,6>&,double)->std::optional<Contact>{return std::nullopt;};
        p={0,1000,0};v={3,0,0};
        check(flyBouncing({0,1000,0},{3,0,0},0,60,dt,step,air,pressing,sliding,false,bounces).end==Flight::End::Lost,"out of steps in the air: lost");
        check(near(slideSpeed({3,-4,0},{0,1,0}),3)&&near(slideSpeed({0,-4,0},{0,2,0}),0),"slide: the speed along the surface");
    }
    { // recorded paths (0.22.8): a player's file's networked grenade and the server recorder's flights
        RecordedFlights r([](const std::string& name){return name.find("projectile")!=std::string::npos;});
        for(const char* line:{
            "{\"k\":\"o\",\"t\":131.383,\"id\":956,\"gid\":6756,\"tmpl\":\"GrenadeAlliesProjectile\",\"tid\":1328}",
            "{\"k\":\"s\",\"t\":131.383,\"o\":[[532,1,2,3,0,0,0,1],[956,1227.39,12.50,1136.85,0,0,0,1]]}",
            "{\"k\":\"s\",\"t\":131.484,\"o\":[[956,1226.99,13.42,1135.83,0,0,0,1]]}",
            "{\"k\":\"s\",\"t\":131.585,\"o\":[[532,1,2,3,0,0,0,1]]}",
            "{\"k\":\"d\",\"t\":134.518,\"id\":956}",
            "{\"k\":\"o\",\"t\":135,\"id\":957,\"tmpl\":\"RussianSoldier\"}",
            "{\"k\":\"pn\",\"t\":92.033,\"o\":[[5223,\"GrenadeAlliesProjectile\"],[5224,\"Flag\"]]}",
            "{\"k\":\"pj\",\"t\":92.033,\"o\":[[5223,1796.80,40.20,1881.52]]}",
            "{\"k\":\"pj\",\"t\":92.067,\"o\":[[5223,1796.65,40.33,1880.72],[5224,0,0,0]]}",
            "{\"k\":\"pd\",\"t\":95.235,\"o\":[5223]}",
            "{\"k\":\"pn\",\"t\":96,\"o\":[[6000,\"GrenadeAlliesProjectile\"]]}",
            "{\"k\":\"pj\",\"t\":96,\"o\":[[6000,1700,40,1800]]}",
            "not json at all"})r.line(line);
        r.finish();
        check(r.flights.size()==3,"three projectiles kept, the soldier and the flag left out");
        const auto& player=r.flights[0];
        check(player.path.size()==2&&near(player.end,134.518)&&near(player.path[1].p[1],13.42f)&&!player.server,"a networked grenade's poses and end");
        check(r.flights[1].server&&r.flights[1].path.size()==2&&near(r.flights[1].end,95.235),"a server flight and its end");
        check(r.flights[2].end<0,"one the recording never ends");
        auto* none=r.match("GrenadeAlliesProjectile",131.308,{1300,11.43f,1137.87f},25);
        check(!none,"too far from the muzzle");
        auto* thrown=r.match("grenadealliesprojectile",131.308,{1227.79f,11.43f,1137.87f},25);
        check(thrown==&r.flights[0]&&thrown->claimed,"the shot's own grenade, a moment after it");
        check(!r.match("grenadealliesprojectile",131.308,{1227.79f,11.43f,1137.87f},25),"claimed once");
        check(r.match("GrenadeAlliesProjectile",92.032,{1796.96f,40.05f,1882.33f},25)==&r.flights[1],"the server's flight");
        check(!r.match("k98projectile",96,{1700,40,1800},800),"another template");
        const auto even=resampled(r.flights[1].path,1.f/30,95.235);
        check(even.size()==2&&near(even[1][1],40.33f,.01f)&&near(even[0][0],1796.80f),"steps of 1/30 s along it, to its last point");
        const std::vector<RecordedPoint> line{{0,{0,0,0}},{1,{30,0,0}}};
        const auto steps=resampled(line,1.f/30,.5);
        check(steps.size()==16&&near(steps[15][0],15,1e-3),"until a time");
    }
    { // how a recorded path ends (0.22.8 review): a body that lay still is not flown on
        RecordedFlights r([](const std::string& name){return name=="satchelprojectile"||name=="grenadeaxisprojectile"||name=="shellprojectile";});
        for(const char* line:{
            // a player's file: a satchel thrown, landing, then nothing written until it goes off a minute later
            "{\"k\":\"o\",\"t\":10,\"id\":71,\"tmpl\":\"SatchelProjectile\"}",
            "{\"k\":\"s\",\"t\":10,\"o\":[[5,1,1,1,0,0,0,1],[71,100,12,100,0,0,0,1],[9,2,2,2,0,0,0,1]]}",
            "{\"k\":\"s\",\"t\":10.1,\"o\":[[71,101,11,100,0,0,0,1]]}",
            "{\"k\":\"s\",\"t\":10.2,\"o\":[[71,102,10,100,0,0,0,1]]}",
            "{\"k\":\"s\",\"t\":10.3,\"o\":[[171,0,0,0,0,0,0,1],[71,102.05,10.02,100,0,0,0,1]]}",
            "{\"k\":\"d\",\"t\":70,\"id\":71}",
            // a server's grenade: in the air, then jittering on the ground until its fuse; and a shell that strikes
            "{\"k\":\"pn\",\"t\":20,\"o\":[[900,\"GrenadeAxisProjectile\"],[901,\"ShellProjectile\"],[902,\"k98Projectile\"]]}",
            "{\"k\":\"pj\",\"t\":20,\"o\":[[902,1,1,1],[900,0,10,0],[901,0,50,0]]}",
            "{\"k\":\"pj\",\"t\":20.0333,\"o\":[[900,.5,9.5,0],[901,20,50,0]]}",
            "{\"k\":\"pj\",\"t\":20.0667,\"o\":[[900,.55,9.45,0],[901,40,50,0]]}",
            "{\"k\":\"pj\",\"t\":20.1,\"o\":[[900,.5,9.5,.05]]}",
            "{\"k\":\"pd\",\"t\":20.1,\"o\":[901,902]}",
            "{\"k\":\"pd\",\"t\":23.2,\"o\":[900]}"})r.line(line);
        r.finish();
        check(r.flights.size()==3,"the satchel, the grenade and the shell (the rifle's round is not wanted)");
        const auto& satchel=r.flights[0];
        check(satchel.path.size()==3&&near(satchel.path.back().t,10.2)&&near(satchel.end,70),"its places while it moved, not its rest; ended a minute on");
        const auto lay=recordedEnding(satchel,10+3600);
        check(lay.early&&!lay.moving&&flyOnSeconds(lay,10.2,1.f/30)==0,"a charge that lay still a minute is not flown on (300 m along its last fall)");
        const auto& grenade=r.flights[1];
        check(grenade.path.size()==2&&near(grenade.path.back().t,20.0333),"a grenade's jitter on the ground is not a movement");
        const auto fuse=recordedEnding(grenade,20+3);
        check(!fuse.early&&!fuse.moving,"it lay until its fuse");
        const auto& shell=r.flights[2];
        const auto struck=recordedEnding(shell,20+10);
        check(struck.early&&struck.moving&&struck.known&&near(struck.velocity[0],600,3),"a shell ending a sample after its last place was moving");
        const float on=flyOnSeconds(struck,20.0667,1.f/30);
        check(on>0&&on<.25f+3.f/30,"flown on a moment from its last place, no further");
        RecordedFlight one;one.path={{5,{0,0,0}}};one.end=5.02;
        check(recordedEnding(one,9).moving&&!recordedEnding(one,9).known,"one place, ended at once: moving, its speed not known");
        RecordedFlights partial([](const std::string&){return true;});
        partial.line("{\"k\":\"pn\",\"t\":1,\"o\":[[1,\"a\"],[2,\"a\"]]}");
        partial.line("{\"k\":\"pj\",\"t\":1,\"o\":[[1,0,0,0],[2,5,5,5]]}");
        partial.line("{\"k\":\"pd\",\"t\":2,\"o\":[1]}");
        partial.cut();partial.finish();
        check(partial.wasCut()&&partial.flights[0].path.size()==1&&partial.flights[1].path.empty(),"read part-way: what was still in the air is left out");
    }
    if(failures==0)std::printf("replay effects math: all checks passed\n");
    return failures==0?0:1;
}
