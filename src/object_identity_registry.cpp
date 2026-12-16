// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_identity_registry.hpp"
#include "binary.hpp"
namespace bf {
uint32_t originalNextObjectId(uint32_t& last) noexcept {return ++last;}
uint32_t ObjectIdentityRegistry::getNewID() noexcept {return originalNextObjectId(lastAllocated_);}
void ObjectIdentityRegistry::constructIdentity(ObjectIdentityEntry& entry){
    demand(entry.object,"Missing original base object identity");
    entry.id=getNewID();
    registerObject(entry);
}
void ObjectIdentityRegistry::registerObject(const ObjectIdentityEntry& entry){
    demand(entry.object,"Missing object registration pointer");
    auto prior=registered_.find(entry.id);
    if(prior!=registered_.end()&&prior->second==entry.object)return;
    const auto added=idsByObject_.emplace(entry.object,entry.id);
    if(prior==registered_.end()){
        try{registered_.emplace(entry.id,entry.object);}
        catch(...){idsByObject_.erase(added);throw;}
    }else{
        eraseReverse(prior->second,entry.id);
        prior->second=entry.object; // Assignment, not unique insertion.
    }
}
void ObjectIdentityRegistry::eraseReverse(const ObjectNode* object,uint32_t id) noexcept{
    auto [i,end]=idsByObject_.equal_range(object);
    for(;i!=end;++i)if(i->second==id){idsByObject_.erase(i);break;}
}
std::optional<uint32_t> ObjectIdentityRegistry::registeredId(const ObjectNode& object) const noexcept{
    auto [i,end]=idsByObject_.equal_range(&object);
    std::optional<uint32_t> first;
    for(;i!=end;++i)if(!first||i->second<*first)first=i->second;
    return first;
}
void ObjectIdentityRegistry::unregisterObject(const ObjectIdentityEntry& entry){
    demand(entry.object,"Missing object unregistration pointer");
    for(auto*& object:queued_)if(object==entry.object)object=nullptr;
    // Erase by ID even if the original pointer has since been replaced.
    if(auto i=registered_.find(entry.id);i!=registered_.end()){
        eraseReverse(i->second,i->first);
        registered_.erase(i);
    }
}
void ObjectIdentityRegistry::refreshGridObject(ObjectNode& object){queued_.push_back(&object);}
void ObjectIdentityRegistry::addObjectToPrecache(const ObjectTemplateDeclaration* definition){
    // ObjectManager83320c inserts at end; duplicates and null entries survive.
    precache_.push_back(definition);
}
uint8_t ObjectIdentityRegistry::addObjectSpawner(const ObjectIdentityEntry& entry){
    demand(registeredObject(entry.id)==entry.object&&entry.object,"Spawner registration requires an actual object ID");
    spawners_.emplace(entry.id,entry.object);
    return uint8_t(spawners_.size()-1); // ObjectSpawner::init stores only the low byte.
}
void ObjectIdentityRegistry::removeObjectSpawner(const ObjectIdentityEntry& entry){
    spawners_.erase(entry.id);
}
void ObjectIdentityRegistry::addSupplyDepot(const ObjectIdentityEntry& entry){
    demand(registeredObject(entry.id)==entry.object&&entry.object,"SupplyDepot registration requires its live object ID");
    supplyDepots_.emplace(entry.id,entry.object);
}
void ObjectIdentityRegistry::removeSupplyDepot(const ObjectIdentityEntry& entry){supplyDepots_.erase(entry.id);}
size_t ObjectIdentityRegistry::addControlPoint(const ObjectIdentityEntry& entry){
    demand(registeredObject(entry.id)==entry.object&&entry.object,"ControlPoint registration requires its live object ID");
    controlPointIds_.push_back(entry.id);
    return controlPointIds_.size()-1;
}
void ObjectIdentityRegistry::addFlag(const ObjectIdentityEntry& entry){
    demand(registeredObject(entry.id)==entry.object&&entry.object,"Flag registration requires its live object ID");
    flagIds_.push_back(entry.id);
}
const std::map<uint32_t,ObjectNode*>& ObjectIdentityRegistry::allRegisteredObjects() const noexcept{return registered_;}
ObjectNode* ObjectIdentityRegistry::registeredObject(uint32_t id) const noexcept{
    const auto found=registered_.find(id);return found==registered_.end()?nullptr:found->second;
}
std::vector<ObjectNode*>& ObjectIdentityRegistry::queuedGridObjects() noexcept{return queued_;}
uint32_t ObjectIdentityRegistry::lastAllocated() const noexcept{return lastAllocated_;}
void ObjectIdentityRegistry::resetIdsAfterWorldDeletion(){
    demand(supplyDepots_.empty(),"Object ID reset before original supply depots were removed");
    demand(spawners_.empty(),"Object ID reset before original spawners were removed");
    demand(registered_.empty()&&idsByObject_.empty(),"Object ID reset before original world objects were destroyed");
    for(auto* object:queued_)demand(!object,"Object ID reset before queued objects were unregistered");
    lastAllocated_=0;
    controlPointIds_.clear();
    flagIds_.clear();
}
}
