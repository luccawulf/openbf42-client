// SPDX-License-Identifier: GPL-3.0-or-later
#include "soldier_networkable151.hpp"
#include "object_free_camera_owner.hpp"
#include "object_simple_owner136.hpp"
#include "object_soldier151.hpp"
#include "networkable_info.hpp"
#include "skeletal_animation.hpp"
#include "soldier_geometry151.hpp"
#include "soldier_health.hpp"
#include <cmath>
namespace bf {
namespace {
simd::float3 vec(const std::array<float,3>& v){return {v[0],v[1],v[2]};}
PositionalPhysics* linear(ObjectSimpleOwner136& owner){
    if(auto* node=owner.dynamicPhysics())return &node->linear;
    if(auto* node=owner.pointPhysics())return &node->linear;
    return nullptr;
}
}
SoldierNetworkable151::SoldierNetworkable151(FreeCameraNetworkMemory& pool,ObjectSimpleOwner136& owner):
    memory_(pool),owner_(owner),object_(owner.object()),objectBlock_(pool.allocateObject(0x58)){
    state_.pooledRelease=uint8_t(memory_.currentBlockSize()>0x34);
}
SoldierNetworkable151::~SoldierNetworkable151(){
    if(updateBlock_)memory_.releaseUpdate(updateBlock_);
    memory_.releaseObject(objectBlock_,state_.pooledRelease!=0);
}
void SoldierNetworkable151::initialize(){
    auto& soldier=*owner_.soldier();
    updateBlock_=memory_.allocateUpdate(16*0x88);
    ring_.reset(new ObjectNetworkBaselineStorage<0x88>(updateBlock_));
    for(size_t i=0;i<16;++i){
        for(size_t off=8;off<=0x34;off+=4)ring_->putFloat(i,off,0);
        for(size_t off=0x3c;off<=0x64;off+=4)ring_->putFloat(i,off,off==0x48||off==0x64?1.f:0.f);
    }
    const auto& pose=object_.parent?object_.relativeTransform():object_.worldTransform();
    const auto q=originalFreeCameraNetworkQuaternion(pose);
    for(size_t i=0;i<4;++i)ring_->putFloat(0,0x3c+i*4,q[i]);
    const auto put=[&](size_t offset,simd::float3 value){for(size_t i=0;i<3;++i)ring_->putFloat(0,offset+4*i,value[i]);};
    put(8,pose.columns[3].xyz);
    if(auto* body=linear(owner_)){put(0x14,body->velocity);put(0x20,body->acceleration);put(0x2c,body->friction);}
    ring_->put(0,0x38,soldier.motionBytes,2);
    ring_->putFloat(0,0x68,soldier.verticalLook);ring_->putFloat(0,0x6c,soldier.horizontalLook);
    for(size_t i=0;i<2;++i){
        const auto& machine=soldier.stateMachines[i];
        ring_->put(0,0x70+i*4,machine?uint32_t(machine->current):UINT32_MAX);
    }
    if(auto* armor=owner_.directArmorState())ring_->put(0,0x78,uint32_t(std::ceil(armor->hitpoints)));
    ring_->put(0,0x7c,soldier.field3c8);ring_->put(0,0x82,soldier.stateBits,2);
    ring_->put(0,0x84,soldier.onMovingObject,1);
    demand(std::none_of(soldier.inventory.begin(),soldier.inventory.end(),[](auto* item){return item!=nullptr;}),
        "Soldier baseline requires the equipped item's actual animation flag");
    ring_->put(0,0x85,0,1);state_.objectInterfacePublished=true;
}
std::unique_ptr<SoldierNetworkable151> SoldierNetworkable151::attach(ObjectSimpleOwner136& owner,const std::string& name,
        const ObjectFreeCameraNetworkServices& services){
    if(name.empty())return {};
    demand(services.infoManager&&services.classInfo,"Soldier network construction requires its registered managers");
    if(!services.infoManager())return {};
    const auto registration=services.classInfo(classId);if(!registration)return {};
    demand(registration->classId==classId&&registration->factoryAddress==0x80bff4,"Unrecognized original BFSoldierNetworkable factory");
    demand(services.memory&&owner.soldier(),"Soldier network initialization needs its level pool and actual BFSoldier");
    auto result=std::unique_ptr<SoldierNetworkable151>(new SoldierNetworkable151(*services.memory,owner));
    result->initialize();
    auto* manager=services.infoManager();demand(manager,"Soldier declaration manager disappeared during initialization");
    result->state_.info=manager->getInfo(name);if(!result->state_.info)return {};
    result->state_.priority=result->state_.info->priority();
    return result;
}
net::SoldierBaseline150 SoldierNetworkable151::controlBaseline()const{
    const auto get=[&](size_t offset){std::array<float,3> v;for(size_t i=0;i<3;++i)v[i]=ring_->readFloat(state_.baselineIndex,offset+i*4);return v;};
    return {get(8),get(0x14),get(0x20),get(0x2c)};
}
net::SoldierUpdate150 SoldierNetworkable151::decode(net::NetworkBitReader& bits,const std::array<float,3>& origin,
        float time,bool full,const std::optional<net::SoldierBaseline150>& baseline)const{
    demand(std::isfinite(time),"Invalid soldier network timestamp");
    const auto& data=*owner_.definition()->soldierSkeleton;
    net::SoldierWireContext150 context;context.origin=origin;context.baseline=baseline;context.fullPrecision=full;
    if(data.turnAngles)context.horizontalLookLimit=std::max(std::fabs(data.turnAngles->x),std::fabs(data.turnAngles->y));
    if(data.pointAngles)context.verticalLookLimit=std::max(std::fabs(data.pointAngles->x),std::fabs(data.pointAngles->y));
    if(data.animations&&!data.animations->states.empty())context.animationStateCount=uint32_t(data.animations->states.size());
    if(auto* armor=owner_.directArmorState())context.maximumHitpoints=uint32_t(armor->maxHitpoints);
    auto result=readSoldierNetworkUpdate150(bits,context);
    for(const auto id:{result.lowerState,result.upperState})if(id)
        demand(context.animationStateCount&&*id<*context.animationStateCount,"Soldier replica animation index exceeds its shared state table");
    return result;
}
void SoldierNetworkable151::validate(net::NetworkBitReader& source,const std::array<float,3>& origin,float time,
        bool full,const std::optional<net::SoldierBaseline150>& base,std::optional<std::array<float,3>>* receivedVelocity)const{
    auto next=source;const auto update=decode(next,origin,time,full,base);
    if(receivedVelocity)*receivedVelocity=update.velocity;
    source=next;
}
void SoldierNetworkable151::forceItem(uint32_t raw){
    auto& soldier=*owner_.soldier();
    const int slot=int(int8_t(raw));
    if(soldier.selectReplicatedItem){soldier.selectReplicatedItem(slot);return;}
    if(slot==int32_t(soldier.field3c8)||(soldier.stateMachines[0]&&(soldier.stateMachines[0]->flags()&2)))return;
    if(slot<1||size_t(slot)>=soldier.inventory.size()){soldier.field3c8=uint32_t(slot);return;}
    demand(!soldier.inventory[size_t(slot)],"Equipped network item requires its actual enable and animation owners");
    // A valid empty slot retains the previous selection (db054).
}
void SoldierNetworkable151::setSoldierState(uint16_t bits){
    auto& soldier=*owner_.soldier();
    owner_.setSoldierParachuting((bits&0x10)!=0);
    soldier.recoilState=(bits>>8)&31;soldier.stateBits=bits;
}
void SoldierNetworkable151::setSoldierHealth(uint32_t hp){
    auto* armor=owner_.directArmorState();auto& soldier=*owner_.soldier();
    const float damage=armor->hitpoints-float(hp);
    armor->setHitpoints(float(hp));
    if(damage!=0){
        const auto& lower=soldier.stateMachines[0];
        const unsigned flags=lower?lower->flags():0;
        const std::string name=lower?lower->name():std::string();
        SoldierDamageHit hit;
        if(auto geometry=soldier.hitGeometry.lock();geometry&&soldier.collision)
            hit=soldierDamageHit(object_.worldTransform().columns[2].xyz,geometry->lastBone,soldier.collision->find("Bip01 Head"),geometry->lastWorldDelta);
        const auto action=soldierDamageAnimation(soldier.dead,armor->destroyed,damage,soldierPose(flags),flags,
            object_.parent!=nullptr,soldier.stateBits&0x10,name=="Lb_ParachuteFall",
            name=="Lb_ExplosionForward"||name=="Lb_ExplosionBackward",hit.back,hit.head,soldier.animationRandom);
        const auto& states=owner_.definition()->soldierSkeleton->animations;
        if(states)for(size_t i=0;i<2;++i){
            const auto& target=i?action.upper:action.lower;
            const int id=target.empty()?-1:states->find(target);
            if(id>=0&&soldier.stateMachines[i])soldier.stateMachines[i]->setCurrent(id);
        }
    }
    soldier.dead=armor->hitpoints<=0;
}
void SoldierNetworkable151::receive(net::NetworkBitReader& source,const std::array<float,3>& origin,float time,
        bool initial,bool full,const std::optional<net::SoldierBaseline150>& base,uint8_t& movingFlag){
    auto next=source;const auto u=decode(next,origin,time,full,base);
    if(u.acceleration)movingFlag=uint8_t(u.onMovingObject);
    initial=(initial&&!u.onMovingObject)||state_.field1d;
    state_.field1d=0;
    if(initial)state_.field24=0;
    if(!state_.field24){state_.baselineIndex=0;state_.field2c=0;}
    else{
        const size_t previous=state_.baselineIndex;
        state_.baselineIndex=(previous+1)&15;
        if(state_.field24==16){state_.field2c=(state_.field2c+1)&15;--state_.field24;}
        ring_->copySample(state_.baselineIndex,previous);
    }
    ++state_.field24;
    const size_t slot=state_.baselineIndex;
    auto& r=*ring_;
    r.putFloat(slot,4,time);r.put(slot,0x84,u.onMovingObject,1);
    if(awaitingDismountPosition_&&u.position&&!object_.parent){
        // Keep the copied sparse baseline. The first position after exit is
        // sample one for prediction, irrespective of how far the vehicle drove.
        state_.field24=1;state_.field2c=uint32_t(slot);
        currentInterpolation_=-1;state_.field44=-1;
        awaitingDismountPosition_=false;
    }
    const auto put=[&](size_t off,const auto& value){if(value)for(size_t i=0;i<value->size();++i)r.putFloat(slot,off+i*4,(*value)[i]);};
    put(8,u.position);put(0x14,u.velocity);put(0x20,u.acceleration);put(0x2c,u.friction);put(0x3c,u.rotation);
    if(u.verticalLook)r.putFloat(slot,0x68,*u.verticalLook);
    if(u.horizontalLook)r.putFloat(slot,0x6c,*u.horizontalLook);
    if(u.lowerState)r.put(slot,0x70,*u.lowerState);
    if(u.upperState)r.put(slot,0x74,*u.upperState);
    if(u.hitpoints)r.put(slot,0x78,*u.hitpoints);
    if(u.field3c8)r.put(slot,0x7c,*u.field3c8);
    // The two motion bytes are a raw byte array with no PPC endian swap.
    if(u.motionBytes){r.put(slot,0x38,*u.motionBytes&255,1);r.put(slot,0x39,*u.motionBytes>>8,1);}
    if(u.stateBits)r.put(slot,0x82,*u.stateBits,2);
    if(u.itemFlag)r.put(slot,0x85,*u.itemFlag,1);
    auto& soldier=*owner_.soldier();
    auto* body=linear(owner_);
    const auto animation=[&](size_t index,uint32_t id){soldier.stateMachines[index]->setCurrent(int(id));};
    if(initial||u.onMovingObject){
        if(!object_.parent&&!awaitingDismountPosition_){
            const simd::float4 q{r.readFloat(slot,0x3c),r.readFloat(slot,0x40),r.readFloat(slot,0x44),r.readFloat(slot,0x48)};
            auto pose=skeletonQuaternionMatrix(q);pose.columns[3].xyz=vec(controlBaseline().position);
            object_.setRootAbsoluteTransformation(pose);if(body)body->position=pose.columns[3].xyz;
        }
        if(u.verticalLook)soldier.verticalLook=*u.verticalLook;
        if(u.horizontalLook)soldier.horizontalLook=*u.horizontalLook;
        if(u.motionBytes)soldier.motionBytes=*u.motionBytes;
        if(!state_.field14&&u.lowerState)animation(0,*u.lowerState);
        if(body){
            if(u.velocity)body->velocity=vec(*u.velocity);
            if(u.acceleration)body->acceleration=vec(*u.acceleration);
            if(u.friction)body->friction=vec(*u.friction);
            body->rotationalFriction={0,0,0};
            if(auto* dyn=owner_.dynamicPhysics()){dyn->rotationalSpeed={0,0,0};dyn->rotationalAcceleration={0,0,0};}
        }
    }
    if(!state_.field14){
        if(u.upperState&&!u.acceleration)animation(1,*u.upperState);
        if(u.hitpoints)setSoldierHealth(*u.hitpoints);
        if(u.field3c8)forceItem(*u.field3c8);
        if(u.stateBits)setSoldierState(*u.stateBits);
    }
    owner_.setSoldierWornPartActive(u.itemFlag.value_or(false)); // 0x69154..69190.
    source=next;
}
void SoldierNetworkable151::predict(float time,uint32_t interpolation,uint32_t extrapolation,uint32_t globalMode,
        const Landing* landing){
    if(state_.field1d||awaitingDismountPosition_)return;
    demand(std::isfinite(time),"Invalid soldier prediction clock");
    auto& r=*ring_;auto& soldier=*owner_.soldier();
    const size_t newest=state_.baselineIndex;
    const auto xyz=[&](size_t slot,size_t off)->V3{return {r.readFloat(slot,off),r.readFloat(slot,off+4),r.readFloat(slot,off+8)};};
    const auto rotation=[&](size_t slot)->simd::float4{return {r.readFloat(slot,0x3c),r.readFloat(slot,0x40),r.readFloat(slot,0x44),r.readFloat(slot,0x48)};};
    const auto stamp=[&](size_t slot){return r.readFloat(slot,4);};
    const bool moving=r.read(newest,0x84,1)!=0;
    int mode=state_.info->predictionMode();if(mode==1&&globalMode==2)mode=2;
    if(!moving&&(mode<0||mode>2))return;
    auto* body=linear(owner_);
    const auto place=[&](V3 p,simd::float4 q){
        if(object_.parent)return;
        if(moving){
            if(!object_.setPhysicsPosition(p))return;
        }else{
            auto pose=skeletonQuaternionMatrix(q);
            pose.columns[3].xyz=p;object_.setRootAbsoluteTransformation(pose);
        }
        if(body)body->position=p;
    };
    if(!moving){
        auto sampleAnimation=[&](unsigned index){
            const int id=int32_t(r.read(newest,0x70+4*index));
            if(id>=0&&soldier.stateMachines[index])soldier.stateMachines[index]->setCurrent(id);
        };
        sampleAnimation(0);
        if(mode!=1||(owner_.directArmorState()&&owner_.directArmorState()->hitpoints<=0))sampleAnimation(1);
        if(mode<=1)setSoldierState(uint16_t(r.read(newest,0x82,2)));
        if(mode==1)forceItem(r.read(newest,0x7c));
        if(body){
            // Modes 0/2 clear linear speed unconditionally. Mode 1 calls
            // getIsMobile before clearing it (66a20); both native mobile
            // node owners here return true, a StaticPhysicsNode has no state.
            body->velocity={0,0,0};
            body->acceleration=body->friction=body->rotationalFriction={0,0,0};
            if(auto* node=owner_.dynamicPhysics())node->rotationalAcceleration=node->rotationalSpeed={0,0,0};
        }
        soldier.verticalLook=r.readFloat(newest,0x68);soldier.horizontalLook=r.readFloat(newest,0x6c);
        if(mode==0){place(xyz(newest,8),rotation(newest));return;}
    }
    V3 velocity=xyz(newest,0x14);
    float interval=0;
    if(body&&(moving||mode==1)){
        velocity={0,0,0};
        if(state_.field24>=2){
            const size_t previous=(newest+15)&15;
            interval=stamp(newest)-stamp(previous);
            // The moving-support branch permits a negative snapshot interval
            // (66390..663cc). Ordinary PMLinear explicitly rejects it.
            if(moving?interval!=0:interval>0)
                velocity=(xyz(newest,8)-xyz(previous,8))*(1.f/(interval/1000.f));
        }
        for(size_t k=0;k<3;++k)r.putFloat(newest,0x14+4*k,velocity[k]);
    }
    const float target=time-float(interpolation);
    if(target>stamp(newest)){
        const double beyond=double(target)-stamp(newest);
        if(beyond<=extrapolation){
            const float span=interval==0?float(extrapolation):interval;
            const V3 displacement=!moving&&mode==2?velocity:velocity*(span/1000.f);
            const float fraction=float(beyond/(!moving&&mode==2?double(extrapolation):double(span)));
            const V3 from=xyz(newest,8);
            V3 projected=from+displacement*fraction;
            // The last two moving-support samples can both predate touchdown.
            // Only constrain a downward extrapolation crossing the actual solved
            // support plane. Never edit the ring, interpolation or a server pose.
            if(moving&&landing&&projected.y<from.y&&
               simd_dot(from-landing->position,landing->normal)>=0&&
               simd_dot(projected-landing->position,landing->normal)<0)
                projected=landing->position;
            place(projected,rotation(newest));
            if(!moving&&mode==1){currentInterpolation_=-1;state_.field44=1;}
            return;
        }
    }else if(state_.field24>=2&&stamp(state_.field2c)<=target){
        size_t left=state_.field2c;
        for(size_t i=1;i<state_.field24;++i){
            const size_t right=(state_.field2c+i)&15;
            if(stamp(right)<target){left=right;continue;}
            const float span=stamp(right)-stamp(left);
            const bool cubic=!moving&&mode==2;
            if(cubic&&(state_.field24<4||left==state_.field2c||right==newest))break;
            if(span<=0||(!cubic&&span>=500.f))break;
            const float t=!cubic&&span<=1.f?1.f:float((double(target)-stamp(left))/span);
            const V3 a=xyz(left,8),b=xyz(right,8);
            V3 p;
            if(cubic){
                const float square=t*t,cube=square*t,h=3.f*square-2.f*cube;
                const float h0=1.f+(2.f*cube-3.f*square),hl=t+std::fma(-2.f,square,cube),hr=cube-square;
                p=((a*h0+b*h)+(a-xyz((left+15)&15,8))*hl)+(xyz((right+1)&15,8)-b)*hr;
            }else p=a+(b-a)*t;
            if(!moving){
                if(mode==1&&currentInterpolation_!=int(left)){
                    const auto& pose=object_.parent?object_.relativeTransform():object_.worldTransform();
                    const auto q=originalFreeCameraNetworkQuaternion(pose);
                    for(size_t k=0;k<3;++k)r.putFloat(left,0x4c+k*4,pose.columns[3][k]);
                    for(size_t k=0;k<4;++k)r.putFloat(left,0x58+k*4,q[k]);
                }
                const auto mix=[&](size_t offset){const float start=r.readFloat(left,offset);return std::fma(t,r.readFloat(right,offset)-start,start);};
                soldier.verticalLook=mix(0x68);soldier.horizontalLook=mix(0x6c);
                if(mode==1){currentInterpolation_=int(left);state_.field44=2;}
            }
            place(p,moving?rotation(newest):skeletonSlerp(rotation(left),rotation(right),t));return;
        }
    }
    place(xyz(newest,8),rotation(newest));
    if(!moving&&mode==1){currentInterpolation_=-1;state_.field44=0;}
}
}
