// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_real_handles.hpp"
#include "ai_runtime_lifecycle.hpp"
#include "ai_template_registry.hpp"
#include "object_graph.hpp"
#include <optional>
namespace bf {
class SoldierPlayerOwner;
class AiKnownInformationWorld;
class AiScoutDummyWorld;
struct AiUnitRuntime;
struct AiInitialSideProviders {
    // Actual PrimaryReal registered secondary list, not ObjectNode children.
    // The initial transition below admits only an established empty list.
    std::function<bool()> hasSecondaryObjects;
    // Actual object plugin3, queried AFTER new own Information creation.
    // Engaged callback returning null means established absence of Unit.
    std::function<AiUnitRuntime*()> unitObject;
};
// The native binding retains the actual IObject for one object generation.
// It is not a replacement soldier or a BFPlayer identity. InformationReal's
// position/transform/side getters delegate to that object and retained AI side.
struct AiLiveInformation {
    ObjectNode* object=nullptr;
    int side=0;
    uint32_t handle=0xffffffffu,types=0,flags=0x40;
    float allowedTimeDiff=0,temperature=0,basicTemperature=0,lastTime=0;
    // InformationReal vtable+8 -> 0x8dca64: li r3,0; blr. This exact
    // side-effect-free getter is distinct from setTime at vtable+0xc.
    int sort()const{return 0;}
    std::array<float,3> position()const;
    const simd::float4x4& transformation()const;
};
struct AiLiveInformationPlugin {
    unsigned slot=6; // InformationPlugIn::getType; not the object factory index.
    // Exact InformationPlugIn virtual+0x10 and deleting destructor. A factory
    // may return null, as the original createInformationPlugIn may return null.
    std::function<void(float)> update;
    std::function<void()> destroy;
    // Native handle index bookkeeping only: original setSide retains this plugin.
    std::function<void(uint32_t)> rebindHandle={};
};
struct AiLiveObjectPlugin {
    std::function<void()> initialize; // AIObjectPlugIn virtual+0x10
    std::function<std::optional<AiLiveInformationPlugin>(uint32_t)> createInformation;
    std::function<void()> positionChanged; // AIObjectPlugIn virtual+0x18
    // Linked secondary slots allocate a distinct plugin on the destination,
    // passing the primary Information handle to the original plugin factory.
    std::function<std::optional<AiLiveInformationPlugin>(uint32_t source,uint32_t destination)> createLinkedInformation={};
};
struct AiLiveInformationProviders {
    std::array<AiLiveObjectPlugin,6> plugins;
    std::function<double()> time; // original IAITimer+8
    // BFEnvironment selects (side, Unit-object-plugin bit). Dimension/order of
    // the actual AI grids are not guessed by this identity adapter.
    std::function<void(int,bool,uint32_t)> addToGrid,removeFromGrid,moveInGrid;
    // InformationReal::setTime's preliminary Physical+Unit factor calculation.
    // Required only if actual Information types0 and3 exist. The world first
    // invokes Physical update(time), then this consumer, then all six updates.
    // The actual Unit state/ammo and Physical health getter belong to caller.
    std::function<void(uint32_t)> physicalUnitUpdate;
    // Shared primary traversal follows base object/Information initialization.
    // Until secondary AI ownership is implemented, caller must establish an
    // actual authored/runtime hierarchy with no secondary AI. A render-only
    // parts list or an absent provider does not prove that fact.
    std::function<bool()> sharedHierarchyHasNoSecondaryAi;
};
// Real primary/secondary and PrimaryShared InformationReal lifetime, sharing the
// global pool with AiKnownInformationWorld. Shared observers use the same Real
// record; only PrimaryReal can attach a Known owner. Observer-side vehicle
// factories and the original scheduler remain separate consumers. Attach has no effects;
// initialize fails closed unless every authored plugin has real providers.
class AiLiveInformationWorld {
    friend class AiKnownInformationWorld;
    bool setInitialSideWithKnownOwner(ObjectNode&,int,const std::function<AiUnitRuntime*()>&,const void*,uint32_t reuseHandle=UINT32_MAX);
    uint32_t migrateRealInformation(ObjectNode&,int,uint32_t);
    friend class AiScoutDummyWorld;
    struct Binding;
    AiInformationHandles handles_;
    std::map<ObjectNode*,std::unique_ptr<Binding>> objects_;
    RealHandles<AiLiveInformation> realHandles_;
    void setTime(Binding&,float);
    void validateOwnInformationProviders(const Binding&)const;
    void createOwnInformation(Binding&,uint32_t reuseHandle=UINT32_MAX);
    void attach(ObjectNode&,int,const AiTemplateDefinition&,AiObjectClass);
    bool eraseSharedInformation(Binding&);
    const AiTemplateDefinition& knownDefinition(ObjectNode&)const;
    void setKnownRemoval(ObjectNode&,const void*,std::function<void(const std::function<void()>&)>);
    void clearKnownRemoval(ObjectNode&,const void*);
public:
    AiLiveInformationWorld();
    ~AiLiveInformationWorld();
    AiLiveInformationWorld(const AiLiveInformationWorld&)=delete;
    AiLiveInformationWorld& operator=(const AiLiveInformationWorld&)=delete;
    void attachPrimary(ObjectNode&,int side,const AiTemplateDefinition&);
    void attachSecondary(ObjectNode&,int side,const AiTemplateDefinition&,std::function<ObjectNode*()> primary);
    // Base AIObjectReal operation. The derived vehicle class owns the subsequent
    // propagation to its primary/children. Only the first neutral transition.
    bool setInitialRealSide(ObjectNode&,int,const std::function<AiUnitRuntime*()>&);
    bool canMigrateRealInformation(ObjectNode&)const;
    // Original commonKnowledge primary. One InformationReal record is shared
    // by every observer, kept in grid0 while retaining the object's actual side.
    void attachPrimaryShared(ObjectNode&,int side,const AiTemplateDefinition&);
    std::vector<std::string> missingProviders(ObjectNode&,const AiLiveInformationProviders&)const;
    // Completes six-slot object initialization, then creates Real own-side info
    // iff side!=0. Shared always creates its neutral-grid record, without a
    // final refresh, before its required primary hierarchy admission.
    bool initialize(ObjectNode&,AiLiveInformationProviders);
    bool initialized(ObjectNode&)const;
    bool isPrimary(ObjectNode&)const;
    // Returns null while attached but incomplete; never lazily invent plugins.
    const AiLiveInformation* information(ObjectNode&)const;
    // AIObjectReal::getInformation(ownSide): only after object-plugin init.
    // Neutral side zero skips eager creation but can create Real lazily here.
    // Requires actual Information factories, timer and grid services; no
    // object-plugin reinitialization occurs on this path or a cached lookup.
    const AiLiveInformation& getOwnInformation(ObjectNode&);
    // Observer side is ignored by the original Shared getter, including on a
    // cached call. Deletion retains initialized object plugins for lazy rebuild.
    const AiLiveInformation& getSharedInformation(ObjectNode&,int observerSide);
    bool deleteSharedInformation(ObjectNode&);
    // Admits established empty registered-secondary arrays only. Side changes
    // retain the single generation and neutral grid; Unit team lock resets.
    bool setSharedSide(ObjectNode&,int,const AiInitialSideProviders&);
    // Original setSide's untouched-neutral branch only. Requires initialized
    // object plugins, no allocated side records/Known owner and no secondaries.
    // Team migration/replacement is not silently reduced to this branch.
    bool setInitialSide(ObjectNode&,int,const AiInitialSideProviders&);
    const AiLiveInformation* lookup(uint32_t)const;
    // Validates pointer membership before reading any Real-specific field.
    // The shared pool also contains structurally different Known records.
    const AiLiveInformation* identify(const void*)const;
    const AiInformationHandles& handles()const{return handles_;}
    // Live identity/pose exists before Information initialization, for the
    // server binding and diagnostics. It must not be exposed as ready AI data.
    const AiLiveInformation* attached(ObjectNode&)const;
    // PrimaryReal::removeFromGrid only removes the current own-side grid
    // entry. Its Information generation and observer records stay published.
    void removePrimaryFromGrid(ObjectNode&);
    void reinsertPrimaryInGrid(ObjectNode&);
    void positionChanged(ObjectNode&);
    void updateInformationTime(ObjectNode&,float);
    // Direct InformationReal temperature write used by the recovered bot
    // equipment transition. Requires the exact still-published generation.
    void setTemperature(uint32_t,const AiLiveInformation* expected,float value);
    uint32_t objectPluginFlags(ObjectNode&)const;
    void multiplyTemperature(uint32_t handle,const AiLiveInformation* expected,float);
    // Call at actual object/AI component removal, not merely BFPlayer death or
    // a new soldier assignment. Grid removal precedes generation release and
    // Information plugin destruction. Providers must outlive clear/destructor.
    bool removeObject(ObjectNode&);
    void clear();
    size_t size()const{return objects_.size();}
};
// Concrete BFPlayer adapters: no borrowed human state, no synthetic Equipment
// ID. The complete BotMain refresh callbacks are still required. Incomplete
// initialization rejects before transition clear or any refresh callback.
bool originalAiLiveBotSpawned(SoldierPlayerOwner&,ObjectNode* controlled,
    const AiLiveInformationWorld&,const AiBotSpawnProviders&);
void originalAiLiveBotKilled(SoldierPlayerOwner&,const std::function<bool()>& strategicEnabled,
    const std::function<void()>& notifyStrategicDead);
bool originalAiLiveBotIsDead(const SoldierPlayerOwner&);
}
