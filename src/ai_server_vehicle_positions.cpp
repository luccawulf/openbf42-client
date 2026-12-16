// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_vehicle_positions.hpp"
#include "ai_cover_selection.hpp"
#include "ai_server_spawn_selection.hpp"
#include "jeep_live.hpp"
#include "ai_server_spawned_bot.hpp"
#include "vehicle_registered_weapons.hpp"
namespace bf {
namespace {
template<class T>std::shared_ptr<T> sharedTemplate(std::map<const AiTemplatePlugin*,std::shared_ptr<T>>& states,
        const std::shared_ptr<const AiTemplatePlugin>& declaration){
    demand(bool(declaration),"Missing actual vehicle AI plugin declaration");
    auto& state=states[declaration.get()];
    if(!state)state=std::make_shared<T>(declaration);
    return state;
}
struct MountedWeapon : AiFireWeapon {
    std::unique_ptr<VehicleWeaponState> ownedFirearm;
    VehicleWeaponState& gun;
    std::shared_ptr<AiWeaponTemplate> declaration;
    AiUnitWeapon unit;
    float firedAt=-1,refillRemainder=0;
    VehicleWeaponState::FireCallback subscription;
    MountedWeapon(const VehicleWeaponDefinition& w,VehicleWeaponState* registered,std::shared_ptr<AiWeaponTemplate> d,
        const std::function<double()>& time,const AiHandWeaponWorld::ProjectileInitializer& projectile)
        :ownedFirearm(registered?nullptr:std::make_unique<VehicleWeaponState>(w)),
         gun(registered?*registered:*ownedFirearm),declaration(std::move(d)){
        subscription=gun.addFireCallback([this,time]{firedAt=float(time());});
        originalAiInitializeFireArm(*declaration,gun,unit,projectile);
        unit.getAmmo=[this]{return gun.totalAmmo();};
        unit.update=[]{ }; // WeaponFireArmReal::update has no side effect.
    }
    VehicleWeaponState& firearm() const override{return gun;}
    const AiWeaponTemplate& definition() const override{return *declaration;}
    bool ready() const override{
        return !gun.delayedFirePending()&&gun.ejectRemaining()<=0&&gun.reloadRemaining()<=0&&gun.overheatRemaining()<=0&&
            !(gun.fireRemaining()>0&&gun.fireRemaining()<1.f/gun.definition().roundsPerSecond)&&(!gun.magazineCount()||gun.ammo()>0||gun.ammo()==-1);
    }
    AiUnitWeapon* current(){
        unit.activationInput=declaration->activationInput.value();unit.fireInput=declaration->fireInput.value();
        unit.battleStrength=declaration->battleStrength;unit.healing=declaration->healing;
        return &unit;
    }
};
struct PositionPlugins {
    AiObjectPhysicsNode staticPhysics=originalAiStaticPhysicsNode();
    std::unique_ptr<AiObjectPhysical> physical;
    std::unique_ptr<AiCoverObject> cover;
    std::unique_ptr<AiCoverInformation> coverInfo;
    std::unique_ptr<AiVehicleUnit> unit;
    std::unique_ptr<AiVehicleControl> control;
    std::shared_ptr<AiArmamentTemplateState> armament;
    std::vector<AiUnitWeapon*> slots;
    int activeSlot=0;
    std::map<uint32_t,const AiLiveInformation*> armedRecords;
    AiSoundEmitter emitter;
    AiSoundMobile soundMobile;
    AiSoundArmament soundArmament;
};
}
struct AiServerVehiclePositions::Impl {
    AiServerPlacedSpawnWorld& placed;
    AiRealPositions& positions;
    AiLiveInformationWorld& live;
    VehicleCollisionGraph& graph;
    std::unique_ptr<AiVehicleMotionPlugins> motion;
    std::unique_ptr<AiVehicleCoverGeometry> coverGeometry;
    std::map<size_t,std::shared_ptr<MountedWeapon>> weapons;
    std::map<ObjectNode*,PositionPlugins> plugins;
    std::vector<ObjectNode*> attached;
    std::map<uint32_t,AiCoverSelectionInformation> coverViews;
    AiKnownInformationWorld* knowledge=nullptr;
    std::function<double()> time;
    std::function<AiEnvironmentGrids*()> grids;
    AiKnownSoldierMobile::SectorInformation sectorInformation;
    std::set<ObjectNode*> knownAttached;
    struct KnownWeapon {
        MountedWeapon* source=nullptr;
        ObjectNode* object=nullptr;
        AiUnitWeapon unit;
        float ammo=0,heat=0;
        bool ready=false;
        M4 matrix;
        V3 position{};
        std::vector<std::optional<int>> magazines;
    };
    struct Observation {
        AiKnownInformation* info;
        float health=0,modifier=0;
        std::optional<bool> land,valid;
        V3 landPoint{},linear{},angular{},validPoint{-1,-1,-1};
        std::optional<float> mobileTime;
        std::optional<uint32_t> sector,portal;
        AiInformationUnitState unit;
        std::array<std::optional<KnownWeapon>,8> weapons;
        std::vector<AiUnitWeapon*> slots;
        int active=-1;
        explicit Observation(AiKnownInformation& i):info(&i){}
    };
    std::map<uint32_t,std::shared_ptr<Observation>> observations;
    const std::pair<const size_t,std::shared_ptr<MountedWeapon>>& registeredWeapon(const AiUnitWeapon* slot)const{
        const auto found=std::find_if(weapons.begin(),weapons.end(),[slot](const auto& entry){
            return entry.second && &entry.second->unit==slot;
        });
        demand(found!=weapons.end(),"Armament slot has no registered FireArms");
        return *found;
    }
    const MountedWeapon* lastFired(const PositionPlugins& p)const{
        const MountedWeapon* last=nullptr;
        for(auto* slot:p.slots)if(slot)for(const auto& entry:weapons){
            const auto* gun=entry.second.get();
            if(gun && &gun->unit==slot && gun->firedAt>(last?last->firedAt:-1.f))last=gun;
        }
        return last;
    }
    Observation& observation(uint32_t h)const{
        const auto i=observations.find(h);
        demand(i!=observations.end()&&knowledge&&knowledge->lookup(h)==i->second->info,
            "Vehicle observation belongs to an expired Information generation");
        return *i->second;
    }
    AiInformationUnitProviders knownUnitProviders(Observation& r,PositionPlugins& p)const{
        AiInformationUnitProviders result;
        result.hasArmament=(r.info->flags()&16u)!=0;
        result.weapons=[&r]()->const std::vector<AiUnitWeapon*>&{return r.slots;};
        result.physicalHealth=[&r]{return r.health;};
        result.unit=[&p]()->const AiUnitRuntime&{return p.unit->runtime();};
        result.templateAmmunition=[&p]{return uint32_t(p.unit->objectProperty().ammunition);};
        return result;
    }
    M4 firePose(const VehicleWeaponDefinition& declaration,ObjectNode& object) const {
        if(declaration.fireInCameraDof){
            auto* parent=object.parent;
            while(parent&&graph.model.nodes[graph.index(*parent)].type!="playercontrolobject")parent=parent->parent;
            if(auto* occupant=parent?placed.occupyingPlayer(*parent):nullptr){
                if(auto* local=placed.localWorld();local&&occupant==&local->localPlayerOwner())
                    return local->cameraObjectWorld();
                auto station=placed.occupiedStation(*occupant);
                return station.graph.nodes.at(station.position.camera)->object.worldTransform();
            }
        }
        return object.worldTransform();
    }
    void observeWeapon(KnownWeapon& w,bool constructing)const{
        const auto& source=w.source->gun;const auto& declaration=source.definition();
        // WeaponFireArmKnown calls the transformation and position virtuals separately.
        w.matrix=firePose(declaration,*w.object);w.position=firePose(declaration,*w.object).columns[3].xyz;w.ammo=float(source.totalAmmo());
        if(w.ammo>0){
            demand(declaration.magazines>=0,"Known mounted weapon has invalid finite magazine count");
            if(constructing||w.magazines.size()<size_t(declaration.magazines))w.magazines.resize(size_t(declaration.magazines));
            for(size_t i=0;i<size_t(declaration.magazines);++i){
                const auto& rounds=source.magazineAmmo();
                w.magazines[i]=i<rounds.size()?std::optional<int>(rounds[i]):std::nullopt;
            }
        }
        // FireArms::isReadyToUse 0xedf94. The admitted mounted templates have
        // no paired item, once latches, delayed/disable-on-fire or manual clip eject.
        // A real firing/reload serial persists after a gun becomes ready again.
        w.ready=w.source->ready();
        w.heat=source.heat();
    }
    void observeArmament(Observation& r,PositionPlugins& p){
        demand(p.slots.size()==r.weapons.size(),"Known Armament needs the original eight-slot table");
        r.slots.resize(p.slots.size());
        for(size_t i=0;i<p.slots.size();++i){
            auto* actual=p.slots[i];if(!actual)continue;
            auto weapon=std::find_if(weapons.begin(),weapons.end(),[actual](const auto& pair){
                return pair.second && &pair.second->unit==actual;
            });
            demand(weapon!=weapons.end(),"Known Armament has no actual mounted IWeapon");
            auto& w=r.weapons[i].emplace();w.source=weapon->second.get();w.object=&graph.nodes[weapon->first]->object;
            w.unit=*actual;observeWeapon(w,true);
            w.unit.getAmmo=[&w]{demand(double(w.ammo)>=INT32_MIN&&double(w.ammo)<2147483648.,"Known ammunition cannot be represented");return int(w.ammo);};
            w.unit.update=[this,&w]{observeWeapon(w,false);};r.slots[i]=&w.unit;
            // PCO Armament starts with active index0; an absent active slot
            // searches indices 0..7 and returns the first occupied slot or -1.
            if(r.active<0)r.active=int(i);
        }
    }
    void attachKnowledge(ObjectNode& root){
        demand(knowledge,"Vehicle Known requires the world's shared observer owner");
        auto* position=positions.find(root);auto* primary=position->primary;
        if(!position->isPrimary()){
            demand(primary,"Secondary Known requires its registered primary AI object");
            if(!knownAttached.count(&primary->object))attachKnowledge(primary->object);
        }
        auto& p=plugins.at(&root);AiKnownInformationProviders services;services.time=time;
        auto grid=[this](int side,bool units)->AiInformationGrid&{auto* g=grids();demand(g,"Vehicle observer grid absent");return g->grid(side,units);};
        services.addToGrid=[grid](int side,bool units,uint32_t h){grid(side,units).addInfo(h);};
        services.removeFromGrid=[grid](int side,bool units,uint32_t h){grid(side,units).removeInfo(h);};
        services.safeRemoveFromGrid=[grid](int side,bool units,uint32_t h){grid(side,units).safeRemoveInfo(h);};
        services.addAndUpdateGrid=[grid](int side,bool units,uint32_t h){grid(side,units).addAndUpdatePosition(h);};
        if(p.coverInfo)services.plugins[0]=p.coverInfo->knownFactory(*knowledge,time);
        services.plugins[1]=[this](AiKnownInformation& info,uint32_t h)->std::optional<AiKnownOwnedPlugin>{
            auto r=std::make_shared<Observation>(info);demand(observations.emplace(h,r).second,"Duplicate vehicle Known handle");
            return AiKnownOwnedPlugin{0,[this,r](AiKnownInformationServices& s){
                r->info->publishPlugin(0);s.pluginUpdates[0]=[this,r](double){
                    auto& physical=rootPhysical();r->health=physical.objectHealth();
                    r->modifier=float(std::fma(.5,double(originalAiSCurve(r->health)),.5));
                    r->land=objectTouchingLand(r->landPoint);
                };
            },[this,h]{observations.erase(h);}};
        };
        if(position->definition.plugins[2])services.plugins[2]=[this](AiKnownInformation&,uint32_t h)->std::optional<AiKnownOwnedPlugin>{
            auto r=observations.at(h);
            return AiKnownOwnedPlugin{2,[this,r](AiKnownInformationServices& s){
                r->info->publishPlugin(2);s.pluginUpdates[2]=[this,r](double t){
                    auto& mobile=motion->mobile();r->linear=mobile.objectSpeed();r->angular=mobile.objectSpeed(true);r->mobileTime=float(t);
                    r->sector=mobile.objectSector(r->info->side(),sectorInformation);r->portal=mobile.objectPortal();
                    r->valid=mobile.objectLastValidPosition(r->validPoint);
                };
            },[]{}};
        };
        services.plugins[3]=[this,&p](AiKnownInformation&,uint32_t h)->std::optional<AiKnownOwnedPlugin>{
            auto r=observations.at(h);originalAiInitializeInformationUnitAt(r->unit,time,knownUnitProviders(*r,p));
            return AiKnownOwnedPlugin{3,[this,r,&p](AiKnownInformationServices& s){
                r->info->publishPlugin(3);s.physicalUnitPreliminary=[r]{r->unit.factor=originalAiInformationUnitFactor(r->unit.ammoFraction,r->health);};
                s.pluginUpdates[3]=[this,r,&p](double t){originalAiUpdateInformationUnitAt(r->unit,t,knownUnitProviders(*r,p));};
            },[]{}};
        };
        if(p.armament)services.plugins[4]=[this,&p](AiKnownInformation&,uint32_t h)->std::optional<AiKnownOwnedPlugin>{
            auto r=observations.at(h);observeArmament(*r,p);
            return AiKnownOwnedPlugin{4,[this,r](AiKnownInformationServices& s){
                r->info->publishPlugin(4);s.pluginUpdates[4]=[this,r](double){for(auto& w:r->weapons)if(w)observeWeapon(*w,false);};
            },[]{}};
        };
        if(primary){
            if(auto& cover=plugins.at(&primary->object).coverInfo)services.linked[0]=cover->knownLinkedFactory(*knowledge,time);
            services.linked[1]=[this,physical=services.plugins[1],primary](AiKnownInformation& i,uint32_t h,uint32_t source){
                auto* parent=knowledge->lookup(source);
                demand(parent && &parent->object()==&primary->object,"Secondary Known lost primary Physical generation");
                return physical(i,h);
            };
        }
        services.plugins[5]=[](AiKnownInformation&,uint32_t)->std::optional<AiKnownOwnedPlugin>{return {};}; // 658710
        if(primary)knowledge->attachSecondary(root,primary->object,std::move(services));
        else knowledge->attachPrimary(root,std::move(services));
        knownAttached.insert(&root);
    }
    uint32_t informationForSide(ObjectNode& object,int side){
        auto* position=positions.find(object);demand(position,"Vehicle lacks its AI object");
        if(position->instanceClass==AiObjectClass::PrimaryShared)return live.getSharedInformation(object,side).handle;
        if(side==live.attached(object)->side)return live.getOwnInformation(object).handle;
        demand(knownAttached.count(&object),"Vehicle observer lookup preceded primary/secondary registration");
        return knowledge->getInformation(object,side);
    }
    AiObjectPhysical& rootPhysical()const{
        if(motion)return motion->physical();
        auto* p=plugins.at(&graph.nodes.front()->object).physical.get();
        demand(p,"Vehicle root lacks an authored Physical AI plugin");return *p;
    }
    bool objectTouchingLand(V3& point)const{
        if(!rootPhysical().objectPhysicsEnabled())return !motion||!motion->mobile().objectPositionValid();
        const auto& root=*graph.nodes.front();
        if(!root.mobile)return false; // StaticResponsePhysics leaves the output untouched.
        demand(root.hasResponse,"Vehicle touching-land requires its dynamic ResponsePhysics");
        point=root.terrainIntersectionPoint;
        return root.terrainIntersection;
    }
    bool bound=false;
    Impl(AiServerPlacedSpawnWorld& placed,AiRealPositions& positions,AiLiveInformationWorld& live)
        :placed(placed),positions(positions),live(live),graph(positions.graph()){}
    ~Impl(){
        if(bound)placed.unbindRealPositions(positions);
        for(auto i=attached.rbegin();i!=attached.rend();++i)live.removeObject(**i);
        if(motion)motion->mobile().releaseObject();
    }
    AiUnitWeapon* weapon(size_t i){auto& w=weapons.at(i);return w?w->current():nullptr;}
    AiLiveObjectPlugin armament(size_t owner,PositionPlugins& p){
        AiLiveObjectPlugin out;
        out.initialize=[this,owner,&p]{
            AiUnitObject source;source.playerControlObject=true;
            forEachMountedWeapon(graph,owner,[&](size_t i,const auto&){source.weapons.push_back(weapon(i));});
            const auto ordered=originalAiArmamentSlots(source);
            p.slots.assign(ordered.begin(),ordered.end());
            p.armament->values.initialized=true; // Each registered IWeapon finished SimpleObject::init.
            auto& pos=*positions.find(graph.nodes[owner]->object);
            originalAiArmamentBattleStrength((pos.definition.informationTypes&8)?&p.unit->armamentUnit():nullptr,ordered);
        };
        out.positionChanged=[]{};
        out.createInformation=[this,owner,&p](uint32_t h)->std::optional<AiLiveInformationPlugin>{
            auto* info=live.lookup(h);
            demand(info&&info->object==&graph.nodes[owner]->object&&p.slots.size()==8,"Invalid mounted Armament generation");
            demand(p.armedRecords.emplace(h,info).second,"Duplicate mounted Armament generation");
            auto key=std::make_shared<uint32_t>(h);
            return AiLiveInformationPlugin{4,[](float){},[&p,key]{p.armedRecords.erase(*key);},
                [&p,key](uint32_t destination){auto node=p.armedRecords.extract(*key);demand(!node.empty(),"Armament migration lost retained record");node.key()=destination;demand(p.armedRecords.insert(std::move(node)).inserted,"Armament destination collision");*key=destination;}};
        };
        return out;
    }
    void initialize(Vfs& assets,AiVehicleTemplateCaches& caches,const AiPathfindingSetup& path,const AiServerSoldierWorldSources& src,
        const AiWeaponTemplateRegistry& declarations,const VehicleWeaponCatalog& catalog,
        const AiHandWeaponWorld::ProjectileInitializer& projectile){
        time=src.time;grids=src.grids;sectorInformation=src.sectorInformation;
        auto& root=graph.nodes.front()->object;
        auto* primary=positions.find(root);
        demand(primary&&primary->instanceClass==AiObjectClass::PrimaryReal&&primary->secondaries.empty(),"Vehicle AI requires an uninitialized primary");
        if(primary->definition.plugins[2])motion=std::make_unique<AiVehicleMotionPlugins>(placed,graph,primary->definition,
            sharedTemplate(caches.physical,primary->definition.plugins[1]),path);
        std::map<size_t,VehiclePosition> seats;
        for(auto& seat:vehiclePositions(graph))seats.emplace(seat.owner,seat);
        for(const auto& n:graph.nodes){
            auto* pos=positions.find(n->object);if(!pos)continue;
            if(pos->instanceClass==AiObjectClass::PrimaryShared)live.attachPrimaryShared(n->object,0,pos->definition);
            else if(pos->isPrimary()){
                demand(&root==&n->object,"Independent mobile Real requires its own control and motion providers");
                live.attachPrimary(n->object,0,pos->definition);
            }
            else live.attachSecondary(n->object,0,pos->definition,[pos]{return pos->primary?&pos->primary->object:nullptr;});
            attached.push_back(&n->object);
        }
        std::vector<std::vector<size_t>> children(graph.nodes.size());
        for(size_t i=1;i<graph.nodes.size();++i)children.at(size_t(graph.model.nodes[i].parent)).push_back(i);
        // BundleTemplate::addBundleChilds creates a child (including its own
        // descendants), attaches and initializes it before the next sibling.
        std::vector<bool> constructed(graph.nodes.size());
        std::function<void(size_t)> visit=[&](size_t i){
            constructed[i]=true;
            for(auto child:children[i])visit(child);
            auto& node=graph.model.nodes[i];auto& object=graph.nodes[i]->object;
            auto* pos=positions.find(object);
            if(!pos){
                if(node.type=="firearms"||node.type=="handfirearms"||node.type=="firearmsbundle"){
                    auto& w=weapons[i];auto name=node.properties.find("aitemplate");
                    if(name!=node.properties.end()&&!name->second.empty()){
                        auto d=declarations.named(name->second);
                        // The ordinary SimpleObject factory leaves IWeapon
                        // absent when this name was not found. The registered
                        // physical/manual FireArms remains owned by the world.
                        if(!d)return;
                        demand(node.type=="firearms","Unsupported mounted AI weapon component");
                        auto actual=catalog.weapons.find(node.name);
                        if(actual==catalog.weapons.end()){
                            for(const auto& issue:catalog.issues)if(issue.rfind(node.name+":",0)==0)throw std::runtime_error(issue);
                            throw std::runtime_error("Mounted FireArms unresolved: "+node.name);
                        }
                        auto* world=placed.localWorld();
                        auto* registered=world?world->mountedFirearm(graph,i):nullptr;
                        demand(!world||registered,"Hosted AI weapon requires the registered live FireArms");
                        w=std::make_shared<MountedWeapon>(actual->second,registered,d,src.time,projectile);
                    }
                }
                return;
            }
            const auto& decl=pos->definition;auto& p=plugins[&object];
            AiLiveInformationProviders providers;providers.time=src.time;
            auto grid=[grids=src.grids](int side,bool units)->AiInformationGrid&{
                auto* published=grids?grids():nullptr;
                demand(published,"Vehicle Information requires the published environment grids");
                return published->grid(side,units);
            };
            providers.addToGrid=[grid](int side,bool units,uint32_t h){grid(side,units).addInfo(h);};
            providers.removeFromGrid=[grid](int side,bool units,uint32_t h){grid(side,units).removeInfo(h);};
            providers.moveInGrid=[grid](int side,bool units,uint32_t h){grid(side,units).updatePosition(h);};
            if(decl.plugins[0]){
                if(!coverGeometry)coverGeometry=std::make_unique<AiVehicleCoverGeometry>(assets,graph,caches.portalMeshes);
                p.cover=std::make_unique<AiCoverObject>(object,sharedTemplate(caches.cover,decl.plugins[0]),coverGeometry->services(assets,graph,placed));
                p.coverInfo=std::make_unique<AiCoverInformation>(*p.cover);
                providers.plugins[0]=p.coverInfo->livePlugin(live,src.time);
            }
            const bool shared=pos->instanceClass==AiObjectClass::PrimaryShared;
            // AIObjectReal initializes all six authored object plugins even
            // when SecondaryReal will link its Information to the primary.
            if(decl.plugins[1]&&(!pos->isPrimary()||shared||!motion)){
                if(graph.nodes[i]->mobile){
                    demand(i==0,"Nested mobile AI Physical requires its own PhysicsNode binding");
                    p.staticPhysics=originalAiVehicleRootPhysics(placed,graph);
                }
                if(!coverGeometry)coverGeometry=std::make_unique<AiVehicleCoverGeometry>(assets,graph,caches.portalMeshes);
                const auto services=coverGeometry->services(assets,graph,placed);
                auto physics=[&p](ObjectNode&){return &p.staticPhysics;};
                p.physical=std::make_unique<AiObjectPhysical>(object,sharedTemplate(caches.physical,decl.plugins[1]),
                    AiObjectPhysicalServices{services.geometry,services.traversal,services.armor,physics,physics});
                providers.plugins[1]=p.physical->livePlugin(live,src.time);
            }
            if(shared){
                demand((decl.pluginMask&~3u)==0,"Shared vehicle child declares an unbound AI plugin");
                providers.sharedHierarchyHasNoSecondaryAi=[this,pos,constructed]{
                    return positions.sharedHierarchyHasNoSecondary(*pos,[&](ObjectNode& n){return constructed.at(graph.index(n));});
                };
                live.initialize(object,std::move(providers));
                return;
            }
            if(pos->isPrimary()&&motion){
                providers.plugins[1]=motion->physical().livePlugin(live,src.time);
                providers.plugins[2]=motion->mobile().livePlugin(live,src.time,src.portals);
            }
            AiVehicleUnitServices unitServices;
            unitServices.weapon=[this](size_t node){return weapon(node);};
            unitServices.armamentWeapons=[this,&p](uint32_t h)->const std::vector<AiUnitWeapon*>&{
                demand(p.armedRecords.at(h)==live.lookup(h),"Vehicle Armament generation expired");return p.slots;
            };
            unitServices.physicalHealth=[this](const AiLiveInformation& info){return rootPhysical().health(info.handle);};
            p.unit=std::make_unique<AiVehicleUnit>(graph,i,sharedTemplate(caches.unit,decl.plugins[3]),unitServices);
            providers.plugins[3]=p.unit->livePlugin(live,src.time);
            providers.physicalUnitUpdate=[&p](uint32_t h){p.unit->preliminary(h);};
            if(decl.plugins[4]){
                p.armament=sharedTemplate(caches.armament,decl.plugins[4]);
                providers.plugins[4]=armament(i,p);
            }
            p.control=std::make_unique<AiVehicleControl>(graph,seats.at(i),sharedTemplate(caches.control,decl.plugins[5]),
                [this,i]{return placed.pcoCameraIndex(graph,i);});
            providers.plugins[5]=p.control->livePlugin(live);
            live.initialize(object,std::move(providers));
            if(pos->isPrimary())positions.registerSecondaries(*pos);
        };
        visit(0);
        placed.bindRealPositions(positions,[this](AiRealPositions::Position& p){
            auto* o=&p.object;
            return AiRealPositions::RealSide{live.attached(*o)->side,[this,o](int side){
                auto unit=[this,o]{return &plugins.at(o).unit->armamentUnit();};
                if(knownAttached.count(o))knowledge->setRealSide(*o,side,unit);
                else live.setInitialRealSide(*o,side,unit);
            }};
        },[this](ObjectNode& object,int side){
            const auto* info=live.attached(object);
            return info->side==side||(live.canMigrateRealInformation(object)&&
                (!live.information(object)||knownAttached.count(&object)));
        });
        bound=true;
    }
    const AiSoundEmitter& sound(ObjectNode& object){
        auto& p=plugins.at(&object);
        if(p.emitter.side)return p.emitter;
        const auto& decl=positions.find(object)->definition;
        p.emitter.side=[this,&object]{return live.attached(object)->side;};
        if(decl.plugins[2]){
            p.soundMobile.soundSphereRadius=[this]{
                return motion->mobile().objectSoundSphereRadius();
            };
        }
        if(p.armament){
            p.soundArmament.lastFiredWeapon=[this,&p]()->std::optional<AiHearingWeapon>{
                const auto* last=lastFired(p);
                if(!last)return {};
                return AiHearingWeapon{[last]{return last->firedAt;},[last]{return last->declaration->soundSphereRadius;}};
            };
        }
        p.emitter.armament=[&p]{return p.armament?&p.soundArmament:nullptr;};
        p.emitter.mobile=[&p]{return p.soundMobile.soundSphereRadius?&p.soundMobile:nullptr;};
        p.emitter.positionStorage=[&object]()->AiSoundPositionStorage{
            const auto* matrix=&object.worldTransform();return [matrix]{return matrix->columns[3].xyz;};
        };
        p.emitter.informationForSide=[this,&object](int side){
            return informationForSide(object,side);
        };
        return p.emitter;
    }
};
AiServerVehiclePositions::AiServerVehiclePositions(Vfs& assets,AiServerPlacedSpawnWorld& placed,AiRealPositions& positions,
    AiLiveInformationWorld& live,AiVehicleTemplateCaches& caches,const AiPathfindingSetup& path,
    const AiServerSoldierWorldSources& sources,const AiWeaponTemplateRegistry& declarations,
    const VehicleWeaponCatalog& catalog,AiHandWeaponWorld::ProjectileInitializer projectile)
    :AiServerVehiclePositions(placed,positions,live){
    initialize(assets,caches,path,sources,declarations,catalog,std::move(projectile));
}
AiServerVehiclePositions::AiServerVehiclePositions(AiServerPlacedSpawnWorld& placed,AiRealPositions& positions,AiLiveInformationWorld& live)
    :impl_(std::make_unique<Impl>(placed,positions,live)){}
void AiServerVehiclePositions::initialize(Vfs& assets,AiVehicleTemplateCaches& caches,const AiPathfindingSetup& path,
    const AiServerSoldierWorldSources& sources,const AiWeaponTemplateRegistry& declarations,
    const VehicleWeaponCatalog& catalog,AiHandWeaponWorld::ProjectileInitializer projectile){
    demand(impl_->attached.empty()&&!impl_->motion,"Vehicle AI owner already initialized");
    impl_->initialize(assets,caches,path,sources,declarations,catalog,projectile);
}
AiServerVehiclePositions::~AiServerVehiclePositions()=default;
AiPilotRouteHandler AiServerVehiclePositions::botPilotRoute()const{
    auto* world=impl_->placed.localWorld();
    if(!world||!world->botPilotRouteFactory)return {};
    return world->botPilotRouteFactory(impl_->graph.model.nodes.front().name);
}
const VehicleCollisionGraph& AiServerVehiclePositions::graph()const{return impl_->graph;}
bool AiServerVehiclePositions::owns(ObjectNode& o)const{return impl_->plugins.count(&o);}
AiRealPositions::Position& AiServerVehiclePositions::position(ObjectNode& o)const{
    auto* p=impl_->positions.find(o);demand(p,"Vehicle AI position belongs to a different graph");return *p;
}
const AiCoverSelectionInformation* AiServerVehiclePositions::coverSelection(uint32_t h,ObjectNode& node){
    const auto* real=impl_->live.lookup(h);
    const auto* known=!real&&impl_->knowledge?impl_->knowledge->lookup(h):nullptr;
    if(!real&&!known){impl_->coverViews.erase(h);return nullptr;}
    demand((real?real->object:&known->object())==&node,"Vehicle cover resolved a different object");
    auto& view=impl_->coverViews[h];
    if(view.real==real&&view.known==known)return &view;
    view={};view.real=real;view.known=known;view.knownHandle=h;
    view.cover=impl_->plugins.at(&node).cover.get();
    view.objectTemplateName=[this,&node]()->const std::string&{return impl_->graph.model.nodes.at(impl_->graph.index(node)).name;};
    if((real?real->flags:known->flags())&1u){
        if(real)view.physical=AiCoverSelectionPhysical{
            [this,&node,h]{return physical(node).localBounds(h);},[this,&node,h]{return physical(node).radius(h);}};
        else view.physical=AiCoverSelectionPhysical{[this,h]{return knownLocalBounds(h);},[this,h]{return knownRadius(h);}};
    }
    return &view;
}
AiCoverInformation* AiServerVehiclePositions::coverInformation(ObjectNode& o){return impl_->plugins.at(&o).coverInfo.get();}
int AiServerVehiclePositions::activeFireSlot(uint32_t h) const {
    auto* own=impl_->live.lookup(h);demand(own&&own->object,"Armament requires the current real station");
    auto& p=impl_->plugins.at(own->object);
    demand(p.armament&&p.armedRecords.at(h)==own,"Mounted weapon belongs to another Armament generation");
    // AIObjectArmament::getActiveWeapon 0x6581b4. A fresh PCO selects
    // slot zero, falling through to the first registered non-null slot.
    int slot=p.activeSlot;
    if(!p.slots.at(slot)){
        const auto first=std::find_if(p.slots.begin(),p.slots.end(),[](auto* w){return w;});
        if(first==p.slots.end())return -1;
        slot=int(first-p.slots.begin());
    }
    return slot;
}
std::optional<AiMountedAimWeapon> AiServerVehiclePositions::activeFirearm(uint32_t h) const {
    const int slot=activeFireSlot(h);if(slot<0)return {};
    const auto& p=impl_->plugins.at(impl_->live.lookup(h)->object);
    const auto& [node,gun]=impl_->registeredWeapon(p.slots[slot]);
    return AiMountedAimWeapon{gun->gun,*gun->declaration,
        impl_->firePose(gun->gun.definition(),impl_->graph.nodes[node]->object),unsigned(slot)};
}
V3 AiServerVehiclePositions::fireWeaponPosition(uint32_t h,int slot) const{
    auto* info=impl_->live.lookup(h);
    demand(info,"Mounted weapon position needs live station information");
    const auto& p=impl_->plugins.at(info->object);
    demand(p.armedRecords.at(h)==info,"Mounted weapon position belongs to another Armament");
    const auto& [index,gun]=impl_->registeredWeapon(p.slots.at(slot));
    return impl_->firePose(gun->gun.definition(),impl_->graph.nodes[index]->object).columns[3].xyz;
}
std::shared_ptr<AiFireWeapon> AiServerVehiclePositions::fireWeapon(uint32_t h,int slot) const {
    auto* info=impl_->live.lookup(h);demand(info,"Mounted weapon requires a live Armament");
    auto& p=impl_->plugins.at(info->object);demand(p.armedRecords.at(h)==info,"Mounted slot belongs to an expired station");
    if(slot<0||slot>=int(p.slots.size())||!p.slots[slot])return {};
    return impl_->registeredWeapon(p.slots[slot]).second;
}
bool AiServerVehiclePositions::supportsOrdinaryMountedFire(const AiFireWeapon& weapon){
    const auto& ai=weapon.definition();const auto& object=weapon.firearm().definition();
    const bool matchingInput=(ai.fireInput==8&&object.input=="c_pifire")||
        (ai.fireInput==23&&object.input=="c_pialtfire");
    return ai.initialized&&ai.activationInput==55&&matchingInput&&!ai.isThrown&&!ai.healing&&!ai.indirect&&
        !object.projectile.empty()&&object.magazineType==0;
}
bool AiServerVehiclePositions::hasOrdinaryMountedFire(ObjectNode& node) const{
    const auto& slots=impl_->plugins.at(&node).slots;
    return std::any_of(slots.begin(),slots.end(),[&](const auto* slot){
        return slot&&supportsOrdinaryMountedFire(*impl_->registeredWeapon(slot).second);
    });
}
void AiServerVehiclePositions::rearm(uint32_t h,float amount,int side){
    auto* own=impl_->live.lookup(h);demand(own,"Mounted refill requires its real station");
    auto& p=impl_->plugins.at(own->object);
    demand(p.armedRecords.at(h)==own,"Mounted refill requires its live Armament generation");
    if(own->side!=side)return;
    auto* world=impl_->placed.localWorld();
    auto* player=impl_->placed.occupyingPlayer(*own->object);
    auto* soldier=player?player->soldier():nullptr;
    for(const auto* slot:p.slots)if(slot){
        const auto& [node,weapon]=impl_->registeredWeapon(slot);
        auto& gun=*weapon;
        const auto count=originalAiWeaponRefillRounds(amount,gun.definition().ammunition,gun.refillRemainder);
        if(world&&!gun.ownedFirearm)world->refillMountedWeapon(impl_->graph,node,count,soldier);
        else gun.gun.reloadAmmo(count,[&]{gun.gun.reload();},[&]{if(soldier)soldier->triggerRefillAmmoSound();});
    }
}
void AiServerVehiclePositions::selectFireWeapon(uint32_t h,int slot,int side){
    auto* own=impl_->live.lookup(h);demand(own,"Setting active mounted weapon requires its live station");
    if(own->side!=side)return;
    auto& p=impl_->plugins.at(own->object);
    p.activeSlot=slot>=0&&size_t(slot)<p.slots.size()?slot:0;
}
V3 AiServerVehiclePositions::aimVelocity(const AiLiveInformation& own){
    auto& pos=position(*own.object);
    if(!impl_->motion)return {0,0,0};
    auto& component=mobile();
    if(component.hasInformation(own))return component.speed(own.handle);
    demand(!pos.isPrimary()&&pos.primary,"Secondary weapon has no primary mobile owner");
    auto h=informationForSide(pos.primary->object,own.side);
    return component.hasInformation(h)?component.speed(h):V3{0,0,0};
}
AiVehicleUnit& AiServerVehiclePositions::unit(ObjectNode& o){
    auto* unit=impl_->plugins.at(&o).unit.get();demand(unit,"Object has no authored vehicle Unit plugin");return *unit;
}
AiVehicleControl& AiServerVehiclePositions::control(ObjectNode& o){return *impl_->plugins.at(&o).control;}
AiObjectPhysical& AiServerVehiclePositions::physical(){return impl_->rootPhysical();}
AiObjectPhysical& AiServerVehiclePositions::physical(ObjectNode& object){
    auto& decl=position(object);
    if(decl.instanceClass!=AiObjectClass::PrimaryShared)return physical();
    auto* component=impl_->plugins.at(&object).physical.get();
    demand(component,"Shared vehicle object has no Physical plugin");
    return *component;
}
AiObjectMobile& AiServerVehiclePositions::mobile(){demand(bool(impl_->motion),"This vehicle has no Mobile AI plugin");return impl_->motion->mobile();}
bool AiServerVehiclePositions::touchingLand(uint32_t h,V3& point)const{
    if(const auto* real=impl_->live.lookup(h)){
        demand(impl_->rootPhysical().hasInformation(*real),"Landing query belongs to another Physical generation");
        return impl_->objectTouchingLand(point);
    }
    const auto& seen=impl_->observation(h);
    demand(seen.land.has_value(),"Landing query preceded the first Physical observation");
    point=seen.landPoint;
    return *seen.land;
}
void AiServerVehiclePositions::bindKnowledge(AiKnownInformationWorld& world){
    demand(!impl_->knowledge && &world.handles()==&impl_->live.handles(),"Vehicle observer owner must use the same Information pool once");
    impl_->knowledge=&world;
    auto& root=impl_->graph.nodes.front()->object;
    impl_->attachKnowledge(root);
    for(auto* child:impl_->positions.find(root)->secondaries)impl_->attachKnowledge(child->object);
}
uint32_t AiServerVehiclePositions::informationForSide(ObjectNode& object,int side){return impl_->informationForSide(object,side);}
float AiServerVehiclePositions::longestWeaponRange(uint32_t h)const{
    float maximum=0;
    if(const auto* real=impl_->live.lookup(h)){
        const auto& p=impl_->plugins.at(real->object);
        demand(p.armedRecords.at(h)==real,"Weapon range query lost its Armament generation");
        for(const auto* slot:p.slots)if(slot){
            const auto found=std::find_if(impl_->weapons.begin(),impl_->weapons.end(),
                [slot](const auto& entry){return entry.second && &entry.second->unit==slot;});
            demand(found!=impl_->weapons.end(),"Mounted slot lacks its actual IWeapon");
            maximum=std::max(maximum,found->second->declaration->maximumRange);
        }
    }else{
        const auto& observed=impl_->observation(h);
        demand(observed.info->flags()&16u,"Observed station has no Armament");
        for(const auto& slot:observed.weapons)if(slot)
            maximum=std::max(maximum,slot->source->declaration->maximumRange);
    }
    return maximum;
}
const AiWeaponTemplate* AiServerVehiclePositions::lastFiredWeapon(uint32_t h)const{
    const auto* real=impl_->live.lookup(h);
    auto& node=real?*real->object:impl_->observation(h).info->object();
    const auto& station=impl_->plugins.at(&node);
    demand(station.armament!=nullptr,"Firearm query on a station without Armament");
    const auto* gun=impl_->lastFired(station);
    return gun?gun->declaration.get():nullptr;
}
uint32_t AiServerVehiclePositions::sector(uint32_t h)const{
    if(impl_->live.lookup(h))return impl_->motion->mobile().sector(h,impl_->sectorInformation);
    const auto& seen=impl_->observation(h);
    demand(seen.sector.has_value(),"Vehicle sector precedes its first Mobile observation");
    return *seen.sector;
}
bool AiServerVehiclePositions::isAntiAircraft(uint32_t h)const{
    const auto* real=impl_->live.lookup(h);
    demand(real,"Vehicle Scout requires its current Armament generation");
    const auto& station=impl_->plugins.at(real->object);
    demand(station.armament&&station.armedRecords.at(h)==real,"Vehicle station has no matching Armament");
    return station.armament->values.isAntiAircraft;
}
float AiServerVehiclePositions::knownHealth(uint32_t h)const{return impl_->observation(h).health;}
float AiServerVehiclePositions::knownMaximumHealth(uint32_t h)const{
    (void)impl_->observation(h);
    return impl_->rootPhysical().objectMaximumHealth();
}
int AiServerVehiclePositions::physicalMaterial(ObjectNode& object){
    const auto& graph=impl_->graph;
    const auto& properties=graph.model.nodes.at(graph.index(physical(object).owner())).properties;
    const auto material=properties.find("material");
    return material==properties.end()?-1:std::stoi(material->second);
}
int AiServerVehiclePositions::knownStrengthType(uint32_t h)const{(void)impl_->observation(h);return impl_->rootPhysical().objectStrengthType();}
float AiServerVehiclePositions::knownRadius(uint32_t h)const{(void)impl_->observation(h);return impl_->rootPhysical().objectRadius();}
float AiServerVehiclePositions::knownMass(uint32_t h)const{(void)impl_->observation(h);return impl_->rootPhysical().objectMass();}
GeometryBounds AiServerVehiclePositions::knownLocalBounds(uint32_t h)const{(void)impl_->observation(h);return impl_->rootPhysical().objectLocalBounds();}
bool AiServerVehiclePositions::knownValidPosition(uint32_t h,V3& p)const{
    const auto& observed=impl_->observation(h);
    demand(observed.valid.has_value(),"Known vehicle has no Mobile valid-position observation");
    if(!*observed.valid)return false;
    p=observed.validPoint;return true;
}
V3 AiServerVehiclePositions::knownVelocity(uint32_t h)const{return impl_->observation(h).linear;}
V3 AiServerVehiclePositions::knownPositionEstimate(uint32_t h)const{return knownPositionEstimateAt(h,impl_->time());}
V3 AiServerVehiclePositions::knownPositionEstimateAt(uint32_t h,double targetTime)const{
    const auto& seen=impl_->observation(h);
    demand(seen.mobileTime.has_value(),"Vehicle position estimate preceded the first Mobile observation");
    return originalAiKnownMobileEstimate(*seen.info,seen.linear,*seen.mobileTime,targetTime);
}
void AiServerVehiclePositions::releaseFromSpawner(const AiLiveInformation& info){
    demand(impl_->live.lookup(info.handle)==&info&&info.object,"Spawner release lost its vehicle generation");
    // The spawner compares its last spawned object ID to the AI object's own ID.
    if(info.object==&impl_->graph.nodes.front()->object&&spawnerHolding(*info.object))
        impl_->placed.dropSpawnedObject(impl_->graph);
}
void AiServerVehiclePositions::setTransformation(const AiLiveInformation& info,const M4& pose,int side){
    demand(impl_->live.lookup(info.handle)==&info&&info.object,"Vehicle transform lost its Information generation");
    auto* source=impl_->live.attached(*info.object);
    demand(source&&owns(*info.object),"Vehicle transform requires its registered AI object");
    if(source->side!=side)return;
    demand(info.object==&impl_->graph.nodes.front()->object,"AI vehicle movement requires its controlled hull");
    info.object->setRootAbsoluteTransformation(pose);
}
bool AiServerVehiclePositions::spawnerHolding(ObjectNode& node)const{
    const auto owner=impl_->graph.modelIndex.controlOwner(impl_->graph.index(node));
    if(!owner||*owner!=0)return false; // Only the spawned root receives the spawner's hold.
    const auto& p=impl_->graph.model.spawnPlacement;
    return p&&p->holdObject&&impl_->placed.spawnerHolding(impl_->graph);
}
ObjectNode* AiServerVehiclePositions::spawnerPco(ObjectNode& node)const{
    const auto owner=impl_->graph.modelIndex.controlOwner(impl_->graph.index(node));
    const auto& p=impl_->graph.model.spawnPlacement;
    if(!owner||*owner!=0||!p||!p->parent)return nullptr;
    ObjectNode* spawner=nullptr;bool found=false;
    impl_->placed.visitCollisionGraphs([&](VehicleCollisionGraph& parent,const VehicleRootPhysics&){
        if(parent.model.spawnPlacement!=p->parent)return;
        found=true;const auto control=parent.modelIndex.controlOwner(p->parentNode);
        if(control)spawner=&parent.nodes[*control]->object;
    });
    demand(found,"Placed vehicle's spawner is outside the retained world");
    return spawner;
}
const AiInformationUnitState& AiServerVehiclePositions::knownUnit(uint32_t h)const{return impl_->observation(h).unit;}
const AiSoundEmitter& AiServerVehiclePositions::sound(ObjectNode& o){return impl_->sound(o);}
}
