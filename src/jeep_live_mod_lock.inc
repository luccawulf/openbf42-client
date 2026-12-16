// SPDX-License-Identifier: GPL-3.0-or-later
// Inside JeepLiveWorld::Weapons. All candidates are current hosted game objects.
std::map<int,ModAimTracker> modLocks;
std::map<std::pair<std::string,ModWeaponStation>,std::optional<ModWeaponLockRules>> modLockRules;
std::map<const ObjectNode*,std::vector<Mount*>> stationGuns;

static ModWeaponStation mountedStation(const VehicleDynamics& body){
    const auto& root=body.graph.model.nodes.front();
    return root.type=="playercontrolobject"&&vehicleCategory(root)==2?ModWeaponStation::Aircraft:ModWeaponStation::Other;
}
const ModWeaponLockRules* lockRules(const std::string& round,ModWeaponStation station){
    if(!projectiles.modWeaponLockRules||round.empty())return nullptr;
    auto [i,newEntry]=modLockRules.try_emplace(std::make_pair(round,station));
    if(newEntry)i->second=projectiles.modWeaponLockRules(round,station);
    return i->second?&*i->second:nullptr;
}
bool modShotAllowed(const SoldierPlayerOwner& owner,const void* item,const VehicleWeaponDefinition& gun,ModWeaponStation station){
    if(hostedKitWorld)return hostedKitWorld->modShotAllowed(owner,item,gun,station);
    if(station==ModWeaponStation::Hand&&owner.hand.inventory&&owner.hand.inventory->hasEagleDetonatorSelected()){
        auto source=owner.hand.weaponOwners.find(owner.hand.inventory->selectedIndex());
        if(source!=owner.hand.weaponOwners.end()&&projectiles.liveOwnedProjectiles(source->second)>=4)return false;
    }
    auto rule=lockRules(gun.projectile,station);
    if(!rule)return true;
    if(rule->requireScope){
        const auto* hand=owner.hand.inventory?owner.hand.inventory->selectedItem():nullptr;
        if(!hand||hand!=item||!hand->definition().zoom.useScope||hand->zoom().savedFieldOfView()<=0)return false;
    }
    if(!rule->requireLockToFire)return true;
    const auto lock=modLocks.find(owner.player.id);
    return lock!=modLocks.end()&&lock->second.equipment==item&&lock->second.projectile==gun.projectile&&
        owner.soldier()&&lock->second.soldier==&owner.soldier()->state().object&&
        lock->second.state.acquired&&lock->second.state.targetId.has_value();
}
void updateModAiming(){
    if(!projectiles.modWeaponLockRules)return;
    std::optional<std::vector<ModRunningEngine>> engines;
    auto update=[&](const SoldierPlayerOwner& owner,bool local){
        const auto* soldier=local?world.currentSoldier:owner.soldier();
        if(!owner.player.alive||!soldier||soldier->dead()){modLocks.erase(owner.player.id);return;}
        auto* control=owner.controlledObject();
        const auto driving=local?world.drivenModel():std::optional<size_t>{};
        if(driving)control=&world.bodies[*driving]->graph.nodes.at(*world.occupiedControlNode())->object;
        const auto* actor=&soldier->state().object;
        const void* item=nullptr;
        const VehicleWeaponDefinition* gun=nullptr;
        const ModWeaponLockRules* rule=nullptr;
        M4 aim=matrix_identity_float4x4;
        const ObjectNode* source=nullptr;
        if(local ? driving.has_value() : control&&control!=actor){
            auto station=stationGuns.find(control);
            if(station!=stationGuns.end())for(const auto* mount:station->second){
                if(mount->retired||mount->removed)continue;
                auto& body=*world.bodies[mount->model];
                if(body.removed()||body.destroyed(mount->node))continue;
                const auto& weapon=mount->state.definition();
                rule=lockRules(weapon.projectile,mountedStation(body));
                if(!rule)continue;
                gun=&weapon;item=control;source=&body.graph.nodes.front()->object;
                aim=local?world.cameraObjectWorld():body.graph.nodes[mount->node]->object.worldTransform();
                break;
            }
        }else if(owner.hand.inventory){
            const auto* selected=owner.hand.inventory->selectedItem();
            if(selected){
                gun=&selected->firearms().definition();item=selected;rule=lockRules(gun->projectile,ModWeaponStation::Hand);
                if(rule&&rule->requireScope&&(!selected->definition().zoom.useScope||selected->zoom().savedFieldOfView()<=0))rule=nullptr;
                if(rule)aim=soldier->cameraObjectWorld();
            }
        }
        if(!rule||!gun){modLocks.erase(owner.player.id);return;}
        const auto round=catalog.projectiles.find(rule->lifetimeProjectile.empty()?gun->projectile:rule->lifetimeProjectile);
        if(round==catalog.projectiles.end()){modLocks.erase(owner.player.id);return;}
        const auto range=gun->velocity*round->second.lifetime.first*rule->rangeScale;
        if(!engines)engines=projectiles.modRunningEngines();
        modLocks[owner.player.id].update(world.ticks,item,*actor,gun->projectile,aim,*rule,range,owner.player.team,source,*engines);
    };
    update(world.localPlayerOwner(),true);
    for(const auto* owner:world.hostedDamagePlayers)if(owner&&owner->player.id!=world.player.id)update(*owner,false);
}
void bindModShot(ModProjectileProfile& profile,int player,const VehicleWeaponShot& shot){
    const auto* owner=player==world.player.id?&world.localPlayerOwner():world.damagePlayer(player);
    if(!owner)return;
    profile.shooterTeam=owner->player.team;
    if(auto* controlled=owner->controlledObject()){
        auto root=world.vehicleIdentities.find(&controlled->root());
        if(root!=world.vehicleIdentities.end())profile.shooterRoot=root->second.id;
    }
    auto it=modLocks.find(player);
    if(it!=modLocks.end()&&it->second.state.acquired&&it->second.projectile==shot.projectile)
        profile.targetId=it->second.state.targetId;
}
