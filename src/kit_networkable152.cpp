// SPDX-License-Identifier: GPL-3.0-or-later
#include "kit_networkable152.hpp"
#include "network_bitstream.hpp"
#include "object_initialization.hpp"
#include "skeletal_animation.hpp"
#include <cstring>
#include <new>
namespace bf {
ItemNetworkable237::ItemNetworkable237(FreeCameraNetworkMemory& memory,ObjectNode& object,ObjectKitItem151& item,const ObjectItemTemplate151& definition)
    :VehiclePartNetworkable150(object),memory_(memory),item_(item),definition_(definition),allocation_(memory.allocateObject(0x50)){
    state_.pooledRelease=uint8_t(memory.currentBlockSize()>0x34);
}
ItemNetworkable237::~ItemNetworkable237(){
    if(samples_){samples_->~Ring();memory_.releaseUpdate(reinterpret_cast<uint8_t*>(samples_));}
    memory_.releaseObject(allocation_,state_.pooledRelease!=0);
}
namespace {
bool inventoryFactory(const ObjectFreeCameraNetworkServices& services,uint32_t id,uint32_t address){
    demand(bool(services.infoManager),"Inventory network construction requires its declaration manager");
    if(!services.infoManager())return false;
    demand(bool(services.classInfo),"Inventory network construction requires its class registry");
    const auto factory=services.classInfo(id);if(!factory)return false;
    demand(factory->classId==id&&factory->factoryAddress==address&&services.memory,"Missing original inventory network factory or pools");
    return true;
}
}
std::unique_ptr<KitNetworkable152> KitNetworkable152::attach(ObjectNode& object,const std::string& name,
    const ObjectFreeCameraNetworkServices& services,ObjectKitItem151& item,const ObjectKitTemplate151& definition){
    if(name.empty()||!inventoryFactory(services,classId,0x80bc1c))return {};
    auto result=std::unique_ptr<KitNetworkable152>(new KitNetworkable152(*services.memory,object,item,definition));
    if(!result->initialize(name,services))return {};
    return result;
}
std::unique_ptr<ItemNetworkable237> ItemNetworkable237::attach(ObjectNode& object,const std::string& name,
    const ObjectFreeCameraNetworkServices& services,ObjectKitItem151& item,const ObjectItemTemplate151& definition){
    if(name.empty()||!inventoryFactory(services,classId,0x80c180))return {};
    auto result=std::unique_ptr<ItemNetworkable237>(new ItemNetworkable237(*services.memory,object,item,definition));
    if(!result->initialize(name,services))return {};
    return result;
}
bool ItemNetworkable237::initialize(const std::string& name,const ObjectFreeCameraNetworkServices& services){
    state_.objectInterfacePublished=true;
    samples_=new(memory_.allocateUpdate(sizeof(Ring))) Ring{};
    auto& seed=samples_->front();
    const auto& pose=object_.parent?object_.relativeTransform():object_.worldTransform();
    for(unsigned i=0;i<3;++i)seed.position[i]=pose.columns[3][i];
    seed.owner=item_.ownerId;seed.type=item_.type;seed.enabled=item_.enabled;seed.team=item_.team;
    const auto* manager=services.infoManager();demand(manager,"Inventory declaration manager disappeared during initialization");
    state_.info=manager->getInfo(name);if(!state_.info)return false;
    state_.priority=state_.info->priority();return true;
}
unsigned ItemNetworkable237::read(net::NetworkBitReader& bits,Sample& sample)const{
    // 0x6d8d4 Item uses raw words. 0x6e520 Kit omits type, then packs
    // owner and team with a +1 bias. Normalize the mask after reading it.
    const unsigned width=maskWidth();
    const auto wire=bits.readUnsigned(width);
    const unsigned mask=width==4?((wire&3)|((wire&12)<<1)):wire;
    if(mask&1)for(auto& axis:sample.position){
        const auto raw=bits.readUnsigned(32);std::memcpy(&axis,&raw,sizeof axis);
        demand(std::isfinite(axis),"Nonfinite remote inventory position");
    }
    if(mask&2)sample.owner=width==4?int32_t(bits.readUnsigned(9))-1:int32_t(bits.readUnsigned(32));
    if(mask&4)sample.type=int32_t(bits.readUnsigned(32));
    if(mask&8)sample.enabled=bits.readBool();
    if(mask&16)sample.team=width==4?int32_t(bits.readUnsigned(4))-1:int32_t(bits.readUnsigned(32));
    return mask;
}
void ItemNetworkable237::validate(net::NetworkBitReader& bits)const{
    auto next=bits;Sample sample;read(next,sample);bits=next;
}
void ItemNetworkable237::receive(net::NetworkBitReader& bits,float time,bool initial){
    const uint32_t count=(initial||state_.field1d||info()->predictionMode()==3)?0:state_.field24;
    const auto previous=count?state_.baselineIndex:0u;
    const auto index=count?((previous+1)&15u):0u;
    auto sample=(*samples_)[previous];auto next=bits;
    const auto mask=read(next,sample);
    if(mask&1){
        const auto& matrix=object_.parent?object_.relativeTransform():object_.worldTransform();
        auto pose=skeletonQuaternionMatrix(originalFreeCameraNetworkQuaternion(matrix));
        for(unsigned i=0;i<3;++i)pose.columns[3][i]=sample.position[i];
        if(object_.parent)originalSetObjectRelativeTransformation(object_,pose);else object_.setRootAbsoluteTransformation(pose);
    }
    if(mask&2){
        // A carried flag follows its carrier on this client only (RemoteGameWorld::updateCarriedFlags).
        // When an update frees it without a position, the server never moved it (a captured flag goes
        // back to its pole), so it belongs at its last networked position again (0.20.1).
        if(object_.templateClass==0x949a){
            const auto& matrix=object_.parent?object_.relativeTransform():object_.worldTransform();
            if(item_.ownerId<0&&sample.owner>=0)restPose_=matrix; // still where the server put it
            else if(item_.ownerId>=0&&sample.owner<0&&!(mask&1)){
                auto pose=restPose_;
                for(unsigned i=0;i<3;++i)pose.columns[3][i]=sample.position[i];
                if(object_.parent)originalSetObjectRelativeTransformation(object_,pose);else object_.setRootAbsoluteTransformation(pose);
            }
        }
        item_.ownerId=sample.owner;
    }
    if(mask&4)item_.type=sample.type;
    if((mask&8)&&item_.enabled!=sample.enabled){
        item_.enabled=sample.enabled;
        if(sample.enabled){object_.updateFlags(0,1);object_.updateFrequencyType=0;}
        else object_.updateFlags(1,0);
    }
    // Keep the wire sample even when Item::setTeam leaves the live item unchanged.
    if((mask&16)&&definition_.teamChange.value_or(false))item_.team=sample.team;
    sample.time=time;(*samples_)[index]=sample;
    state_.field30=uint32_t(bits.position());state_.field1d=0;
    if(!count)state_.field2c=0;else if(count==16)state_.field2c=(state_.field2c+1)&15;
    state_.baselineIndex=index;state_.field24=std::min(count+1,16u);bits=next;
}
}
