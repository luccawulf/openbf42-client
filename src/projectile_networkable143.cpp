// SPDX-License-Identifier: GPL-3.0-or-later
#include "projectile_networkable143.hpp"
#include "networkable_info.hpp"
#include "network_ghost.hpp"
#include "object_simple_owner136.hpp"
#include "skeletal_animation.hpp"
#include "vehicle_weapon_presentation.hpp"
#include <algorithm>
#include <cmath>
namespace bf {
ProjectileNetworkable143::ProjectileNetworkable143(FreeCameraNetworkMemory& memory)
    :memory_(memory),allocation_(memory.allocateObject(0x54)){
    state_.pooledRelease=uint8_t(memory.currentBlockSize()>0x34);
}
ProjectileNetworkable143::~ProjectileNetworkable143(){
    if(updates_)memory_.releaseUpdate(updates_);
    memory_.releaseObject(allocation_,state_.pooledRelease!=0);
}
void ProjectileNetworkable143::initialize(ObjectNode& object,const ObjectProjectileConstruction143& projectile,int damageType){
    object_=&object;state_.objectInterfacePublished=true;
    updates_=memory_.allocateUpdate(16*0x48);
    baseline_.reset(new ProjectileBaselineStorage143(updates_));auto& b=*baseline_;
    for(size_t i=0;i<16;++i){
        for(size_t offset=4;offset<=0x1c;offset+=4)b.putFloat(i,offset,offset==0x1c?1.f:0.f);
        for(size_t offset=0x24;offset<=0x38;offset+=4)b.putFloat(i,offset,0.f);
    }
    const auto& pose=object.parent?object.relativeTransform():object.worldTransform();
    const auto q=originalFreeCameraNetworkQuaternion(pose);
    for(size_t i=0;i<4;++i)b.putFloat(0,0x10+4*i,q[i]);
    for(size_t i=0;i<3;++i){b.putFloat(0,4+4*i,pose.columns[3][i]);b.putFloat(0,0x24+4*i,pose.columns[3][i]);}
    b.put(0,0x20,uint8_t(projectile.ended),1);
    // Retail copies an unwritten constructor byte. Preserve its unknown state
    // instead of inventing a launch flag. A later sender must establish it.
    if(projectile.detonated)b.put(0,0x21,*projectile.detonated,1);
    b.put(0,0x40,UINT32_MAX);b.put(0,0x3c,0,1);b.put(0,0x44,0,1);
    field50_=damageType==3?-1:175;
}
std::unique_ptr<ProjectileNetworkable143> ProjectileNetworkable143::attach(ObjectNode& object,const std::string& name,
    const ObjectFreeCameraNetworkServices& services,const ObjectProjectileConstruction143& projectile,int damageType){
    if(name.empty())return {};
    demand(bool(services.infoManager),"Projectile network construction requires the actual declaration manager");
    if(!services.infoManager())return {};
    demand(bool(services.classInfo),"Projectile network construction requires its actual registered class");
    const auto registration=services.classInfo(classId);if(!registration)return {};
    demand(registration->classId==classId&&registration->factoryAddress==0x80b9cc,"Unrecognized original ProjectileNetworkable factory");
    demand(services.memory,"Projectile network construction requires the shared original pools");
    auto result=std::unique_ptr<ProjectileNetworkable143>(new ProjectileNetworkable143(*services.memory));
    result->initialize(object,projectile,damageType);
    auto* manager=services.infoManager();demand(manager,"Projectile declaration manager vanished during init");
    result->state_.info=manager->getInfo(name);if(!result->state_.info)return {};
    result->state_.priority=result->state_.info->priority();return result;
}
namespace {
constexpr float positionStep=.01f; // BitStream::readCompressedVector at 0x74120.
struct ProjectileUpdate {
    unsigned mask=0;
    bool compressedPosition=false;
    std::array<float,3> position{},target{};
    std::array<float,4> orientation{};
    bool ended=false,detonated=false;
    uint8_t sequence=0,player=0,team=0;
};
ProjectileUpdate readProjectileUpdate(net::NetworkBitReader& source,const std::array<float,3>& origin){
    auto bits=source;ProjectileUpdate update;
    update.mask=bits.readUnsigned(8);
    const auto position=[&]{
        const auto xyz=net::readNetworkCompressedVector(bits,origin,positionStep);
        for(float value:xyz)demand(std::isfinite(value),"Invalid projectile network position");
        return xyz;
    };
    if(update.mask&2){
        auto format=bits;
        update.compressedPosition=format.readUnsigned(2)!=0;
        update.position=position();
    }
    if(update.mask&1)update.orientation=net::readNetworkUnitQuaternion(bits,12);
    if(update.mask&4)update.ended=bits.readBool();
    if(update.mask&8)update.detonated=bits.readBool();
    if(update.mask&16)update.target=position();
    if(update.mask&32)update.sequence=bits.readUnsigned(4);
    if(update.mask&64)update.player=bits.readUnsigned(8);
    if(update.mask&128)update.team=bits.readUnsigned(2);
    source=bits;return update;
}
}
void ProjectileNetworkable143::bindOwner(ObjectSimpleOwner136& owner){
    demand(owner.allocatedObject()==object_&&owner.projectile(),"Projectile wire owner differs from its constructor");
    owner_=&owner;
}
bool ProjectileNetworkable143::active()const{return owner_&&owner_->projectile()->active;}
void ProjectileNetworkable143::validate(net::NetworkBitReader& bits,const std::array<float,3>& origin)const{
    demand(owner_,"Projectile update needs its original object");
    readProjectileUpdate(bits,origin);
}
simd::float3 ProjectileNetworkable143::position(size_t i)const{
    return {baseline_->readFloat(i,4),baseline_->readFloat(i,8),baseline_->readFloat(i,12)};
}
simd::float4 ProjectileNetworkable143::orientation(size_t i)const{
    return {baseline_->readFloat(i,16),baseline_->readFloat(i,20),baseline_->readFloat(i,24),baseline_->readFloat(i,28)};
}
void ProjectileNetworkable143::place(simd::float3 p,simd::float4 q){
    auto pose=skeletonQuaternionMatrix(q);pose.columns[3].xyz=p;
    (object_->parent?object_->relative:object_->world)=pose;object_->updatePoseFlags(0x00500020);
    presentMovement();
}
void ProjectileNetworkable143::setMotion(simd::float3 velocity){
    if(auto* body=owner_->dynamicPhysics()){
        body->linear.velocity=velocity;
        body->linear.acceleration=body->linear.friction=body->linear.rotationalFriction={0,0,0};
        body->rotationalSpeed=body->rotationalAcceleration={0,0,0};
    }else if(auto* body=owner_->pointPhysics()){
        body->linear.velocity=velocity;body->linear.acceleration={0,0,0};
    }
}
void ProjectileNetworkable143::presentMovement()const{
    const auto& present=owner_->projectileServices().present;
    if(!present||!active()||owner_->definition()->projectile->startEffectTemplate.empty())return;
    VehicleWeaponEvent event;event.kind=VehicleWeaponEvent::Kind::ProjectileMove;event.owner=networkId();
    event.world=object_->worldTransform();
    if(auto* body=owner_->dynamicPhysics())event.velocity=body->linear.velocity;
    else if(auto* body=owner_->pointPhysics())event.velocity=body->linear.velocity;
    present(event);
}
void ProjectileNetworkable143::stopPresentation(){
    if(!active())return;
    owner_->playProjectileSound(false);
    const auto& present=owner_->projectileServices().present;
    if(present&&!owner_->definition()->projectile->startEffectTemplate.empty()){
        VehicleWeaponEvent event;event.kind=VehicleWeaponEvent::Kind::ProjectileStop;event.owner=networkId();present(event);
    }
}
void ProjectileNetworkable143::presentDetonation()const{
    const auto& services=owner_->projectileServices();if(!services.present)return;
    const auto& d=*owner_->definition()->projectile;
    VehicleWeaponEvent event;event.kind=VehicleWeaponEvent::Kind::EndEffect;event.owner=networkId();
    event.effect=d.endEffectTemplate;event.world.columns[3].xyz=object_->worldPosition();
    // Only an actual Armor component can supply the material branch. Its selector byte
    // is unwritten in the retail constructor for some mod declarations.
    if(auto* armor=owner_->directArmorState()){
        if(!d.useMMOnEndEffect.has_value())return;
        if(d.useMMOnEndEffect.value_or(false)){
            demand(bool(services.waterLevel),"Projectile material effect requires the loaded terrain water plane");
            if(event.world.columns[3].y<services.waterLevel())armor->collisionWithWater=true;
            event.materialEffect=true;event.attackerMaterial=uint32_t(d.material2);
            event.targetMaterial=uint32_t(armor->collisionWithWater?1:armor->lastHitMaterial);event.effectSelectionAngle=1;
        }
    }
    if(event.materialEffect||!event.effect.empty())services.present(event);
}
void ProjectileNetworkable143::advanceMessages(float seconds){
    if(scoutExpiry_){
        *scoutExpiry_-=seconds;
        if(*scoutExpiry_<=0){
            scoutExpiry_.reset();
            auto& life=*owner_->projectile();
            if(!life.ended){
                if(!owner_->definition()->projectile->hasOnTimeEffect){reset();return;}
                life.ended=true;life.detonated=1;presentDetonation();remainingUntilReset_=.2f;return;
            }
        }
    }
    if(!remainingUntilReset_)return;
    *remainingUntilReset_-=seconds;
    if(*remainingUntilReset_<=0)reset();
}
void ProjectileNetworkable143::reset(){
    auto& life=*owner_->projectile();remainingUntilReset_.reset();scoutExpiry_.reset();
    displayAnchor_.reset();lastPositionCompressed_=drawingAhead_=false;
    if(!life.active)return;
    object_->updateFlags(1,0x1800);life.ended=true;
    if(owner_->definition()->projectile->damageType==3&&owner_->projectileServices().scoutMarker)
        owner_->projectileServices().scoutMarker(*object_,networkId(),false);
    stopPresentation();life.active=false;
    if(auto* armor=owner_->directArmorState())armor->collisions={};
}
void ProjectileNetworkable143::receive(net::NetworkBitReader& source,const std::array<float,3>& origin,float time,bool initial){
    demand(owner_&&std::isfinite(time),"Projectile update requires a live owner and timestamp");
    const auto start=source.position();const auto u=readProjectileUpdate(source,origin);
    auto& b=*baseline_;auto& state=state_;
    initial=initial||state.field1d||state.info->predictionMode()==3;
    const unsigned count=initial?0:state.field24;
    const unsigned previous=count?state.baselineIndex:0,index=count?((previous+1)&15u):0;
    if(!count)state.field2c=0;else if(count==16)state.field2c=(state.field2c+1)&15u;
    state.field24=std::min(16u,count+1);state.baselineIndex=index;state.field1d=0;state.field30=uint32_t(start);
    b.copySample(index,previous);b.putFloat(index,0,time);
    const auto setVector=[&](size_t offset,const auto& vector){
        for(size_t i=0;i<vector.size();++i)b.putFloat(index,offset+i*4,vector[i]);
    };
    if(u.mask&2)setVector(4,u.position);
    if(u.mask&1)setVector(0x10,u.orientation);
    if(u.mask&4)b.put(index,0x20,u.ended,1);
    if(u.mask&8)b.put(index,0x21,u.detonated,1);
    if(u.mask&16)setVector(0x24,u.target);
    if(u.mask&32)b.put(index,0x3c,u.sequence,1);
    if(u.mask&64)b.put(index,0x40,u.player);
    if(u.mask&128)b.put(index,0x44,u.team,1);
    auto& life=*owner_->projectile();
    drawingAhead_=false;
    if(initial){displayAnchor_.reset();lastPositionCompressed_=false;place(position(index),orientation(index));setMotion({0,0,0});}
    if(!initial&&b.read(index,0x3c,1)!=b.read(previous,0x3c,1))reset();
    if(u.mask&2){
        const auto current=position(index),prior=position(previous);
        // A changing compression origin can move the decoded position of a
        // stationary object. Each compressed endpoint loses less than one
        // step per axis. Do not magnify this uncertainty by the packet age.
        if(count&&lastPositionCompressed_&&u.compressedPosition&&!object_->parent&&
           time>b.readFloat(previous,0)&&simd_all(simd_abs(current-prior)<=2.f*positionStep)){
            auto anchor=displayAnchor_.value_or(prior);
            // Linux writeCompressedVector 083db6aa..083db712 truncates
            // toward zero. Retain the closest point in the new signed cell.
            for(unsigned i=0;i<3;++i){
                const float low=current[i]-(current[i]<=origin[i]?positionStep:0.f);
                const float high=current[i]+(current[i]>=origin[i]?positionStep:0.f);
                anchor[i]=std::clamp(float(anchor[i]),low,high);
            }
            displayAnchor_=anchor;
        }else displayAnchor_.reset();
        lastPositionCompressed_=u.compressedPosition;
    }
    if(!b.read(index,0x20,1)){
        if(!life.active){
            life.active=true;life.ended=false;life.detonated=0;life.firingPlayer=-1;
            if(owner_->definition()->projectile->damageType==3&&owner_->projectileServices().scoutMarker)
                scoutExpiry_=owner_->sampleProjectileLifetime();
            if(owner_->definition()->projectile->invisible)object_->updateFlags(0,0x802);
            else object_->updateFlags(0x800,0);
            object_->updateFlags(0,1);owner_->playProjectileSound(true);
            const auto& effect=owner_->definition()->projectile->startEffectTemplate;
            if(const auto& present=owner_->projectileServices().present;present&&!effect.empty()){
                VehicleWeaponEvent event;event.kind=VehicleWeaponEvent::Kind::ProjectileStart;event.owner=networkId();
                event.effect=effect;event.world=object_->worldTransform();
                if(auto* body=owner_->dynamicPhysics())event.velocity=body->linear.velocity;
                else if(auto* body=owner_->pointPhysics())event.velocity=body->linear.velocity;
                present(event);
            }
        }
    }else if(initial)reset();
    life.targetPosition=simd::float3{b.readFloat(index,0x24),b.readFloat(index,0x28),b.readFloat(index,0x2c)};
    if((u.mask&8)&&u.detonated){
        place(position(index),orientation(index));
        if(!life.ended){life.ended=true;life.detonated=1;presentDetonation();remainingUntilReset_=.2f;}
    }
    life.firingPlayer=int32_t(b.read(index,0x40));life.team=b.read(index,0x44,1);
    // setNetUpdate 0x745c0..0x7461c publishes after the target, owner and team.
    if(!b.read(index,0x20,1)&&owner_->definition()->projectile->damageType==3&&owner_->projectileServices().scoutMarker)
        owner_->projectileServices().scoutMarker(*object_,networkId(),true);
}
void ProjectileNetworkable143::predict(float time,uint32_t interpolation,uint32_t extrapolation){
    drawingAhead_=false;
    if(!owner_||state_.field1d)return;
    if(owner_->projectile()->ended)return;
    const int mode=state_.info->predictionMode();const auto newest=state_.baselineIndex;
    if(mode==0){place(position(newest),orientation(newest));setMotion({0,0,0});return;}
    if(mode!=1)return;
    auto& b=*baseline_;const auto stamp=[&](size_t i){return b.readFloat(i,0);};
    const float latest=stamp(newest);const double target=time-float(interpolation);
    drawingAhead_=target>latest&&target-latest<=extrapolation;
    float span=0;simd::float3 velocity={0,0,0};
    if(owner_->dynamicPhysics()||owner_->pointPhysics()){
        if(state_.field24>=2){
            const auto previous=(newest+15)&15u;span=latest-stamp(previous);
            if(span>0)velocity=(position(newest)-position(previous))*(1.f/(span/1000.f));
        }
        for(size_t i=0;i<3;++i)b.putFloat(newest,0x30+4*i,velocity[i]);
        setMotion(velocity);
    }
    if(target<=latest&&span<500&&state_.field24>=2&&target>=stamp(state_.field2c)){
        for(unsigned i=1;i<state_.field24;++i){
            const auto right=(state_.field2c+i)&15u,left=(right+15)&15u;
            if(target>stamp(right))continue;
            const float duration=stamp(right)-stamp(left);
            if(duration<=0||duration>=500)break;
            const float t=duration<=1.f?1.f:float((target-stamp(left))/duration);
            place(position(left)+(position(right)-position(left))*t,skeletonSlerp(orientation(left),orientation(right),t));return;
        }
    }else if(target>latest&&target-latest<=extrapolation){
        if(span==0)span=float(extrapolation);
        const auto delta=simd::float3{b.readFloat(newest,0x30),b.readFloat(newest,0x34),b.readFloat(newest,0x38)}*(span/1000.f);
        place(position(newest)+delta*float((target-latest)/span),orientation(newest));return;
    }
    place(position(newest),orientation(newest));
}
}
