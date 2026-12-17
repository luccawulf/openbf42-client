// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_known_information_world.hpp"
#include "ai_unit_runtime.hpp"
#include <cmath>
namespace bf {
namespace {constexpr int mostSides=256;} // one per player and then some
struct AiKnownInformationWorld::Binding {
    struct Entry {
        uint32_t handle=0xffffffffu;
        std::unique_ptr<AiKnownInformation> information;
        AiKnownInformationServices services;
        std::array<std::optional<AiKnownOwnedPlugin>,6> plugins;
        bool inGrid=false;
    };
    ObjectNode* object=nullptr;ObjectNode* primary=nullptr;
    int ownSide=0,numberOfSides=0;
    AiTemplateDefinition definition;
    AiKnownInformationProviders providers;
    std::vector<Entry> sides; // the original keeps three: neutral and two teams
};
AiKnownInformationWorld::AiKnownInformationWorld(AiLiveInformationWorld& live,std::function<int()> sides):live_(live),numberOfSides_(std::move(sides)){
    demand(bool(numberOfSides_),"Known ownership requires original AISettings number of sides");
}
AiKnownInformationWorld::~AiKnownInformationWorld(){clear();}
void AiKnownInformationWorld::attachPrimary(ObjectNode& object,AiKnownInformationProviders p){
    demand(live_.isPrimary(object),"Known PrimaryReal needs the actual primary subclass");attach(object,nullptr,std::move(p));
}
void AiKnownInformationWorld::attachSecondary(ObjectNode& object,ObjectNode& primary,AiKnownInformationProviders p){
    demand(!live_.isPrimary(object)&&live_.isPrimary(primary)&&objects_.count(&primary),
        "Known SecondaryReal needs its registered primary");attach(object,&primary,std::move(p));
}
void AiKnownInformationWorld::attach(ObjectNode& object,ObjectNode* primary,AiKnownInformationProviders p){
    demand(!objects_.count(&object),"Known object generation already attached");
    const auto* actual=live_.attached(object);
    demand(actual&&live_.initialized(object),"Known ownership requires initialized original source object");
    auto b=std::make_unique<Binding>();b->object=&object;b->primary=primary;b->ownSide=actual->side;b->definition=live_.knownDefinition(object);
    // The recovered Real object has three handle words, including side zero.
    // Preserve the constructor's settings-read loop, guarding storage escape.
    int first=-1;
    for(int side=0;;++side){
        const int count=numberOfSides_();demand(count>=0&&count<=mostSides,"Native guard: AI side storage exceeded");
        if(first<0)first=count;else demand(count==first,"Native guard: AISettings changed during side-cache construction");
        if(side>count)break;
        b->sides.emplace_back();
    }
    b->numberOfSides=first;demand(b->ownSide<=first,"Native guard: source AI side exceeds configured sides");
    demand(p.time&&p.addToGrid&&p.removeFromGrid&&p.safeRemoveFromGrid&&p.addAndUpdateGrid,"Known ownership requires original timer and actual grid services");
    for(unsigned n=0;n<6;++n){
        if(primary&&n<2){
            if(live_.knownDefinition(*primary).plugins[n])demand(bool(p.linked[n]),"Known ownership lacks its linked primary factory");
        }else if(b->definition.plugins[n])demand(bool(p.plugins[n]),"Known ownership lacks an authored factory");
    }
    b->providers=std::move(p);
    live_.setKnownRemoval(object,this,[this,&object](const std::function<void()>& own){removeCombined(object,own);});
    objects_.emplace(&object,std::move(b));
}
uint32_t AiKnownInformationWorld::getInformation(ObjectNode& object,int side){
    const auto found=objects_.find(&object);demand(found!=objects_.end(),"Known source object was not attached");auto& b=*found->second;
    demand(side>=0&&side<=b.numberOfSides,"Native guard: invalid original observer side");
    if(side==b.ownSide){
        return live_.getOwnInformation(object).handle;
    }
    auto& entry=b.sides[size_t(side)];
    if(live_.handles_.lookup(entry.handle)){
        demand(lookup(entry.handle)==entry.information.get(),"Known cache handle changed identity");return entry.handle;
    }
    // A side migration clears a pool value but retains its side slot/generation.
    const auto retainedHandle=entry.handle;
    const double originalTime=b.providers.time();const float time=float(originalTime);
    demand(std::isfinite(time),"Native guard: nonfinite original Known creation time");
    entry.services.objectSide=[this,&object]{const auto* info=live_.attached(object);demand(info,"Known source object was removed");return info->side;};
    entry.services.primaryObject=[&b]{return !b.primary;};
    entry.services.objectInformation=[this,&object](int observer){return getInformation(object,observer);};
    entry.services.addAndUpdateGrid=b.providers.addAndUpdateGrid;
    entry.information=std::make_unique<AiKnownInformation>(object,b.definition,side,time,entry.services.objectSide);
    entry.handle=retainedHandle==UINT32_MAX?live_.handles_.add(entry.information.get()):retainedHandle;
    if(retainedHandle!=UINT32_MAX)demand(live_.handles_.replace(retainedHandle,entry.information.get()),"Known factory lost its retained side handle");
    if(!entry.handle){entry.information.reset();entry.handle=0xffffffffu;throw std::runtime_error("Native guard: original Information pool exhausted");}
    known_.emplace(entry.handle,entry.information.get());
    std::optional<AiKnownOwnedPlugin> pending;
    try{
        if(b.primary)(void)getInformation(*b.primary,side);
        for(unsigned n=0;n<6;++n){
            if(b.primary&&n<2){
                if(!live_.knownDefinition(*b.primary).plugins[n])continue;
                const uint32_t parent=getInformation(*b.primary,side);
                pending=b.providers.linked[n](*entry.information,entry.handle,parent);
            }else{
                if(!b.definition.plugins[n])continue;
                pending=b.providers.plugins[n](*entry.information,entry.handle);
            }
            if(!pending)continue;
            demand(pending->slot<6&&pending->bind&&pending->destroy,"Incomplete original Known plugin lifecycle");
            const auto slot=pending->slot;
            demand(!entry.plugins[slot],"Duplicate original Known Information plugin ID");
            const uint32_t flags=entry.information->flags();pending->bind(entry.services);
            demand(entry.information->flags()==(flags|(1u<<slot))&&!(flags&(1u<<slot))&&bool(entry.services.pluginUpdates[slot]),"Known factory did not bind its returned Information type");
            entry.plugins[slot]=std::move(pending);pending.reset();
        }
        if(!b.primary){b.providers.addToGrid(side,bool(b.definition.pluginMask&8u),entry.handle);entry.inGrid=true;}
        // createInformation(double,side) narrows f1 immediately before its
        // initial setTime virtual, unlike later direct Known time updates.
        entry.information->setTime(time,entry.services);
    }catch(...){
        if(entry.inGrid)b.providers.safeRemoveFromGrid(side,bool(b.definition.pluginMask&8u),entry.handle);
        live_.handles_.remove(entry.handle);known_.erase(entry.handle);
        for(auto& plugin:entry.plugins)if(plugin){plugin->destroy();plugin.reset();}
        if(pending&&pending->destroy)pending->destroy();
        entry.services={};entry.information.reset();entry=Binding::Entry{};throw;
    }
    return entry.handle;
}
AiKnownInformation* AiKnownInformationWorld::lookup(uint32_t handle)const{
    const auto i=known_.find(handle);return i!=known_.end()&&live_.handles_.lookup(handle)==i->second?i->second:nullptr;
}
AiKnownInformation* AiKnownInformationWorld::identify(const void* value)const{
    if(!value)return nullptr;
    for(const auto& [handle,info]:known_)if(info==value)return lookup(handle);
    return nullptr;
}
void AiKnownInformationWorld::setTime(uint32_t handle,double time){
    auto* info=lookup(handle);demand(info,"Known time update requires a current Known handle");
    auto& b=*objects_.at(&info->object());auto& entry=b.sides[size_t(info->observerSide())];info->setTime(time,entry.services);
}
void AiKnownInformationWorld::setTime(uint32_t handle,double time,float security){
    auto* info=lookup(handle);demand(info,"Known confidence update requires a current Known handle");
    auto& b=*objects_.at(&info->object());auto& entry=b.sides[size_t(info->observerSide())];info->setTime(time,security,entry.services,b.providers.time);
}
void AiKnownInformationWorld::eraseInformation(Binding& b,int side,bool safe){
    auto& entry=b.sides[size_t(side)];if(entry.handle==0xffffffffu)return;
    if(!b.primary){
        if(safe)b.providers.safeRemoveFromGrid(side,bool(b.definition.pluginMask&8u),entry.handle);
        else b.providers.removeFromGrid(side,bool(b.definition.pluginMask&8u),entry.handle);
    }
    live_.handles_.remove(entry.handle);known_.erase(entry.handle);
    // Original Information destructor deletes actual Information slots0..5,
    // after invalidating their parent handle; source may already be removed.
    for(unsigned n=0;n<6;++n)if(entry.plugins[n]){
        entry.plugins[n]->destroy();entry.plugins[n].reset();entry.services.pluginUpdates[n]={};
        if(n==3)entry.services.physicalUnitPreliminary={};
    }
    entry.services={};entry.information.reset();entry=Binding::Entry{};
}
bool AiKnownInformationWorld::deleteInformation(ObjectNode& object,int side){
    const auto i=objects_.find(&object);demand(i!=objects_.end(),"Known source object was not attached");auto& b=*i->second;
    demand(side>=0&&side<=b.numberOfSides,"Native guard: invalid original observer side");
    demand(side!=b.ownSide,"Own Information deletion requires the original Real lifecycle");
    const bool had=b.sides[size_t(side)].handle!=0xffffffffu;eraseInformation(b,side,false);return had;
}
bool AiKnownInformationWorld::setInitialRealSide(ObjectNode& object,int side,const std::function<AiUnitRuntime*()>& unit){
    auto& b=*objects_.at(&object);if(b.ownSide==side)return false;
    demand(side>0&&side<=b.numberOfSides&&b.ownSide==0&&!live_.information(object)&&unit,"Observed side migration requires a neutral object without its own Real record");
    auto& entry=b.sides[size_t(side)];
    const auto reuseHandle=entry.handle;
    if(entry.handle!=UINT32_MAX){
        // 65ef58..65efa4 deletes the target Known then clears its pool pointer.
        // No grid removal or free-list update here. A later filtered grid scan
        // discards that old record. Other sides' observations stay intact.
        for(auto& plugin:entry.plugins)if(plugin){plugin->destroy();plugin.reset();}
        entry.services={};known_.erase(entry.handle);entry.information.reset();
        demand(live_.handles_.clearValue(entry.handle),"Target observer slot generation changed during side assignment");
        entry=Binding::Entry{};
    }
    b.ownSide=side;
    try{return live_.setInitialSideWithKnownOwner(object,side,unit,this,reuseHandle);}
    catch(...){b.ownSide=0;throw;}
}
bool AiKnownInformationWorld::setRealSide(ObjectNode& object,int side,const std::function<AiUnitRuntime*()>& unit){
    auto& b=*objects_.at(&object);if(b.ownSide==side)return false;
    demand(side>=0&&side<=b.numberOfSides&&unit,"Invalid Real side migration inputs");
    if(!live_.information(object))return setInitialRealSide(object,side,unit);
    demand(live_.canMigrateRealInformation(object),"Real side migration lacks native plugin index bindings");
    const int oldSide=b.ownSide;auto& destination=b.sides[size_t(side)];const auto targetHandle=destination.handle;
    // 65ed90 deletes only the destination Known, retaining its handle and grid.
    for(auto& plugin:destination.plugins)if(plugin){plugin->destroy();plugin.reset();}
    destination.services={};known_.erase(targetHandle);destination.information.reset();destination=Binding::Entry{};
    const auto oldHandle=live_.migrateRealInformation(object,side,targetHandle);
    b.ownSide=side;
    auto& former=b.sides[size_t(oldSide)];
    demand(former.handle==UINT32_MAX&&!former.information,"Former own-side slot unexpectedly owns Known data");
    former.handle=oldHandle;
    // 65eee0..65eef8 writes side before creating Known for the former owner.
    (void)getInformation(object,oldSide);
    auto* runtime=unit();demand(bool(runtime)==bool(b.definition.plugins[3]),"Migrated Unit differs from its authored plugin");
    if(runtime)runtime->teamLock=-1000.f;
    return true;
}
void AiKnownInformationWorld::removeCombined(ObjectNode& object,const std::function<void()>& own){
    const auto i=objects_.find(&object);demand(i!=objects_.end(),"Known destruction lost source binding");auto& b=*i->second;
    for(int side=0;;++side){
        const int count=numberOfSides_();demand(count==b.numberOfSides,"Native guard: AISettings changed during object lifetime");
        if(side>count)break;
        if(side==b.ownSide)own();else eraseInformation(b,side,true);
    }
    live_.clearKnownRemoval(object,this);objects_.erase(i);
}
bool AiKnownInformationWorld::removeObject(ObjectNode& object){return live_.removeObject(object);}
void AiKnownInformationWorld::clear(){
    while(!objects_.empty()){
        auto i=objects_.begin();auto& b=*i->second;
        for(int side=0;side<=b.numberOfSides;++side)if(side!=b.ownSide)eraseInformation(b,side,true);
        live_.clearKnownRemoval(*b.object,this);objects_.erase(i);
    }
}
}
