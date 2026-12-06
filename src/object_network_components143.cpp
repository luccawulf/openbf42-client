// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_network_components143.hpp"
#include "rotational_networkable150.hpp"
#include "spring_networkable151.hpp"
#include "firearm_networkable151.hpp"
#include "kit_networkable152.hpp"
#include "control_point_networkable.hpp"
#include "objective_networkable161.hpp"
#include "item_networkable161.hpp"
namespace bf {
std::optional<ObjectNetworkableClassInfo> originalClientNetworkClass150(uint32_t id){
    switch(id){
        case ControlPointNetworkable::classId:return ObjectNetworkableClassInfo{id,0x80b6b4};
        case ObjectiveNetworkable161::classId:return ObjectNetworkableClassInfo{id,0x80b2d8};
        case FreeCameraNetworkable::classId:return ObjectNetworkableClassInfo{id,0x80c55c};
        case SimpleObjectNetworkable::classId:return ObjectNetworkableClassInfo{id,0x80c938};
        case RotationalNetworkable150::classId:return ObjectNetworkableClassInfo{id,0x80c6e8};
        case FirearmNetworkable151::classId:return ObjectNetworkableClassInfo{id,0x80b840};
        case KitNetworkable152::classId:return ObjectNetworkableClassInfo{id,0x80bc1c};
        case SpringNetworkable151::classId:return ObjectNetworkableClassInfo{id,0x80c30c};
        case EngineNetworkable150::classId:return ObjectNetworkableClassInfo{id,0x80b528};
        case PlayerControlNetworkable::classId:return ObjectNetworkableClassInfo{id,0x80bda8};
        case ProjectileNetworkable143::classId:return ObjectNetworkableClassInfo{id,0x80b9cc};
        case SoldierNetworkable151::classId:return ObjectNetworkableClassInfo{id,0x80bff4};
        case ItemNetworkable161::classId:return ObjectNetworkableClassInfo{id,ItemNetworkable161::factoryAddress};
        default:return {};
    }
}
ObjectNetworkComponents143::ObjectNetworkComponents143(ObjectFreeCameraNetworkServices s,
    std::function<ObjectSimpleOwner136*(ObjectNode&)> owner,std::function<uint8_t()> frames):services_(std::move(s)),framesBeforeSleep_(std::move(frames)),owner_(std::move(owner)){
    demand(bool(owner_),"Object network factory requires the actual constructor owner lookup");
}
void ObjectNetworkComponents143::construct(ObjectNode& object){
    auto* owner=owner_(object);demand(owner,"Object network factory cannot find its actual composite owner");
    const auto d=owner->definition();demand(d&&owner->allocatedObject()==&object,"Mismatched object network factory owner");
    demand(!present(object),"Repeated concrete object network initialization is not admitted");
    if(d->objective){
        if(auto part=ObjectiveNetworkable161::attach(*owner,services_))parts_.emplace(&object,std::move(part));
        return;
    }
    if(d->controlPoint){
        if(auto part=ControlPointNetworkable::attach(*owner,services_))parts_.emplace(&object,std::move(part));
        return;
    }
    if(d->soldierSkeleton){
        if(auto soldier=SoldierNetworkable151::attach(*owner,d->networkableInfo,services_))soldiers_.emplace(&object,std::move(soldier));
        return;
    }
    if(d->templateClass==0x9495){
        demand(owner->projectile()&&d->projectile,"Projectile network factory requires its completed derived constructor");
        if(auto result=ProjectileNetworkable143::attach(object,d->networkableInfo,services_,*owner->projectile(),d->projectile->damageType)){
            result->bindOwner(*owner);projectiles_.emplace(&object,std::move(result));
        }
        return;
    }
    // These concrete classes inherit RotationalBundle::initNetworkableComp.
    if(d->templateClass==0x947d||d->landingGear||d->wing||d->floater){
        auto* rotation=owner->rotational();
        demand(rotation&&d->rotational,"Rotational network initialization requires an actual rotational owner");
        if(auto part=RotationalNetworkable150::attach(object,d->networkableInfo,services_,*rotation,*d->rotational))
            parts_.emplace(&object,std::move(part));
        return;
    }
    if(d->kit){
        auto* item=owner->kitItem();demand(item,"Kit network initialization requires the concrete inventory item");
        if(auto part=KitNetworkable152::attach(object,d->networkableInfo,services_,*item,*d->kit))
            parts_.emplace(&object,std::move(part));
        return;
    }
    if(d->firearms){
        auto* weapon=owner->firearm();demand(weapon,"FireArms network factory requires the concrete weapon");
        if(auto part=FirearmNetworkable151::attach(object,d->networkableInfo,services_,*weapon))parts_.emplace(&object,std::move(part));
        return;
    }
    if(d->spring){
        auto* state=owner->spring();demand(state,"Spring networking requires its constructed suspension");
        if(auto part=SpringNetworkable151::attach(object,d->networkableInfo,services_,*state))parts_.emplace(&object,std::move(part));
        return;
    }
    if(d->engine){
        auto* drive=owner->engine();auto* rotation=owner->rotational();
        demand(drive&&rotation&&d->rotational,"Engine networking requires its actual physical and rotational owners");
        if(auto engine=EngineNetworkable150::attach(object,d->networkableInfo,services_,drive->state(),*rotation,*d->rotational))
            parts_.emplace(&object,std::move(engine));
        return;
    }
    // A plain Item or a CTF Flag keeps Item::initNetworkableComp 0x54ddc0 (0.20.0).
    if(d->templateClass==0x949a||d->templateClass==0x9492){
        auto* item=owner->kitItem();demand(item,"Item network initialization requires the concrete item state");
        if(auto part=ItemNetworkable161::attach(object,d->networkableInfo,services_,*item))parts_.emplace(&object,std::move(part));
        return;
    }
    if(!d->kitPart&&d->templateClass!=0x947e&&d->templateClass!=0x9471&&d->templateClass!=0x9474&&
       d->templateClass!=0x9475&&d->templateClass!=0xc4c2)
        throw std::runtime_error(d->source.file+":"+std::to_string(d->source.line)+": "+
            d->type+" "+d->name+" requires its original network class");
    if(d->templateClass==0xc4c2){
        demand(owner->pco(),"PCO network selection requires its actual initialized position");
        if(object.parent){
            if(auto result=PlayerControlNetworkable::attach(object,d->networkableInfo,services_))
                positions_.emplace(&object,std::move(result));
            return;
        }
    }
    demand(!owner->pointPhysics(),"SimpleObject network receiver requires the actual PointPhysics virtual bindings");
    auto result=SimpleObjectNetworkable::attachObject(object,d->networkableInfo,services_,owner->dynamicPhysics(),owner->directArmorState());
    if(!result)return;
    SimpleObjectNetworkReceiveServices receive;receive.dynamicBody=owner->dynamicPhysics();receive.armor=owner->directArmorState();
    receive.framesBeforeSleep=framesBeforeSleep_;
    receive.writeObjectField10a=[owner](uint8_t value){owner->setNetworkByte(value);};
    result->bindReceiveServices(std::move(receive));simple_.emplace(&object,std::move(result));
}
void ObjectNetworkComponents143::unregisterKitWeapon(ObjectNode& object)const{
    auto* weapon=vehiclePart(object);demand(weapon,"Kit needs its child's actual FireArms network component");
    if(services_.removeRegisteredObject)services_.removeRegisteredObject(weapon->networkId());
    else demand(weapon->networkId()==0,"Kit has a published child without its network manager");
}
void ObjectNetworkComponents143::remove(ObjectNode& object){simple_.erase(&object);positions_.erase(&object);parts_.erase(&object);projectiles_.erase(&object);soldiers_.erase(&object);}
bool ObjectNetworkComponents143::present(ObjectNode& object)const{return simple_.count(&object)||positions_.count(&object)||parts_.count(&object)||projectiles_.count(&object)||soldiers_.count(&object);}
SoldierNetworkable151* ObjectNetworkComponents143::soldier(ObjectNode& object)const{const auto i=soldiers_.find(&object);return i==soldiers_.end()?nullptr:i->second.get();}
VehiclePartNetworkable150* ObjectNetworkComponents143::vehiclePart(ObjectNode& object)const{
    const auto i=parts_.find(&object);return i==parts_.end()?nullptr:i->second.get();
}
PlayerControlNetworkable* ObjectNetworkComponents143::position(ObjectNode& object)const{
    const auto i=positions_.find(&object);return i==positions_.end()?nullptr:i->second.get();
}
SimpleObjectNetworkable* ObjectNetworkComponents143::simple(ObjectNode& object)const{const auto i=simple_.find(&object);return i==simple_.end()?nullptr:i->second.get();}
void ObjectNetworkComponents143::advanceProjectileMessages(float seconds){
    for(auto& entry:projectiles_)entry.second->advanceMessages(seconds);
}
ProjectileNetworkable143* ObjectNetworkComponents143::projectile(ObjectNode& object)const{const auto i=projectiles_.find(&object);return i==projectiles_.end()?nullptr:i->second.get();}
}
