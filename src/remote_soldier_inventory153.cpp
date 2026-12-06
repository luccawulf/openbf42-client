// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote_actor_world143.hpp"
#include "object_firearm_life151.hpp"
#include "object_kit151.hpp"
#include "object_soldier151.hpp"
#include "soldier_kit_world.hpp"
#include "soldier_stance.hpp"
#include <strings.h>
namespace bf {
namespace {
ObjectNode* itemAt(const ObjectSoldierLife151& soldier,int index){
    return index>0&&size_t(index)<soldier.inventory.size()?soldier.inventory[size_t(index)]:nullptr;
}
}
void RemoteActorWorld143::detachItem(ObjectNode& parent,ObjectNode& item){
    parent.removeChild(item);responses_->addObject(item);
}
void RemoteActorWorld143::attachItem(ObjectNode& parent,ObjectNode& item){
    responses_->removeObject(item);parent.appendChild(item);
    // Stowed weapons can already own meshes while detached from all render roots.
    resources_->geometryBecameReachable();
}
bool RemoteActorWorld143::enableHandItem(ObjectNode& item,bool enable){
    auto& hand=*owner(item)->firearm();
    if(hand.enabled==enable)return false;
    if(enable&&hand.source.hand.cantSelectEmpty&&hand.totalAmmo()==0)return false;
    demand(bool(exactTime_),"Handheld item needs the level clock");
    if(enable){
        const auto& fire=hand.source.fire;
        if(fire.magazineType==1){
            demand(!hand.magazines.empty(),"Handheld resource refill requires its active magazine");
            const float elapsed=float(exactTime_()-double(hand.disabledAt));
            const float amount=simulationFps_*(fire.reloadTime*elapsed);
            demand(std::isfinite(amount)&&amount>=-2147483648.f&&amount<2147483648.f,"Handheld resource refill exceeds integer range");
            const int64_t refill=int64_t(hand.magazines.front())+int(amount);
            hand.magazines.front()=int(std::clamp<int64_t>(refill,INT32_MIN,fire.magazineSize));
        }
        hand.delayedFirePending=false;hand.fireDelay=fire.fireDelay;item.updateFlags(0,0x1001);
    }else{
        item.updateFlags(1,0x1000);hand.disabledAt=float(exactTime_());
        if(hand.predicted)hand.predicted->disable(hand.disabledAt);
        if(hand.predictedSound)hand.presentSound(hand.predictedSound->stop(0,item.worldTransform()));
        auto& timers=hand.timerOwner();timers.reloadRemaining=0;timers.fireRemaining=0;
    }
    hand.messageLocked=true;hand.enabled=enable;return true;
}
void RemoteActorWorld143::applyNumberedWeaponInput(ObjectNode& node,const AiPlayerInput& input,bool replay){
    auto& soldier=*owner(node)->soldier();
    if(soldier.dead||soldier.recoilState||(soldier.stateMachines[0]&&(soldier.stateMachines[0]->flags()&2)))return;
    // GameClient handles each active menu-select channel independently, in order.
    for(int slot=1;slot<=8;++slot){
        if(!input.test(13+slot))continue;
        if(!replay)soldier.recovery.beginMessage();
        if(auto* held=itemAt(soldier,int32_t(soldier.field3c8))){
            auto& gun=*owner(*held)->firearm();
            const float limit=gun.source.hand.changeInhibitTime;
            if(gun.timerOwner().fireRemaining>(limit==-1?0.f:limit))continue;
        }
        selectItem(node,slot,false,replay);
        if(slot==4)if(auto* held=itemAt(soldier,int32_t(soldier.field3c8)))
            if(owner(*held)->definition()!=soldier.explosivePack)selectItem(node,11,false,replay);
    }
}
void RemoteActorWorld143::selectItem(ObjectNode& node,int slot,bool forced,bool replay){
    auto* soldierOwner=owner(node);auto& soldier=*soldierOwner->soldier();
    const int previous=int32_t(soldier.field3c8);
    const auto flags=soldier.stateMachines[0]?soldier.stateMachines[0]->flags():0;
    if(slot==previous||(flags&2))return;
    auto* selected=itemAt(soldier,slot);
    if(!selected){
        if(!forced||(slot>0&&size_t(slot)<soldier.inventory.size()))return;
    }else{
        const auto& hand=owner(*selected)->firearm()->source.hand;
        if(!forced&&hand.linkedItem!=-1)if(auto* linked=itemAt(soldier,hand.linkedItem)){
            const auto& magazines=owner(*linked)->firearm()->magazines;
            if(!magazines.empty()&&magazines.front()>0){selected=linked;slot=hand.linkedItem;}
        }
        if(!enableHandItem(*selected,true))return;
    }
    if(auto* old=itemAt(soldier,previous)){
        if(old->parent==&node)detachItem(node,*old);
        enableHandItem(*old,false);
    }
    soldier.field3c8=uint32_t(slot);
    if(!forced&&!replay){
        const auto* player=static_cast<const PlayerConstruction*>(soldierOwner->pco()->player);
        if(player&&!player->isRemote()&&!player->isAi())weaponSelection.selectItem(slot);
    }
    if(!selected)return;
    if(!selected->parent){selected->updateFlags(0,1);attachItem(node,*selected);}
    const auto& definition=*owner(*selected)->definition();
    soldier.handPosition=definition.firearms->hand.cameraPosition;soldier.handFovModifier=1;
    const auto& data=*soldierOwner->definition()->soldierSkeleton;
    if(data.animations&&soldier.stateMachines[1]){
        const char* prefix=(flags&0x40)?"Ub_LieRaiseWeapon":(flags&0x20)?"Ub_CrouchRaiseWeapon":"Ub_StandRaiseWeapon";
        const int state=data.animations->find(prefix+definition.name);
        if(state>=0)soldier.stateMachines[1]->setCurrent(state);
    }
}
void RemoteActorWorld143::selectBestLoadedWeapon(ObjectNode& node){
    auto* soldierOwner=owner(node);auto& soldier=*soldierOwner->soldier();
    // BFSoldier::selectBestLoadedWeapon 0xd70c4..0xd713c: a client must
    // not choose a remote player's item; disabled active items and lower-body
    // flag2 also suppress the operation. The retained Kit supplies its order.
    auto* player=static_cast<PlayerConstruction*>(soldierOwner->pco()->player);
    if(player&&player->isRemote())return;
    auto* active=itemAt(soldier,int32_t(soldier.field3c8));
    if((active&&(active->flags&1))||!soldier.equippedKit||
        (soldier.stateMachines[0]&&(soldier.stateMachines[0]->flags()&2)))return;
    // 0xd7140..0xd71bc: the empty authored explosive pack selects its
    // detonator slot directly, before consulting the Kit's item priorities.
    if(active&&owner(*active)->definition()==soldier.explosivePack&&!owner(*active)->firearm()->totalAmmo()){
        selectItem(node,11,false);return;
    }
    const auto& priority=definitionFor(*soldier.equippedKit)->kit->priority;
    if(priority.empty())return;
    int selected=priority.front();
    for(int slot:priority)if(auto* candidate=itemAt(soldier,slot);candidate&&owner(*candidate)->firearm()->totalAmmo()!=0){
        selected=slot;break;
    }
    // 0xd7288..0xd72c0 uses the first authored item if none is loaded.
    selectItem(node,int(int8_t(selected)),false);
}
void RemoteActorWorld143::pickupKit(ObjectNode& node,ObjectNode& kit){
    auto* soldierOwner=owner(node);auto* kitOwner=owner(kit);
    demand(soldierOwner&&soldierOwner->soldier()&&kitOwner&&kitOwner->kitItem(),"Kit pickup needs the registered soldier and item");
    auto& soldier=*soldierOwner->soldier();auto& item=*kitOwner->kitItem();
    const auto& definition=*kitOwner->definition();
    auto* player=static_cast<PlayerConstruction*>(soldierOwner->pco()->player);
    for(auto* part=child(kit);part;part=part->sibling){
        auto* member=owner(*part);
        demand(member&&(member->definition()->kitPart||(member->firearm()&&member->firearm()->handHeld)),
            "Kit pickup requires an implemented item or KitPart constructor");
        if(auto* hand=member->firearm()){
            const int slot=hand->source.hand.itemIndex;
            demand(slot>0&&size_t(slot)<soldier.inventory.size(),"Authored kit item index exceeds the soldier inventory");
        }
    }
    if(soldier.equippedKit)dropKit(node);
    while(auto* part=child(kit)){
        auto* member=owner(*part);detachItem(kit,*part);
        if(auto* hand=member->firearm()){
            soldier.inventory[size_t(hand->source.hand.itemIndex)]=part;
            if(node.updateFrequencyType==10)separatePlayerPhysics(*part,true);
            soldier.weapons.push_back(part);enableHandItem(*part,false);
            if(player)hand->ownerId=player->identity().id();
        }else{
            const auto& partData=*member->definition()->kitPart;
            if(player)member->setKitPartTeam(player->team());
            part->updateFlags(soldier.firstPerson?1:0,soldier.firstPerson?0:1);
            const int bone=soldier.visual&&partData.bone?soldier.visual->find(*partData.bone):-1;
            if(bone>=0){
                attachItem(node,*part);
                soldier.wornParts.push_back({part,bone,partData.copyLinksCount});
            }
        }
    }
    for(const auto& [key,name]:runtime_.game().kitTemplates())if(strcasecmp(name.c_str(),definition.name.c_str())==0){
        soldier.kitId=key&255;break;
    }
    soldier.equippedKit=&kit;if(player)item.ownerId=player->identity().id();
    if(player&&!player->isRemote()&&!player->isAi())weaponSelection.setCount(int(definition.kit->weaponIcons.size()));
    selectItem(node,2,false);
    selectBestLoadedWeapon(node);
    const auto& data=*soldierOwner->definition()->soldierSkeleton;
    for(unsigned i=0;i<2;++i)if(auto& machine=soldier.stateMachines[i])machine->reset(data.initialStates[i]);
    selectItem(node,3,false);kit.setPhysicsPosition({0,0,0});
    if(item.enabled){item.enabled=false;kit.updateFlags(1,0);}
    for(auto* weapon:soldier.weapons)owner(*weapon)->firearm()->fakeFire=false;
}
void RemoteActorWorld143::returnKitContents(ObjectNode& node,ObjectNode& kit){
    auto& soldier=*owner(node)->soldier();
    if(auto* active=itemAt(soldier,int32_t(soldier.field3c8))){
        if(active->parent==&node)detachItem(node,*active);
        enableHandItem(*active,false);
    }
    for(size_t i=0;i<soldier.inventory.size();++i)if(i!=7)soldier.inventory[i]=nullptr;
    ObjectNode* heldFlag=nullptr;
    for(auto* weapon:soldier.weapons){
        if(weapon->templateClass==0x949a){heldFlag=weapon;continue;}
        if(weapon->parent==&node)detachItem(node,*weapon);
        attachItem(kit,*weapon);
    }
    soldier.weapons.clear();if(heldFlag)soldier.weapons.push_back(heldFlag);
    for(auto& part:soldier.wornParts)if(part.object->parent==&node){
        detachItem(node,*part.object);part.object->updateFlags(1,0);attachItem(kit,*part.object);
    }
    soldier.wornParts.clear();
    soldier.equippedKit=nullptr;soldier.field3c8=UINT32_MAX;
}
void RemoteActorWorld143::dropKit(ObjectNode& node){
    auto& soldier=*owner(node)->soldier();auto* kit=soldier.equippedKit;if(!kit)return;
    demand(world_&&pcos_&&dropTerrain_,"Kit drop needs the actual level surface and world registries");
    KitDropQueries queries;queries.terrain=dropTerrain_;
    queries.objects=[this](auto start,auto direction){
        GridSegmentResults hits;world_->collisionQuad().querySegment(start,direction,hits);
        queryBinSegment(world_->collisionBinary().root(),start,direction,hits);sortGridSegmentResults(hits,dropSort_);
        return originalKitDropObjectIntersection(start,direction,hits,traversal_,[this](ObjectNode& object){
            const auto& registered=pcos_->objects();
            const auto found=registered.find(world_->entry(object).id);
            return found!=registered.end()&&found->second==&object;
        });
    };
    returnKitContents(node,*kit);
    const auto placement=originalKitDropPlacement(node.worldTransform(),queries);
    auto& item=*owner(*kit)->kitItem();
    if(!item.enabled){item.enabled=true;kit->updateFlags(0,1);kit->updateFrequencyType=0;}
    kit->setRootAbsoluteTransformation(placement);item.ownerId=-1;
}
bool RemoteActorWorld143::infantryHud(ObjectNode& node,HudView& hud)const{
    auto* object=owner(node);if(!object)return false;
    auto* life=object->soldier();if(!life||!life->equippedKit||life->kitId<0)return false;
    const auto* player=static_cast<const PlayerConstruction*>(object->pco()->player);
    if(!player||player->isRemote()||player->isAi())return false;
    hud.alive=player->alive();hud.team=player->team();hud.kit=life->kitId;
    hud.weaponIcons=owner(*life->equippedKit)->definition()->kit->weaponIcons;
    hud.selectingWeapon=weaponSelection.visible;
    hud.highlightedWeapon=weaponSelection.selected;
    if(life->stateMachines[0])hud.pose=soldierPose(life->stateMachines[0]->flags());
    if(const auto* armor=object->directArmorState()){hud.soldierHitPoints=armor->hitpoints;hud.soldierMaxHitPoints=armor->maxHitpoints;}
    auto* selected=itemAt(*life,int32_t(life->field3c8));if(!selected)return true;
    auto definition=owner(*selected)->definition();const auto name=canonical(definition->name);
    auto* hand=owner(*selected)->firearm();if(!hand)return true; // a held CTF flag has no firearm
    hud.activeWeapon=hand->source.hand.itemIndex;
    hud.hasSoldierWeapon=true;hud.soldierWeapon=hand->source.ammoHud;
    hud.scope.showCrossHair=true;
    hud.scope.scopeIndex=hand->sight&&hand->sight->scopeVisible?1:0;
    hud.scope.sniperSight=hand->source.hand.zoom.sniperSight;
    hud.scope.scopeIcon=hand->source.hand.zoom.scopeIcon;hud.scope.sightIcon=hand->source.hand.zoom.sightIcon;
    hud.crosshair={static_cast<CrosshairType>(hand->source.crosshairType),hand->source.crosshairIcon};
    hud.crosshairDeviation=hand->deviation;
    const bool special=name=="medpack"||name=="exppack"||name=="landmineprojectile"||name=="repairpack"||name=="detonator";
    hud.recovery=life->recovery.view(special);
    if(!hud.recovery.kind){
        for(const auto& part:life->wornParts){
            auto* worn=owner(*part.object);
            auto* active=worn->activeWornPart();
            if(!active)continue;
            if(auto heat=active->displayedHeat(*worn->definition()->kitPart->active)){
                hud.recovery={3,*heat};break;
            }
        }
    }
    if(name=="detonator")if(auto* pack=itemAt(*life,4))hand=owner(*pack)->firearm();
    const auto& fire=hand->source.fire;auto& ammo=hud.soldierAmmo;ammo.templateName=name;
    ammo.available=true;ammo.totalAmmo=hand->totalAmmo();ammo.maximumAmmo=fire.magazineSize;
    ammo.currentAmmo=special?ammo.totalAmmo:hand->magazines.empty()?0:hand->magazines.front();
    ammo.magazinesRemaining=special?0:int(hand->magazines.size())-1;ammo.unlimited=ammo.currentAmmo==-1;
    ammo.reloadRemaining=hand->reloadRemaining;ammo.reloadTime=fire.reloadTime;ammo.firePeriod=hand->firePeriod;ammo.deviation=hand->deviation;
    return true;
}
void RemoteActorWorld143::releaseDestroyedInventory(ObjectNode& object){
    auto* holder=owner(object);
    if(!holder)return;
    if(auto* soldier=holder->soldier()){
        if(soldier->equippedKit)returnKitContents(object,*soldier->equippedKit);
    }else if(holder->kitItem()){
        for(auto* root:roots_)if(auto* life=soldierLife(*root);life&&life->equippedKit==&object){
            returnKitContents(*root,object);
            break;
        }
    }
}
}
