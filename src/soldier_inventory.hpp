// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "hand_weapon.hpp"
#include "active_kit_part.hpp"
#include "bundle_child_variant.hpp"
#include "royale_pack.hpp"
#include <set>
namespace bf {
struct SoldierKitWorldGeometry;
struct SoldierKitGeometryCatalog;
struct SoldierKitPartDefinition {
    std::string type,source,bone,geometry;
    size_t sourceLine=0;
    int copyLinksCount=0;
    std::shared_ptr<const ActiveKitProperties> active;
    bool overrideAirMovementInhibitations=false;
    struct Child {std::string name,type,geometry;M4 relative=matrix_identity_float4x4;};
    std::vector<Child> children;
};
struct SoldierKitDefinition {
    std::string name,source,type;
    unsigned team=0;
    float timeToLiveAfterDeath=30; // KitTemplate0xf36ec, authored setter0x82460c.
    std::vector<std::string> weaponIcons;
    struct WornPart {std::string base;unsigned variants;size_t precedingItems;};
    std::vector<WornPart> kitParts;
    std::map<int,std::string> items;
    struct WeaponVariants {std::string base;unsigned count;};
    std::map<int,WeaponVariants> weaponVariants;
    std::map<int,M4> itemRelative;
    std::vector<int> priority;
    int itemType=-1; // ItemTemplate+0x1a0; matched against the soldier container.
    std::shared_ptr<const SoldierKitWorldGeometry> worldGeometry;
    M4 rest=matrix_identity_float4x4; // how a single thing lies on the floor, its lowest point on it
    // Resolved from the same ordered declaration stream as the Kit.
    std::map<std::string,SoldierKitPartDefinition> kitPartDefinitions;
    // SimpleObjectTemplate::getAITemplate: case-sensitive KitTemplate lookup.
    // This is distinct from the Kit item type and its ObjectTemplate name.
    std::string aiTemplate;
};
// Restricted authored Kit/HandFireArms projection, with explicit diagnostics.
// This does not claim original ordered CON execution or drop-in mod support.
struct SoldierInventoryCatalog {
    std::map<std::string,SoldierKitDefinition> kits;
    std::map<std::string,HandWeaponDefinition> items;
    std::vector<std::string> issues;
    // Original manager rejections continue without replacing a declaration.
    std::vector<std::string> consoleWarnings;
    std::shared_ptr<const SoldierKitGeometryCatalog> geometryDeclarations;
    // A name ending in lightKit is the same kit with only its first weapon, the knife: what everybody jumps with
    // in Battle Royale. Its full kit is loaded along with it.
    static constexpr const char* lightKit="@light";
    static SoldierInventoryCatalog load(Vfs&,const std::vector<std::string>& kitNames);
    // With light kits come single things to find: every weapon of these kits and the supplies, as kits of nothing that
    // are seen lying about (looseItem and the thing's key), and each weapon once more for a place it is not made for.
    static constexpr const char* looseItem="@item:";
    static std::string inPlace(const std::string& item,int slot){return item+"@"+std::to_string(slot);}
    static std::string ofPlace(const std::string& item){return item.substr(0,item.find('@'));} // the weapon itself
    RoyaleArms arms;
    void addLooseThings(Vfs&);
    VehicleModels weaponProjection() const;
    unsigned startingShells=0;
    struct EagleEquipment {
        std::array<int,6> startingAmmo{};
        std::map<int,unsigned> slotResource,roundCost;
        std::set<int> startingWeapons;
        unsigned remoteChargeSlot=0;
    };
    std::optional<EagleEquipment> eagle;
};
// What a soldier carries when it is put together from single things: instead of his kit's own items.
struct SoldierPack {
    struct Item {int slot=0;std::string name,icon;int loaded=-1,pocket=0;};
    std::vector<Item> items; // in the order he reaches for them
    std::string type,aiTemplate;
    int select=-1;
};
class SoldierInventory {
    const SoldierInventoryCatalog& definitions_;
    std::unique_ptr<SoldierKitDefinition> own_; // the kit of a pack, which is nobody else's
    const VehicleWeaponCatalog& weapons_;
    const SoldierKitDefinition* kit_=nullptr;
    std::map<int,std::unique_ptr<HandWeaponState>> items_;
    unsigned shells_=0;
    std::array<int,6> eagleAmmo_{};
    std::set<int> eagleWeapons_;
    bool eaglePlunger_=false;
    double eagleChargeModeReady_=0;
    int selected_=-1;
    std::vector<std::string> wornPartNames_;
    struct ActiveWearable {const SoldierKitPartDefinition* definition;ActiveKitState state;};
    std::vector<ActiveWearable> activeParts_;
    std::function<void(int)> selectionObserver_;
    std::function<void(HandWeaponState&)> itemCreated_,itemRemoving_;
    ObjectNode* objectOwner_=nullptr;
    ObjectNode* objectKit_=nullptr;
    ParticleRandom* sharedRandom_;
    unsigned ownedBundleOrdinal_=originalInitialBundleVariantOrdinal;
    unsigned* bundleOrdinal_=&ownedBundleOrdinal_;
    void clearItems();
public:
    SoldierInventory(const SoldierInventoryCatalog&,const VehicleWeaponCatalog&,unsigned* sharedBundleOrdinal=nullptr,ParticleRandom* sharedRandom=nullptr);
    ~SoldierInventory();
    const auto& geometryDeclarations()const{return definitions_.geometryDeclarations;}
    // Bind before first pickup. Hooks follow actual item lifetime, including
    // retention inside a dropped Kit; changing player/selection is not removal.
    void observeItems(std::function<void(HandWeaponState&)> created,std::function<void(HandWeaponState&)> removing);
    // Construct actual items without equipping them. World callers publish
    // Kit ownership and deliver the original AI update before pickupRetained.
    void constructKitItems(const std::string& kit,const SoldierPack* pack=nullptr);
    // The live Kit root must exist before original pickup removes its children.
    // This binds persistent poses without manufacturing geometry/grid objects.
    void constructItemObjectPoses(ObjectNode& actualKitRoot);
    void bindItemObjectOwner(ObjectNode& actualSoldier);
    bool hasItemObjectPoses() const{return objectKit_!=nullptr;}
    void putItemObjectsInKit(ObjectNode& actualKitRoot);
    void pickup(const std::string& kit,double worldTime,
        const std::function<uint32_t()>& resetAnimationDefaults={});
    // Reattach the same dropped Kit's item instances. This does not construct
    // weapons, refill ammunition, reset deviation, or replace projectile pools.
    // World ownership/reparenting and deferred TTL cancellation remain callers.
    void pickupRetained(double worldTime,uint32_t lowerFlags=0,
        const std::function<uint32_t()>& resetAnimationDefaults={},
        const std::function<void()>& beforeEnable={});
    int packSelects_=-1; // a pack knows what to hold first
    bool spendShells(unsigned count);
    bool spendEagleBullet();
    bool consumeEagleGas(unsigned count){
        if(!definitions_.eagle||count>unsigned(eagleAmmo_[5]))return false;
        eagleAmmo_[5]-=int(count);return true;
    }
    unsigned shells() const{return definitions_.eagle?unsigned(eagleAmmo_[4]):shells_;}
    bool collectEagleEquipment(unsigned resource,unsigned amount,unsigned capacity);
    bool usesEagleEquipment() const{return definitions_.eagle.has_value();}
    bool hasEagleDetonatorSelected() const{
        return definitions_.eagle&&selected_>0&&unsigned(selected_)==definitions_.eagle->remoteChargeSlot;
    }
    bool eaglePlunger()const{return hasEagleDetonatorSelected()&&eaglePlunger_;}
    bool eagleChargeModeReady(double time)const{return time>=eagleChargeModeReady_;}
    void selectEaglePlunger(bool enabled,double time){
        if(eaglePlunger_!=enabled){eaglePlunger_=enabled;eagleChargeModeReady_=time+1.;}
    }
    int eagleReserve(unsigned resource)const{return eagleAmmo_.at(resource);}
    const std::set<int>& acquiredEagleWeapons() const{return eagleWeapons_;}
    std::pair<unsigned,unsigned> eagleAmmoReadout() const{
        if(!definitions_.eagle)return {};
        auto resource=definitions_.eagle->slotResource.find(selected_);
        if(resource==definitions_.eagle->slotResource.end())return {};
        return {resource->second,unsigned(eagleAmmo_.at(resource->second))};
    }
    int cycleEagleWeapon(bool forward) const;
    bool select(int index,uint32_t lowerFlags,double worldTime,unsigned recoilRemaining=0);
    // BFSoldier numbered messages 10..17. Message 13 also tries the
    // detonator when enabling slot 4 did not leave the explosive pack active.
    void selectNumbered(int slot,uint32_t lowerFlags,double worldTime,unsigned recoilRemaining);
    bool selectBestLoaded(uint32_t lowerFlags,double worldTime,unsigned recoilRemaining=0);
    void disable(double worldTime);
    void observeSelection(const std::function<void(int)>& f){selectionObserver_=f;}
    HandWeaponState* selectedItem();
    const HandWeaponState* selectedItem() const;
    const SoldierKitDefinition* kit() const{return kit_;}
    int selectedIndex() const{return selected_;}
    const auto& wornPartNames() const{return wornPartNames_;}
    bool hasActiveParts() const{return !activeParts_.empty();}
    std::optional<float> wornPartHeat() const;
    V3 updateActiveParts(uint64_t actions,uint32_t flags,const std::function<bool()>& room,bool& overrideAirMovement);
    V3 handOffsetTarget() const;
    std::string itemName() const;
    const std::map<int,std::unique_ptr<HandWeaponState>>& items() const{return items_;}
    void update(float dt,float fps=30,const std::function<void()>& forwardEjectMessage={},
        const VehicleWeaponUpdateCallbacks* callbacks=nullptr);
};
}
