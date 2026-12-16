// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "supply_depot_definition.hpp"
#include "object_graph.hpp"
#include <optional>
#include <vector>
namespace bf {
struct SupplyWeapon {
    int ammunitionType=0;
    // Original FireArms::reloadAmmo returns UNUSED ammunition, including its
    // auto-reload message. Caller retains PCO-ID then weapon-list ordering.
    std::function<unsigned(unsigned)> reload;
};
bool withinSupplyRadius(ObjectNode& depot,ObjectNode& candidate,float radius);
struct SupplyTarget {
    ObjectNode* object=nullptr;
    int team=0;
    bool alive=true,soldier=true,playerControlTemplate=false;
    std::string templateName;
    // PCO+0x19c starts at -1 and inhibits repair when exactly zero.
    float pcoRepairField19c=-1,hitpoints=0,maxHitpoints=0;
    // Positive restores health; negative damages. The finite-stock soldier
    // exhaustion branch preserves the retail unsigned-negation conversion.
    std::function<void(float)> heal;
    std::vector<SupplyWeapon> weapons;
};
struct SupplyHudState {bool heal=false,ammo=false,repair=false;};
struct SupplyHudPlayer {
    ObjectNode* soldier=nullptr;
    ObjectNode* controlled=nullptr;
    int team=0;
    bool alive=false;
    std::string controlledTemplate;
    std::vector<int> soldierAmmoTypes,vehicleAmmoTypes;
};
// onPaint + show*IconInMenu: availability, not a report of an actual grant.
// The caller supplies only registered, still-present depots and weapon lists.
SupplyHudState originalSupplyHud(const SupplyDepotDefinition&,ObjectNode&,const SupplyHudPlayer&);
class SupplyDepotState {
public:
    explicit SupplyDepotState(SupplyDepotDefinition,std::optional<float> initialUpdateTime);
    // Called in original ordinary-object ID order. Player targets use the
    // PlayerManager list; vehicles use the PCO registry map. No spatial sort.
    bool update(double worldTime,bool ancestorArmorDestroyed,ObjectNode&,
        const std::vector<SupplyTarget>& soldiers,const std::vector<SupplyTarget>& vehicles);
    const SupplyDepotDefinition& definition()const{return definition_;}
    float lastUpdateTime()const{return lastUpdate_.value();}
    bool hasUpdateClock()const{return lastUpdate_.has_value();}
    const std::vector<float>& ammunitionStocks()const{return ammoStock_;}
    const std::vector<int>& ammunitionAllowances()const{return allowance_;}
    uint32_t healthStock()const{return healthStock_;}
private:
    SupplyDepotDefinition definition_;
    std::optional<float> lastUpdate_;
    float healAmount_=0;
    uint32_t healthStock_=0;
    std::vector<float> ammoStock_,ammoTime_,repairStock_;
    std::vector<int> allowance_;
    bool reloading_=false;
    void reload(const SupplyTarget&);
    void heal(const SupplyTarget&);
    void repair(const SupplyTarget&);
};
struct ClientSupplyDepot {
    SupplyDepotState stocks;
    std::vector<uint32_t> repairTemplateIds;
    ClientSupplyDepot(const SupplyDepotDefinition&,const std::function<std::optional<uint32_t>(const std::string&)>&);
};
// The original server constructor and reset divide the random phase as floats.
float originalSupplyInitialTime(int randomValue,float simulationFps);
}
