// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_weapons.hpp"
#include "animation_state.hpp"
#include "weapon_zoom.hpp"
#include "object_graph.hpp"
namespace bf {
// Persistent transform portion of the actual HandFireArms object. Its manager,
// geometry and animation components are separate owners; this is not a dummy
// collision ObjectNode. Disabled/deselected items retain their absolute pose.
class HandWeaponObjectPose {
public:
    enum class Attachment {Detached,Kit,Soldier};
private:
    bool initialized_=false;
    ObjectNode* parent_=nullptr;
    Attachment attachment_=Attachment::Detached;
    M4 relative_=matrix_identity_float4x4;
    mutable M4 absolute_=matrix_identity_float4x4;
public:
    bool initialized()const{return initialized_;}
    ObjectNode* parent()const{return parent_;}
    Attachment attachment()const{return attachment_;}
    void constructInKit(ObjectNode&,const M4& authoredRelative);
    void detach();
    // BComposite::addChild resets the newly attached child's relative matrix
    // to identity. A later real skeleton update supplies another matrix.
    void attach(ObjectNode&,Attachment);
    void setSoldierRelative(const M4&);
    M4 worldTransform()const;
};
struct HandWeaponDefinition {
    std::string name,source,skeleton,mainBone;
    std::map<std::string,std::string> properties;
    struct ChildVariant {std::string key,base;unsigned count=0;};
    std::vector<ChildVariant> childVariants; // Ordered Bundle construction, not preload.
    int itemIndex=-1,linkedItem=-1;
    std::optional<int> startingLooseRounds;
    V3 cameraPosition={0,0,0},zoomPosition={0,0,0};
    WeaponZoomParameters zoom;
    std::array<float,3> poseDeviation{1,1,1};
    // set{Turn,Speed}Dev: maximum, first-axis increment, second-axis
    // increment, decay. setMiscDev: maximum, increment, decay.
    std::array<float,4> turnDeviation{},speedDeviation{};
    std::array<float,3> miscellaneousDeviation{};
    ParticleDistribution recoilUp{ParticleDistribution::None,1,0,false},recoilSide;
    bool cantSelectEmpty=false,changeWeaponWhenEmpty=false,fireOnce=false,altFireOnce=false;
    bool hasRecoil=false,returnRecoil=true;
    float changeInhibitTime=-1;
    static HandWeaponDefinition fromProperties(std::string name,std::string source,
        const std::map<std::string,std::string>&);
};
struct HandWeaponAnimationInput {
    bool enabled,fireOnce,primaryLatched,alternateLatched,pending;
    int ammo;
    float fireTime,period,eject,reload,overheat,delay,configuredDelay;
    bool readyForStance()const;
    bool primaryAnimation()const;
    bool alternateAnimation()const;
};
struct HandWeaponDeviationInput {
    float forward=0,strafe=0,mouseX=0,mouseY=0;
    unsigned pose=0;
    bool jumpingWithoutLadder=false;
};
struct HandWeaponDeviationState {
    float movement=0,turning=0,jump=0;
    float update(const HandWeaponDefinition&,const VehicleWeaponDefinition&,const HandWeaponDeviationInput&,
        float& fireDeviation,float aiDeviation);
};
struct HandWeaponRecoil {
    unsigned remaining=0;
    float up=0,side=0;
    bool returns=true;
    void begin(const HandWeaponDefinition&,uint32_t inputIndex);
    // Caller adds x to mouse-look X and y to Y, before soldier turning.
    // One call per input, after Fire's calcRecoil and before decrement.
    std::array<float,2> sample(float poseModifier);
};
// Original HandFireArms lifecycle/deviation layered over the same FireArms
// magazine, projectile and timing state used by mounted weapons.
class HandWeaponState {
    friend struct ObjectFirearmLife151;
    HandWeaponAnimationInput animationInput()const;
    bool enableWithCurrentMagazine();
    HandWeaponDefinition definition_;
    VehicleWeaponState firearms_;
    WeaponZoomState zoom_;
    HandWeaponObjectPose objectPose_;
    bool enabled_=false;
    float disabledAt_=0;
    HandWeaponDeviationState deviationInputs_;
    std::map<std::string,std::string> childVariantNames_;
public:
    HandWeaponState(HandWeaponDefinition,VehicleWeaponDefinition,ParticleRandom* sharedRandom=nullptr,
        std::optional<uint32_t> constructedTracerCountdown={});
    void constructChildVariants(unsigned& sharedOrdinal);
    const auto& childVariantNames()const{return childVariantNames_;}
    const HandWeaponDefinition& definition() const{return definition_;}
    HandWeaponObjectPose& objectPose(){return objectPose_;}
    const HandWeaponObjectPose& objectPose()const{return objectPose_;}
    const VehicleWeaponState& firearms() const{return firearms_;}
    VehicleWeaponState& firearms(){return firearms_;}
    WeaponZoomState& zoom(){return zoom_;}
    const WeaponZoomState& zoom() const{return zoom_;}
    void bindZoom(WeaponZoomView* view){zoom_.bind(view);}
    bool enabled() const{return enabled_;}
    bool enable(double worldTime,float fps=30);
    void disable(double worldTime);
    void update(float dt,float fps=30,const std::function<void()>& forwardEjectMessage={},
        const VehicleWeaponUpdateCallbacks* callbacks=nullptr);
    void updateDeviation(const HandWeaponDeviationInput&);
    void setAiDeviation(float,const HandWeaponDeviationInput& actualOwnerInput);
    bool animationReady() const;
    // FireArms::isReadyToUseFire0xee138 (BFSoldier detonator action gate),
    // distinct from upper-animation0xee298 and general item readiness.
    bool primaryReady() const;
    bool alternateAnimationReady() const;
    bool ready() const;
    // HandFireArms::isReadyToUse delegates to FireArms without the native
    // input adapter's selected/enabled gate. AI queries unselected items too.
    bool originalReady() const;
    bool canChange(unsigned recoilRemaining) const;
    bool reload(bool localHumanPlayer=true);
    // Missing forwarded messages clear the fire-once latch during update.
    // The caller supplies the original soldier message-forwarding gate;
    // animationReady() separately controls the upper-animation input.
    std::vector<VehicleWeaponShot> fire(bool held,bool messageForwarded,
        const M4&,V3 rootSpeed,float gravity,float fps,const VehicleWeaponFireContext*);
    // The heat-dependent alternate message records held strength; ordinary
    // update owns both accumulation and the release-triggered Fire call.
    bool alternateFire(bool held,bool messageForwarded,const VehicleWeaponFireContext*);
    // The magType1 resource branch has no projectile and consumes roundOfFire
    // units on every forwarded fire message, not once per shot interval.
    bool consumeResource();
};
struct SoldierHealingParameters {
    float distance=0,healFactor=0,selfHealFactor=0;
    static SoldierHealingParameters load(const std::string& commonSoldierData);
};
struct SoldierHealingTarget {
    uint64_t identity=0;
    uint64_t templateIdentity=0; // ObjectTemplate::getId(), not player team.
    V3 position={0,0,0};
    const ArmorState* armor=nullptr;
    std::function<void(float)> giveDamage;
};
// useMedPack: first eligible other soldier in query order, then self. No
// invented line-of-sight filter or delta-time multiplier.
bool originalUseMedPack(const SoldierHealingParameters&,const SoldierHealingTarget& self,
    const std::vector<SoldierHealingTarget>& sphereCandidates,float* healedFraction=nullptr);
}
