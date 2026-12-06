// SPDX-License-Identifier: GPL-3.0-or-later
#include "item_networkable161.hpp"
#include "network_bitstream.hpp"
#include "object_initialization.hpp"
#include "skeletal_animation.hpp"
#include <new>
namespace bf {
ItemNetworkable161::ItemNetworkable161(FreeCameraNetworkMemory& memory,ObjectNode& object,ObjectKitItem151& item)
    :VehiclePartNetworkable150(object),memory_(memory),item_(item),allocation_(memory.allocateObject(0x50)){
    state_.pooledRelease=uint8_t(memory.currentBlockSize()>0x34);
}
ItemNetworkable161::~ItemNetworkable161(){
    if(samples_){samples_->~Ring();memory_.releaseUpdate(reinterpret_cast<uint8_t*>(samples_));}
    memory_.releaseObject(allocation_,state_.pooledRelease!=0);
}
std::unique_ptr<ItemNetworkable161> ItemNetworkable161::attach(ObjectNode& object,const std::string& name,
    const ObjectFreeCameraNetworkServices& services,ObjectKitItem151& item){
    // Item::initNetworkableComp 0x54ddc0: only a template with a networkable info.
    if(name.empty())return {};
    demand(bool(services.infoManager),"Item network construction requires its declaration manager");
    if(!services.infoManager())return {};
    demand(bool(services.classInfo),"Item network construction requires its class registry");
    const auto factory=services.classInfo(classId);if(!factory)return {};
    demand(factory->classId==classId&&factory->factoryAddress==factoryAddress&&services.memory,"Missing original Item network factory or pools");
    auto result=std::unique_ptr<ItemNetworkable161>(new ItemNetworkable161(*services.memory,object,item));
    result->state_.objectInterfacePublished=true;
    result->samples_=new(services.memory->allocateUpdate(sizeof(Ring))) Ring{};
    auto& seed=result->samples_->front();
    const auto& pose=object.parent?object.relativeTransform():object.worldTransform();
    for(unsigned i=0;i<3;++i)seed.position[i]=pose.columns[3][i];
    result->restPose_=pose;
    seed.owner=item.ownerId;seed.enabled=item.enabled;seed.team=item.team;
    const auto* manager=services.infoManager();demand(manager,"Item declaration manager disappeared during initialization");
    result->state_.info=manager->getInfo(name);if(!result->state_.info)return {};
    result->state_.priority=result->state_.info->priority();return result;
}
void ItemNetworkable161::validate(net::NetworkBitReader& bits)const{
    auto next=bits;ItemNetworkSample sample;readItemNetworkSample(next,sample);bits=next;
}
void ItemNetworkable161::receive(net::NetworkBitReader& bits,float time,bool initial){
    const uint32_t count=(initial||state_.field1d||info()->predictionMode()==3)?0:state_.field24;
    const auto previous=count?state_.baselineIndex:0u;
    const auto index=count?((previous+1)&15u):0u;
    auto sample=(*samples_)[previous];auto next=bits;
    const auto mask=readItemNetworkSample(next,sample);
    demand(itemNetworkPositionValid(sample),"Nonfinite remote item position");
    if(mask&1){
        // 0x55dcaf..0x55dce4: the new position keeps the object's rotation.
        const auto& matrix=object_.parent?object_.relativeTransform():object_.worldTransform();
        auto pose=skeletonQuaternionMatrix(originalFreeCameraNetworkQuaternion(matrix));
        for(unsigned i=0;i<3;++i)pose.columns[3][i]=sample.position[i];
        if(object_.parent)originalSetObjectRelativeTransformation(object_,pose);else object_.setRootAbsoluteTransformation(pose);
    }
    if(mask&2){
        const auto previousOwner=item_.ownerId;
        auto& matrix=object_.parent?object_.relativeTransform():object_.worldTransform();
        if(previousOwner<0&&sample.owner>=0)restPose_=matrix; // still where the server put it
        if(itemReleasedWithoutPosition(mask,previousOwner,sample.owner)){
            // The carry moved it on this client only; put it back.
            auto pose=restPose_;
            for(unsigned i=0;i<3;++i)pose.columns[3][i]=sample.position[i];
            if(object_.parent)originalSetObjectRelativeTransformation(object_,pose);else object_.setRootAbsoluteTransformation(pose);
        }
        item_.ownerId=sample.owner;
    }
    if((mask&8)&&item_.enabled!=sample.enabled){
        item_.enabled=sample.enabled;
        if(sample.enabled){object_.updateFlags(0,1);object_.updateFrequencyType=0;}
        else object_.updateFlags(1,0);
    }
    if(mask&16)item_.team=sample.team;
    sample.time=time;(*samples_)[index]=sample;
    state_.field30=uint32_t(bits.position());state_.field1d=0;
    if(!count)state_.field2c=0;else if(count==16)state_.field2c=(state_.field2c+1)&15;
    state_.baselineIndex=index;state_.field24=std::min(count+1,16u);bits=next;
}
}
