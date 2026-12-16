// SPDX-License-Identifier: GPL-3.0-or-later
#include "hand_weapon.hpp"
#include "bundle_child_variant.hpp"
#include "retail_ai_curves.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#pragma STDC FP_CONTRACT OFF
namespace bf {
void HandWeaponObjectPose::constructInKit(ObjectNode& kit,const M4& relative){
    demand(!initialized_,"HandFireArms object pose constructed twice");
    initialized_=true;parent_=&kit;attachment_=Attachment::Kit;relative_=relative;
}
M4 HandWeaponObjectPose::worldTransform()const{
    demand(initialized_,"HandFireArms object pose was not constructed from its actual Kit");
    if(parent_)absolute_=originalMatrixMultiply(relative_,parent_->worldTransform());
    return absolute_;
}
void HandWeaponObjectPose::detach(){
    demand(initialized_,"HandFireArms detachment preceded actual construction");
    if(parent_)absolute_=worldTransform();
    parent_=nullptr;attachment_=Attachment::Detached;
}
void HandWeaponObjectPose::attach(ObjectNode& parent,Attachment kind){
    demand(initialized_&&!parent_&&kind!=Attachment::Detached,"Invalid HandFireArms object attachment");
    parent_=&parent;attachment_=kind;relative_=matrix_identity_float4x4;
}
void HandWeaponObjectPose::setSoldierRelative(const M4& relative){
    demand(initialized_&&parent_&&attachment_==Attachment::Soldier,
        "HandFireArms skeleton update lacks its actual soldier parent");
    relative_=relative;
}
namespace {
void require(bool ok,const std::string& reason){if(!ok)throw std::runtime_error(reason);}
using Properties=std::map<std::string,std::string>;
float number(const Properties& p,const std::string& key,float value) {
    auto i=p.find(key);if(i==p.end())return value;
    if(canonical(i->second)=="c_true")return 1;if(canonical(i->second)=="c_false")return 0;
    size_t used=0;value=std::stof(i->second,&used);
    require(used==i->second.size()&&std::isfinite(value),"Invalid hand weapon number "+key);return value;
}
float setting(const Properties& p,const std::string& key,float value) {return number(p,"set"+key,number(p,key,value));}
template<size_t N>std::array<float,N> values(const Properties& p,const std::string& key,std::array<float,N> fallback={}) {
    auto i=p.find(key);if(i==p.end())return fallback;std::string s=i->second;std::replace(s.begin(),s.end(),'/',' ');
    std::istringstream in(s);for(auto& x:fallback)require(bool(in>>x)&&std::isfinite(x),"Invalid hand weapon "+key);
    std::string extra;require(!(in>>extra),"Trailing hand weapon "+key);return fallback;
}
V3 vector(const Properties& p,const std::string& key) {auto a=values<3>(p,key);return {a[0],a[1],a[2]};}
float deviationStep(float current,float input,float decay,float maximum,float mod,float inverse) {
    // 0xf1620..0xf1800: preserve fused operations and the asymmetric cap branch.
    if(input==0)return std::max(0.f,std::fma(-decay,inverse,current));
    const float cap=maximum*mod;
    if(current>=cap)return std::max(cap,std::fma(-decay,inverse,current));
    float delta=std::fma(input,mod,-(decay*inverse));current+=delta;
    return std::clamp(current,0.f,cap);
}
uint32_t recoilMultiply(uint32_t seed,uint32_t multiplier) {
    // 0xdf8ec..0xdf970 uses two Mersenne reductions, not libc rand.
    uint32_t low=(seed&65535u)*multiplier;
    int32_t high=(int32_t(low)>>16)+int32_t((seed&0x7fffffffu)>>16)*int32_t(multiplier);
    uint32_t value=(low&65535u)+((uint32_t(high)<<16)&0x7fff0000u)+uint32_t(high>>15);
    uint32_t adjusted=value+0x80000001u;return int32_t(adjusted)<0?value:adjusted;
}
}
HandWeaponDefinition HandWeaponDefinition::fromProperties(std::string name,std::string source,const Properties& p) {
    HandWeaponDefinition d;d.name=std::move(name);d.source=std::move(source);d.properties=p;
    d.itemIndex=int(setting(p,"itemindex",-1));d.linkedItem=int(setting(p,"selectinhibitlink",-1));
    d.cameraPosition=vector(p,p.count("setsoldiercameraposition")?"setsoldiercameraposition":"soldiercameraposition");
    d.zoomPosition=vector(p,p.count("setsoldierzoomposition")?"setsoldierzoomposition":"soldierzoomposition");
    d.zoom.fieldOfView=setting(p,"zoomfov",-1);d.zoom.soldierFieldOfView=setting(p,"soldierzoomfov",-1);
    d.zoom.unZoomBetweenFireTime=setting(p,"unzoombetweenfiretime",0);
    d.zoom.useScope=setting(p,"usescope",0)!=0;d.zoom.sniperSight=setting(p,"snipersight",0)!=0;
    d.zoom.cameraPosition=d.cameraPosition;d.zoom.zoomPosition=d.zoomPosition;
    for(const auto& [property,target]:std::initializer_list<std::pair<const char*,std::string*>>{{"scopeicon",&d.zoom.scopeIcon},{"sighticon",&d.zoom.sightIcon}}){
        auto i=p.find("set"+std::string(property));if(i==p.end())i=p.find(property);
        if(i!=p.end())*target=i->second;
    }
    d.poseDeviation=values<3>(p,"setdevmod",{1,1,1});for(float x:d.poseDeviation)require(x>0,"Invalid hand deviation modifier");
    d.turnDeviation=values<4>(p,"setturndev");d.speedDeviation=values<4>(p,"setspeeddev");d.miscellaneousDeviation=values<3>(p,"setmiscdev");
    d.fireOnce=setting(p,"fireonce",0)!=0;d.altFireOnce=setting(p,"altfireonce",0)!=0;
    d.cantSelectEmpty=setting(p,"cantselectwhennoammo",0)!=0;
    d.changeWeaponWhenEmpty=setting(p,"changeweaponwhennoammo",0)!=0;
    d.changeInhibitTime=setting(p,"timetonotallowchange",-1);
    d.hasRecoil=setting(p,"hasrecoilforce",0)!=0;d.returnRecoil=setting(p,"gobackonrecoil",1)!=0;
    d.recoilUp.first=1; // FireArmsTemplate constructor0xeb950, CRD_NONE/1.
    if(auto i=p.find("setrecoilforceup");i!=p.end())d.recoilUp=ParticleDistribution::parse(i->second);
    if(auto i=p.find("setrecoilforceleftright");i!=p.end())d.recoilSide=ParticleDistribution::parse(i->second);
    if(auto i=p.find("createskeleton");i!=p.end())d.skeleton=canonical(i->second);
    if(auto i=p.find("useskeletonpartasmain");i!=p.end())d.mainBone=i->second;
    return d;
}
void HandWeaponRecoil::begin(const HandWeaponDefinition& d,uint32_t inputIndex) {
    if(!d.hasRecoil)return;
    ParticleRandom random(recoilMultiply(recoilMultiply(inputIndex,0x5e30),0x661f)&0x7fffffffu);
    up=random.sample(d.recoilUp);side=random.sample(d.recoilSide);returns=d.returnRecoil;remaining=returns?20:8;
}
std::array<float,2> HandWeaponRecoil::sample(float mod) {
    if(!remaining)return {0,0};require(remaining<(returns?21u:9u),"Invalid recoil index");
    const auto* weights=retailRecoilValues(returns);
    const float weight=weights[remaining--];
    return {(side*weight)*mod,(up*weight)*mod};
}
HandWeaponState::HandWeaponState(HandWeaponDefinition d,VehicleWeaponDefinition f,ParticleRandom* random,std::optional<uint32_t> tracer):definition_(std::move(d)),firearms_(std::move(f),ParticleRandom::initialSeed,random,tracer),zoom_(definition_.zoom) {
    if(definition_.startingLooseRounds){
        const int rounds=*definition_.startingLooseRounds;
        require(firearms_.definition_.magazines==1&&rounds>=0&&rounds<=firearms_.definition_.magazineSize,
            "Loose ammunition exceeds the handheld pool");
        firearms_.magazines_.front()=rounds;
    }
    firearms_.definition_.fireOnce=definition_.fireOnce;firearms_.definition_.altFireOnce=definition_.altFireOnce;
}
void HandWeaponState::constructChildVariants(unsigned& ordinal){
    demand(childVariantNames_.empty(),"Handheld child variants constructed twice");
    for(const auto& child:definition_.childVariants)
        demand(childVariantNames_.emplace(child.key,originalBundleVariantName(child.base,child.count,ordinal)).second,"Repeated item variant construction path");
}
bool HandWeaponState::enableWithCurrentMagazine() {
    if(enabled_)return true;
    if(definition_.cantSelectEmpty&&firearms_.totalAmmo()==0)return false;
    firearms_.enableMessageLatches();
    if(firearms_.definition_.velocityDependentOnHeat)firearms_.heat_=0;
    enabled_=true;firearms_.receivedFire_=false;firearms_.delayedFire_=false;
    firearms_.hideRemaining_=0;firearms_.fireDelayRemaining_=firearms_.definition_.fireDelay;
    return true;
}
bool HandWeaponState::enable(double time,float fps) {
    if(enabled_)return true;
    if(!enableWithCurrentMagazine())return false;
    if(firearms_.definition_.magazineType==1) {
        float elapsed=float(time-double(disabledAt_));float amount=firearms_.definition_.reloadTime*elapsed;amount*=fps;
        firearms_.magazines_.front()=std::min(firearms_.definition_.magazineSize,firearms_.ammo()+int(amount));
    }
    return true;
}
void HandWeaponState::disable(double time) {
    if(!enabled_)return;
    if(firearms_.definition_.velocityDependentOnHeat)firearms_.heat_=0;
    enabled_=false;firearms_.reloadRemaining_=firearms_.fireRemaining_=0;disabledAt_=float(time);
    zoom_.set(false,true);
}
void HandWeaponState::update(float dt,float fps,const std::function<void()>& forwardEjectMessage,const VehicleWeaponUpdateCallbacks* callbacks) {
    if(!enabled_)return;
    zoom_.update(dt);
    auto primaryReleased=[&]{if(zoom_.savedFieldOfView()>0&&definition_.zoom.unZoomBetweenFireTime>0)zoom_.set(false);};
    if(firearms_.definition_.magazineType==1) {
        if(firearms_.updateMessageLatches())primaryReleased();firearms_.inputTime_+=dt;
        firearms_.magazines_.front()=std::min(firearms_.definition_.magazineSize,firearms_.ammo()+int(firearms_.definition_.reloadTime));
    } else {
        VehicleWeaponUpdateCallbacks wrapped=callbacks?*callbacks:VehicleWeaponUpdateCallbacks{};
        wrapped.primaryReleased=[&]{primaryReleased();if(callbacks&&callbacks->primaryReleased)callbacks->primaryReleased();};
        wrapped.reloadStarted=[&]{if(zoom_.savedFieldOfView()>0)zoom_.set(false);if(callbacks&&callbacks->reloadStarted)callbacks->reloadStarted();};
        firearms_.update(dt,fps,forwardEjectMessage,&wrapped);
    }
}
float HandWeaponDeviationState::update(const HandWeaponDefinition& hand,const VehicleWeaponDefinition& firearm,
        const HandWeaponDeviationInput& in,float& fireDeviation,float aiDeviation) {
    require(in.pose<3,"Invalid hand weapon pose");float mod=hand.poseDeviation[in.pose],inverse=1.f/mod;
    float speed=0,turn=0,misc=0;
    if(std::fabs(in.forward)>.01f)speed=std::fma(hand.speedDeviation[1],mod,speed);
    if(std::fabs(in.strafe)>.01f)speed=std::fma(hand.speedDeviation[2],mod,speed);
    if(in.jumpingWithoutLadder)misc=std::fma(hand.miscellaneousDeviation[1],mod,misc);
    if(std::fabs(in.mouseY)>.01f)turn=std::fma(mod,hand.turnDeviation[1]*std::fabs(in.mouseY),turn);
    if(std::fabs(in.mouseX)>.01f)turn=std::fma(mod,hand.turnDeviation[2]*std::fabs(in.mouseX),turn);
    movement=deviationStep(movement,speed,hand.speedDeviation[3],hand.speedDeviation[0],mod,inverse);
    turning=deviationStep(turning,turn,hand.turnDeviation[3],hand.turnDeviation[0],mod,inverse);
    jump=deviationStep(jump,misc,hand.miscellaneousDeviation[2],hand.miscellaneousDeviation[0],mod,inverse);
    fireDeviation=std::max(0.f,std::fma(-firearm.fireDeviationDecrease,inverse,fireDeviation));
    float total=firearm.minimumDeviation+fireDeviation;total=movement+total;total=turning+total;total=jump+total;
    return aiDeviation+total;
}
void HandWeaponState::updateDeviation(const HandWeaponDeviationInput& input) {
    firearms_.deviation_=deviationInputs_.update(definition_,firearms_.definition_,input,firearms_.fireDeviation_,firearms_.aiDeviation_);
    firearms_.aiDeviation_=0;
}
void HandWeaponState::setAiDeviation(float value,const HandWeaponDeviationInput& actualOwnerInput){
    auto input=actualOwnerInput;input.jumpingWithoutLadder=false;
    firearms_.setAiDeviation(value,[&]{updateDeviation(input);});
}
bool HandWeaponState::ready() const {
    return enabled_&&originalReady();
}
bool HandWeaponState::originalReady() const {
    return animationInput().readyForStance();
}
HandWeaponAnimationInput HandWeaponState::animationInput()const {
    return {enabled_,definition_.fireOnce,firearms_.fireLatch_,firearms_.altLatch_,firearms_.delayedFirePending(),
        firearms_.ammo(),firearms_.fireRemaining(),1.f/firearms_.definition().roundsPerSecond,
        firearms_.ejectRemaining(),firearms_.reloadRemaining(),firearms_.overheatRemaining(),
        firearms_.fireDelayRemaining(),firearms_.definition().fireDelay};
}
bool HandWeaponAnimationInput::readyForStance()const {
    return !primaryLatched&&!alternateLatched&&!pending&&eject<=0&&reload<=0&&overheat<=0&&
        !(fireTime>0&&fireTime<period)&&ammo!=0;
}
bool HandWeaponState::primaryReady() const {
    return enabled_&&!firearms_.fireLatch_&&!firearms_.delayedFirePending()&&firearms_.ejectRemaining()<=0&&
        firearms_.reloadRemaining()<=0&&firearms_.overheatRemaining()<=0&&
        !(firearms_.fireRemaining()>0&&firearms_.fireRemaining()<1.f/firearms_.definition().roundsPerSecond)&&
        (firearms_.ammo()>0||firearms_.ammo()==-1);
}
bool HandWeaponState::animationReady() const {
    return animationInput().primaryAnimation();
}
bool HandWeaponAnimationInput::primaryAnimation()const {
    // 0xee298 differs from isReadyToUse: continuous weapons retain their
    // firing animation between rounds; alt-fire's latch is not consulted.
    if(!enabled||primaryLatched||eject>0||reload>0||overheat>0)return false;
    if(fireOnce&&pending&&delay<configuredDelay)return false;
    if(fireOnce&&fireTime>0&&fireTime<period)return false;
    return ammo!=0;
}
bool HandWeaponState::alternateAnimationReady() const {
    return animationInput().alternateAnimation();
}
bool HandWeaponAnimationInput::alternateAnimation()const {
    // 0xee44c: this is the original predicate, not generic item readiness.
    return pending||(fireTime>0&&fireTime<=period);
}
bool HandWeaponState::canChange(unsigned recoil) const {
    if(recoil)return false;
    return definition_.changeInhibitTime==-1?firearms_.fireRemaining()<=0:firearms_.fireRemaining()<=definition_.changeInhibitTime;
}
bool HandWeaponState::reload(bool localHumanPlayer) {return enabled_&&firearms_.reload(localHumanPlayer,[&]{if(zoom_.savedFieldOfView()>0)zoom_.set(false);});}
std::vector<VehicleWeaponShot> HandWeaponState::fire(bool held,bool messageForwarded,const M4& pose,V3 speed,float gravity,float fps,const VehicleWeaponFireContext* context) {
    if(!held||!messageForwarded)return {};
    firearms_.localHumanMessage_=context&&context->localHumanPlayer;
    if(!enabled_||firearms_.definition_.magazineType==1){firearms_.recordFireMessage(false);return {};}
    require(firearms_.definition_.projectile.empty()||firearms_.deviation()<=.009999999776482582f||context,
        "Weapon dispersion requires the current original input index");
    VehicleWeaponFireContext wrapped=context?*context:VehicleWeaponFireContext{};
    wrapped.reloadStarted=[&]{if(zoom_.savedFieldOfView()>0)zoom_.set(false);if(context&&context->reloadStarted)context->reloadStarted();};
    return firearms_.triggerMessage(false,pose,speed,gravity,fps,&wrapped);
}
bool HandWeaponState::alternateFire(bool held,bool messageForwarded,const VehicleWeaponFireContext* context) {
    if(!held||!messageForwarded)return false;
    const bool accepted=firearms_.recordFireMessage(true);firearms_.localHumanMessage_=context&&context->localHumanPlayer;
    if(!enabled_||!accepted)return false;
    if(!firearms_.definition_.velocityDependentOnHeat)
        return zoom_.alternate(firearms_.reloadRemaining(),firearms_.overheatRemaining(),firearms_.fireRemaining());
    // 0xe76fc..0xe772c: this branch has no reload/ammo readiness gate.
    firearms_.receivedFire_=true;firearms_.deferredLocalHuman_=context&&context->localHumanPlayer;
    firearms_.deferredScoutPlayer_=context?context->scoutPlayer:std::nullopt;
    return true;
}
bool HandWeaponState::consumeResource() {
    if(!enabled_||firearms_.definition_.magazineType!=1||firearms_.ammo()<=0)return false;
    firearms_.magazines_.front()=std::max(0,firearms_.ammo()-int(firearms_.definition_.roundsPerSecond));return true;
}
SoldierHealingParameters SoldierHealingParameters::load(const std::string& text) {
    Properties p;std::istringstream lines(text);std::string line;
    while(std::getline(lines,line)){std::istringstream in(line);std::string key,value;in>>key>>value;key=canonical(key);if(key.rfind("objecttemplate.",0)==0)p[key.substr(15)]=value;}
    SoldierHealingParameters out;out.distance=number(p,"healdistance",0);out.healFactor=number(p,"healfactor",0);out.selfHealFactor=number(p,"selfhealfactor",0);return out;
}
bool originalUseMedPack(const SoldierHealingParameters& p,const SoldierHealingTarget& self,const std::vector<SoldierHealingTarget>& candidates,float* fraction) {
    auto heal=[&](const SoldierHealingTarget& target,float amount) {
        if(!target.armor||target.armor->destroyed||target.armor->hitpoints>=target.armor->maxHitpoints||!target.giveDamage)return false;
        target.giveDamage(-amount);
        if(fraction)*fraction=target.armor->hitpoints/target.armor->maxHitpoints;return true;
    };
    for(const auto& target:candidates) {
        if(target.identity==self.identity||target.templateIdentity!=self.templateIdentity)continue;
        auto delta=target.position-self.position;float distance=std::fma(delta.z,delta.z,std::fma(delta.x,delta.x,delta.y*delta.y));
        if(distance<=p.distance*p.distance&&heal(target,p.healFactor))return true;
    }
    return heal(self,p.selfHealFactor);
}
}
