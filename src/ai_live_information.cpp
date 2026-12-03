// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_live_information.hpp"
#include "ai_unit_runtime.hpp"
#include "player_ownership.hpp"
#include <cmath>
#include <algorithm>
namespace bf {
std::array<float,3> AiLiveInformation::position()const{
    demand(object,"AI Information lost its actual object");
    const auto p=object->worldPosition();return {p.x,p.y,p.z};
}
const simd::float4x4& AiLiveInformation::transformation()const{
    demand(object,"AI Information lost its actual object");return object->worldTransform();
}
struct AiLiveInformationWorld::Binding {
    AiLiveInformation info;
    AiTemplateDefinition definition;
    AiLiveInformationProviders providers;
    std::array<std::optional<AiLiveInformationPlugin>,6> informationPlugins;
    const void* knownOwner=nullptr;
    std::function<void(const std::function<void()>&)> removeAllInformation;
    bool shared=false,initialized=false,inGrid=false;
    bool removing=false;
    std::function<ObjectNode*()> primary; // only SecondaryReal
};
AiLiveInformationWorld::AiLiveInformationWorld()=default;
AiLiveInformationWorld::~AiLiveInformationWorld(){clear();}
void AiLiveInformationWorld::attachPrimary(ObjectNode& object,int side,const AiTemplateDefinition& definition){
    attach(object,side,definition,AiObjectClass::PrimaryReal);
}
void AiLiveInformationWorld::attachPrimaryShared(ObjectNode& object,int side,const AiTemplateDefinition& definition){
    attach(object,side,definition,AiObjectClass::PrimaryShared);
}
void AiLiveInformationWorld::attachSecondary(ObjectNode& object,int side,const AiTemplateDefinition& definition,
        std::function<ObjectNode*()> primary){
    demand(bool(primary),"SecondaryReal requires a primary relationship source");
    attach(object,side,definition,AiObjectClass::SecondaryReal);
    objects_.at(&object)->primary=std::move(primary);
}
void AiLiveInformationWorld::attach(ObjectNode& object,int side,const AiTemplateDefinition& definition,AiObjectClass kind){
    demand(originalAiObjectClass(definition)==kind,"AI authored class does not match its actual owner");
    demand(side>=0,"Native guard: negative AI side");
    demand(!objects_.count(&object),"AI object generation already attached");
    demand(!(definition.pluginMask&~63u),"Unsupported AI plugin slot");
    for(unsigned i=0;i<6;++i)demand(bool(definition.plugins[i])==bool(definition.pluginMask&(1u<<i)),"AI template plugin identity/mask mismatch");
    auto binding=std::make_unique<Binding>();binding->definition=definition;binding->shared=kind==AiObjectClass::PrimaryShared;
    binding->info.object=&object;binding->info.side=side;objects_.emplace(&object,std::move(binding));
}
std::vector<std::string> AiLiveInformationWorld::missingProviders(ObjectNode& object,const AiLiveInformationProviders& p)const{
    const auto i=objects_.find(&object);demand(i!=objects_.end(),"AI object was not attached");
    std::vector<std::string> out;const auto& binding=*i->second;
    for(unsigned n=0;n<6;++n)if(binding.definition.plugins[n]){
        const auto label=binding.definition.plugins[n]->name;
        if(!p.plugins[n].initialize)out.push_back(label+": original object plugin initialization");
        if((binding.shared||binding.info.side)&&(!binding.primary||n>=2)&&!p.plugins[n].createInformation)out.push_back(label+": original Information plugin factory");
    }
    if(binding.shared||binding.info.side){
        if(!p.time)out.push_back("original AI timer");
        if(!binding.primary&&(!p.addToGrid||!p.removeFromGrid||!p.moveInGrid))out.push_back("original primary Information grid");
        // Information factories may validly return null or a distinct type.
        // Admit the required Physical/Unit consumer after actual factory results,
        // before grid insertion; object/template slot numbers cannot decide it.
    }
    if(binding.shared&&!p.sharedHierarchyHasNoSecondaryAi)out.push_back("original Shared primary hierarchy admission");
    return out;
}
bool AiLiveInformationWorld::initialize(ObjectNode& object,AiLiveInformationProviders p){
    auto i=objects_.find(&object);demand(i!=objects_.end(),"AI object was not attached");auto& b=*i->second;
    if(b.initialized)return false;
    const auto missing=missingProviders(object,p);
    if(!missing.empty())throw std::runtime_error("AI object not ready: "+missing.front());
    b.providers=std::move(p);
    // AIObjectReal::init0x65dfa4: all object plugins first; IAITimer is read
    // by createInformation only afterward. A neutral object has no eager info.
    for(unsigned n=0;n<6;++n)if(b.definition.plugins[n])b.providers.plugins[n].initialize();
    if(!b.shared&&!b.info.side){b.initialized=true;return true;}
    createOwnInformation(b);
    if(b.shared)try{
        demand(b.providers.sharedHierarchyHasNoSecondaryAi(),
            "Shared primary hierarchy requires unimplemented secondary AI ownership");
    }catch(...){eraseSharedInformation(b);throw;} // native failed-admission cleanup
    b.initialized=true;return true;
}
void AiLiveInformationWorld::validateOwnInformationProviders(const Binding& b)const{
    demand(b.info.handle==0xffffffffu,"Native guard: unsupported stale own Information cache");
    demand(b.providers.time&&(b.primary||(b.providers.addToGrid&&b.providers.removeFromGrid&&b.providers.moveInGrid)),
        "Lazy own Information requires original AI timer and primary grid services");
    for(unsigned n=0;n<6;++n)if(b.definition.plugins[n]&&(!b.primary||n>=2))
        demand(bool(b.providers.plugins[n].createInformation),"Lazy own Information requires every authored Information factory");
}
void AiLiveInformationWorld::createOwnInformation(Binding& b,uint32_t reuseHandle){
    validateOwnInformationProviders(b);
    const float time=float(b.providers.time());demand(std::isfinite(time),"Nonfinite original AI time");
    auto& info=b.info;info.types=b.definition.informationTypes;info.flags=0x40;
    info.allowedTimeDiff=b.definition.allowedTimeDiff;
    info.temperature=info.basicTemperature=b.definition.basicTemp;
    // InformationReal ctor0x668b84 reaches fnmsubs0x668bc4 with constant2.0.
    info.lastTime=std::fma(-2.f,info.allowedTimeDiff,time);
    info.handle=reuseHandle==UINT32_MAX?handles_.add(&info):reuseHandle;
    if(reuseHandle!=UINT32_MAX)demand(handles_.replace(reuseHandle,&info),"Real factory lost its retained side handle");
    // Original full-pool result is0; native cannot safely construct plugins
    // which would dereference that failed mapping. Fail explicitly instead.
    if(info.handle==0){info.handle=UINT32_MAX;throw std::runtime_error("Native guard: original Information pool exhausted");}
    realHandles_.emplace(info.handle,&info);
    std::optional<AiLiveInformationPlugin> pending;
    const bool previouslyInGrid=b.inGrid;bool inserted=false;
    try{
        Binding* primary=nullptr;
        if(b.primary){
            auto* root=b.primary();auto it=objects_.find(root);
            demand(it!=objects_.end()&&it->second->initialized&&!it->second->primary,
                "SecondaryReal Information requires its initialized primary");
            primary=it->second.get();
            demand(primary->info.side==info.side,
                "SecondaryReal requires observer-side Known Information from its primary");
            // 0x66007c calls getInformation(side) even with no linked plugins.
            getOwnInformation(*root);
        }
        for(unsigned n=0;n<6;++n){
            if(primary&&n<2){ // isLinked table 0x942890: Cover, Physical
                if(!primary->definition.plugins[n])continue;
                auto& factory=primary->providers.plugins[n].createLinkedInformation;
                demand(bool(factory),"Primary plugin requires a linked secondary Information factory");
                const auto& source=getOwnInformation(*primary->info.object);
                pending=factory(source.handle,info.handle);
            }else{
                if(!b.definition.plugins[n])continue;
                pending=b.providers.plugins[n].createInformation(info.handle);
            }
            if(!pending)continue;
            demand(bool(pending->update)&&bool(pending->destroy),"Incomplete original Information plugin lifecycle");
            // addPlugIn0x667df8 indexes by the returned plugin's own ID.
            // Invalid/duplicate plugin factories are a native admission error;
            // do not silently change their identity to the creator's index.
            demand(pending->slot<6&&!b.informationPlugins[pending->slot],"Invalid or duplicate original Information plugin ID");
            const auto slot=pending->slot;
            b.informationPlugins[slot]=std::move(pending);pending.reset();info.flags|=1u<<slot;
        }
        demand(!b.informationPlugins[0]||!b.informationPlugins[3]||bool(b.providers.physicalUnitUpdate),"Missing original Physical/Unit preliminary calculation");
        if(!b.primary){
            b.providers.addToGrid(b.shared?0:info.side,bool(b.definition.pluginMask&8u),info.handle);
            b.inGrid=inserted=true;
        }
        // Shared66124c returns after insertion. Only Real refreshes here.
        if(!b.shared)setTime(b,time);
    }catch(...){
        // Native exception cleanup, not an extra ordinary retail lifecycle.
        if(inserted)b.providers.removeFromGrid(b.shared?0:info.side,bool(b.definition.pluginMask&8u),info.handle);
        b.inGrid=previouslyInGrid;
        handles_.remove(info.handle);realHandles_.erase(info.handle);info.handle=0xffffffffu;
        for(auto& plugin:b.informationPlugins)if(plugin){plugin->destroy();plugin.reset();}
        // A malformed factory may have allocated a plugin before failing
        // admission. Preserve its available deleting callback as native
        // exception cleanup, after invalidating the published handle.
        if(pending&&pending->destroy)pending->destroy();
        throw;
    }
}
bool AiLiveInformationWorld::isPrimary(ObjectNode& object)const{
    return !objects_.at(&object)->primary;
}
bool AiLiveInformationWorld::initialized(ObjectNode& object)const{
    const auto i=objects_.find(&object);return i!=objects_.end()&&i->second->initialized;
}
const AiLiveInformation* AiLiveInformationWorld::attached(ObjectNode& object)const{
    const auto i=objects_.find(&object);return i==objects_.end()?nullptr:&i->second->info;
}
const AiLiveInformation* AiLiveInformationWorld::information(ObjectNode& object)const{
    const auto i=objects_.find(&object);if(i==objects_.end()||!i->second->initialized)return nullptr;
    return lookup(i->second->info.handle);
}
const AiLiveInformation& AiLiveInformationWorld::getOwnInformation(ObjectNode& object){
    const auto i=objects_.find(&object);
    demand(i!=objects_.end()&&i->second->initialized,"Own Information lookup precedes original object-plugin initialization");
    if(const auto* current=lookup(i->second->info.handle))return *current;
    createOwnInformation(*i->second);return i->second->info;
}
const AiLiveInformation& AiLiveInformationWorld::getSharedInformation(ObjectNode& object,int observerSide){
    (void)observerSide;const auto i=objects_.find(&object);
    demand(i!=objects_.end()&&i->second->shared,"Shared lookup requires actual common-knowledge ownership");
    return getOwnInformation(object);
}
bool AiLiveInformationWorld::eraseSharedInformation(Binding& b){
    demand(b.shared&&!b.knownOwner,"Shared Information cannot own observer-specific Known records");
    const auto handle=b.info.handle;if(handle==UINT32_MAX)return false;
    if(b.inGrid)b.providers.removeFromGrid(0,bool(b.definition.pluginMask&8u),handle);
    handles_.remove(handle);realHandles_.erase(handle);
    for(auto& plugin:b.informationPlugins)if(plugin){plugin->destroy();plugin.reset();}
    b.info.handle=UINT32_MAX;
    // Original deleteAllInformation retains the inGrid byte, even though the
    // generation no longer exists. A later creation inserts its new handle.
    return true;
}
bool AiLiveInformationWorld::deleteSharedInformation(ObjectNode& object){
    const auto i=objects_.find(&object);demand(i!=objects_.end()&&i->second->shared,
        "Shared deletion requires actual common-knowledge ownership");return eraseSharedInformation(*i->second);
}
bool AiLiveInformationWorld::setSharedSide(ObjectNode& object,int side,const AiInitialSideProviders& p){
    const auto i=objects_.find(&object);demand(i!=objects_.end()&&i->second->shared&&i->second->initialized,
        "Shared side assignment precedes actual primary initialization");auto& b=*i->second;
    demand(side>=0,"Native guard: negative AI side");if(side==b.info.side)return false;
    demand(p.hasSecondaryObjects&&!p.hasSecondaryObjects(),"Shared side adapter requires established empty secondary list");
    demand(bool(p.unitObject),"Shared side assignment requires actual Unit object query");
    b.info.side=side;auto* unit=p.unitObject();
    demand(bool(unit)==bool(b.definition.plugins[3]),"Shared side Unit query differs from initialized object plugin3");
    if(unit)unit->teamLock=-1000.f;return true;
}
bool AiLiveInformationWorld::setInitialSide(ObjectNode& object,int side,const AiInitialSideProviders& p){
    const auto i=objects_.find(&object);
    demand(i!=objects_.end()&&i->second->initialized,"Initial AI side assignment precedes object-plugin initialization");
    auto& b=*i->second;
    demand(!b.shared,"PrimaryReal initial-side path cannot replace Shared ownership");
    demand(side>=0&&side<=2,"Native guard: original three-slot AI side storage exceeded");
    if(side==b.info.side)return false;
    demand(p.hasSecondaryObjects&&!p.hasSecondaryObjects(),"Initial primary side adapter requires established empty secondary list");
    return setInitialRealSide(object,side,p.unitObject);
}
bool AiLiveInformationWorld::setInitialRealSide(ObjectNode& object,int side,const std::function<AiUnitRuntime*()>& unitObject){
    return setInitialSideWithKnownOwner(object,side,unitObject,nullptr);
}
bool AiLiveInformationWorld::setInitialSideWithKnownOwner(ObjectNode& object,int side,const std::function<AiUnitRuntime*()>& unitObject,const void* knownOwner,uint32_t reuseHandle){
    auto it=objects_.find(&object);
    demand(it!=objects_.end()&&it->second->initialized&&!it->second->shared,"Real side assignment requires initialized Real plugins");
    auto& b=*it->second;
    demand(side>=0&&side<=2,"Native guard: original three-slot AI side storage exceeded");
    if(side==b.info.side)return false;
    demand(b.info.side==0&&b.info.handle==0xffffffffu&&!b.inGrid&&b.knownOwner==knownOwner,
        "Initial AI side adapter cannot migrate existing Real/Known records");
    demand(bool(unitObject),"Initial AI side assignment requires actual Unit object query");
    validateOwnInformationProviders(b); // native preflight before mutation
    // 65efa8 stores the new side before virtual createInformation. The Unit
    // query/reset follows its factories, grid insertion and first refresh.
    b.info.side=side;
    try{createOwnInformation(b,reuseHandle);}catch(...){b.info.side=0;throw;} // native failed-factory cleanup
    auto* unit=unitObject();
    demand(bool(unit)==bool(b.definition.plugins[3]),"Initial side Unit query differs from initialized object plugin3");
    if(unit)unit->teamLock=-1000.f; // 8eff54:c47a0000, not an Information field.
    return true;
}
bool AiLiveInformationWorld::canMigrateRealInformation(ObjectNode& object)const{
    const auto it=objects_.find(&object);if(it==objects_.end()||!it->second->initialized||it->second->shared)return false;
    const auto& b=*it->second;
    if(b.info.handle==UINT32_MAX)return b.info.side==0;
    return std::all_of(b.informationPlugins.begin(),b.informationPlugins.end(),[](const auto& p){return !p||bool(p->rebindHandle);});
}
uint32_t AiLiveInformationWorld::migrateRealInformation(ObjectNode& object,int side,uint32_t destination){
    auto& b=*objects_.at(&object);auto& info=b.info;
    demand(canMigrateRealInformation(object)&&lookup(info.handle)==&info&&side!=info.side,
        "Real side migration lacks retained plugin handle providers");
    const uint32_t previous=info.handle;
    if(destination==UINT32_MAX)destination=handles_.add(&info);
    else demand(handles_.replace(destination,&info),"Destination Real handle generation expired");
    demand(destination&&destination!=previous,"Real migration failed to allocate a distinct side slot");
    info.handle=destination;realHandles_.erase(previous);realHandles_.emplace(destination,&info);
    for(auto& plugin:b.informationPlugins)if(plugin)plugin->rebindHandle(destination);
    // 65ee38..65eea4 adds the new primary before the old slot is cleared.
    if(!b.primary){b.providers.addToGrid(side,bool(b.definition.pluginMask&8u),destination);b.inGrid=true;}
    demand(handles_.clearValue(previous),"Former Real slot lost its retained generation");
    info.side=side;
    return previous;
}
const AiLiveInformation* AiLiveInformationWorld::lookup(uint32_t handle)const{
    const auto* info=realHandles_.find(handle);
    return info&&handles_.lookup(handle)==info?info:nullptr;
}
const AiLiveInformation* AiLiveInformationWorld::identify(const void* value)const{
    uint32_t handle=0;
    return realHandles_.handleOf(value,handle)?lookup(handle):nullptr;
}
uint32_t AiLiveInformationWorld::objectPluginFlags(ObjectNode& root)const{
    auto i=objects_.find(&root);demand(i!=objects_.end() && i->second->initialized,"AI object plugins not initialized");
    return i->second->definition.pluginMask;
}
void AiLiveInformationWorld::multiplyTemperature(uint32_t handle,const AiLiveInformation* expected,float factor){
    demand(expected && lookup(handle)==expected,"Temperature scale lost its Real Information generation");
    setTemperature(handle,expected,float(expected->temperature*factor));
}
void AiLiveInformationWorld::setTemperature(uint32_t handle,const AiLiveInformation* expected,float value){
    demand(expected&&lookup(handle)==expected,"Temperature update lost its exact Real Information generation");
    auto i=objects_.find(expected->object);demand(i!=objects_.end()&&&i->second->info==expected,"Temperature update lost its actual AI owner");
    i->second->info.temperature=value;
}
const AiTemplateDefinition& AiLiveInformationWorld::knownDefinition(ObjectNode& object)const{
    const auto i=objects_.find(&object);demand(i!=objects_.end(),"Known source object is not attached");
    demand(!i->second->shared,"Shared common-knowledge object cannot create observer-specific Known records");return i->second->definition;
}
void AiLiveInformationWorld::setKnownRemoval(ObjectNode& object,const void* owner,std::function<void(const std::function<void()>&)> callback){
    const auto i=objects_.find(&object);demand(i!=objects_.end(),"Known source object is not attached");
    demand(owner&&callback&&!i->second->knownOwner,"Known source already has a lifecycle owner");
    i->second->knownOwner=owner;i->second->removeAllInformation=std::move(callback);
}
void AiLiveInformationWorld::clearKnownRemoval(ObjectNode& object,const void* owner){
    const auto i=objects_.find(&object);demand(i!=objects_.end()&&i->second->knownOwner==owner,"Known lifecycle owner mismatch");
    i->second->removeAllInformation={};i->second->knownOwner=nullptr;
}
void AiLiveInformationWorld::setTime(Binding& b,float time){
    // setTime0x668d0c compares stored lastTime+allowedTimeDiff strictly, but
    // does NOT advance lastTime here. Do not add an intuitive throttling write.
    if(!(b.info.lastTime+b.info.allowedTimeDiff<time))return;
    if(b.informationPlugins[0]&&(b.info.flags&8u)){
        demand(bool(b.providers.physicalUnitUpdate),"Missing original Physical/Unit preliminary calculation");
        b.informationPlugins[0]->update(time);
        b.providers.physicalUnitUpdate(b.info.handle);
    }
    for(auto& plugin:b.informationPlugins)if(plugin)plugin->update(time);
}
void AiLiveInformationWorld::updateInformationTime(ObjectNode& object,float time){
    auto i=objects_.find(&object);demand(i!=objects_.end()&&information(object),"AI Information time update before initialization");
    demand(std::isfinite(time),"Nonfinite original AI time");setTime(*i->second,time);
}
void AiLiveInformationWorld::removePrimaryFromGrid(ObjectNode& object){
    const auto i=objects_.find(&object);
    demand(i!=objects_.end()&&!i->second->shared&&!i->second->primary,
        "AI grid removal requires the original PrimaryReal owner");
    auto& b=*i->second;
    if(b.info.handle==UINT32_MAX||!b.inGrid)return;
    b.providers.removeFromGrid(b.info.side,bool(b.definition.pluginMask&8u),b.info.handle);
    b.inGrid=false;
}
void AiLiveInformationWorld::reinsertPrimaryInGrid(ObjectNode& object){
    auto& b=*objects_.at(&object);
    demand(!b.shared&&!b.primary,"AI grid reinsertion requires the PrimaryReal owner");
    if(b.info.handle==UINT32_MAX||b.inGrid)return;
    b.providers.addToGrid(b.info.side,bool(b.definition.pluginMask&8u),b.info.handle);
    b.inGrid=true;
}
void AiLiveInformationWorld::positionChanged(ObjectNode& object){
    auto i=objects_.find(&object);demand(i!=objects_.end()&&i->second->initialized,"AI position notification before initialization");auto& b=*i->second;
    // AIObjectReal::positionChanged0x65f0c4 updates the own-side primary
    // grid before notifying the six object plugins, in their slot order.
    for(unsigned n=0;n<6;++n)if(b.definition.plugins[n])demand(bool(b.providers.plugins[n].positionChanged),"Missing original AI plugin position consumer");
    if(b.shared){if(b.info.handle!=UINT32_MAX&&b.inGrid)b.providers.moveInGrid(0,bool(b.definition.pluginMask&8u),b.info.handle);}
    else if(b.info.side&&b.inGrid)b.providers.moveInGrid(b.info.side,bool(b.definition.pluginMask&8u),b.info.handle);
    for(unsigned n=0;n<6;++n)if(b.definition.plugins[n])b.providers.plugins[n].positionChanged();
}
bool AiLiveInformationWorld::removeObject(ObjectNode& object){
    auto i=objects_.find(&object);if(i==objects_.end())return false;auto& b=*i->second;
    demand(!b.removing,"Recursive AI object destruction");b.removing=true;
    if(b.shared){
        try{eraseSharedInformation(b);}catch(...){b.removing=false;throw;}
        objects_.erase(i);return true;
    }
    // PrimaryReal destructor traverses side slots in ascending order. A Known
    // owner inserts this own-side operation at its exact place in that walk.
    bool removedOwn=false;
    const auto removeOwn=[&]{
        demand(!removedOwn,"Duplicate own-side Information destruction");removedOwn=true;
        if(b.inGrid){b.providers.removeFromGrid(b.info.side,bool(b.definition.pluginMask&8u),b.info.handle);b.inGrid=false;}
        handles_.remove(b.info.handle);realHandles_.erase(b.info.handle);
        for(auto& plugin:b.informationPlugins)if(plugin){plugin->destroy();plugin.reset();}
    };
    try{
        // Copy because the owner may detach itself during the operation.
        const auto removeAll=b.removeAllInformation;
        if(removeAll)removeAll(removeOwn);else removeOwn();
        demand(removedOwn,"Known owner omitted own-side Information destruction");
    }catch(...){b.removing=false;throw;}
    objects_.erase(i);return true;
}
void AiLiveInformationWorld::clear(){while(!objects_.empty())removeObject(*objects_.begin()->first);}
bool originalAiLiveBotSpawned(SoldierPlayerOwner& owner,ObjectNode* controlled,
    const AiLiveInformationWorld& world,const AiBotSpawnProviders& provided){
    demand(owner.bot,"AI lifecycle cannot use the local human owner");
    if(!owner.aiLifecycle.inTransition)return false;
    demand(owner.player.alive&&owner.soldier(),"Bot spawn notification precedes actual server soldier ownership");
    demand(controlled&&world.information(*controlled),"Bot spawn is missing its actual controlled object's initialized Information");
    const auto* current=world.information(*controlled);
    demand(current->side==owner.player.team,"Bot current Information belongs to another side");
    auto p=provided;
    // Position is supplied here from the validated generation record and its
    // actual object. Preserve the remaining BotMain/SAI providers as required.
    p.informationPosition=[&world](void* value){const auto* info=world.identify(value);
        demand(info,"Bot spawn lost live Information identity");return info->position();};
    return originalAiBotSpawned(owner.aiLifecycle,world.handles(),p);
}
void originalAiLiveBotKilled(SoldierPlayerOwner& owner,const std::function<bool()>& enabled,const std::function<void()>& notify){
    demand(owner.bot&&!owner.player.alive,"AI death notification must follow the real BFPlayer alive clear");
    originalAiBotKilled(owner.aiLifecycle,enabled,notify);
}
bool originalAiLiveBotIsDead(const SoldierPlayerOwner& owner){
    demand(owner.bot,"AI lifecycle cannot query a local human owner");return originalAiBotIsDead(owner.aiLifecycle,[&owner]{return owner.player.alive;});
}
}
