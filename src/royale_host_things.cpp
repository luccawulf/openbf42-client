// SPDX-License-Identifier: GPL-3.0-or-later
// The things of a Battle Royale match (royale_pack.hpp) in the world: where they lie, who has them, and what they do.
#include "royale_host.hpp"
#include "ai_hosted_round.hpp"
#include "jeep_live.hpp"
#include "soldier_inventory.hpp"
#include "soldier_preview.hpp"
#include "terrain.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
namespace bf {
namespace {
constexpr float reachAcross=2.6f,reachUp=1.7f; // what one gets at from where one stands: not through the ceiling
constexpr float underFoot=1.35f;               // supplies are picked up by walking over them
simd::float2 flat(V3 p){return simd::float2{p.x,p.z};}
int perFind(RoyaleSupply s){static const int n[]={45,30,10,2,4,1,1,1,1,1,0};return n[size_t(s)];}
}
const RoyaleArms& RoyaleHost::arms()const{static const RoyaleArms none;const auto* c=world_.soldierInventoryCatalog();return c?c->arms:none;}
SoldierPlayerOwner& RoyaleHost::ownerOf(size_t player)const{return player?bots_.bot(player-1):world_.localPlayerOwner();}
// The player here finds his guns on fixed keys; the game's own bots know each weapon by the key it was made for.
int RoyaleHost::slotOf(size_t player,RoyalePack::Place p)const{
    if(!player)return RoyalePack::slots[p];
    const auto i=arms().find(packs_[player].pack.held[p].arm);return i==arms().end()?RoyalePack::slots[p]:i->second.slot;
}
bool RoyaleHost::lay(const RoyaleThing& thing,V3 floor,const Room* room,size_t by){
    if(thing.count<=0&&thing.arm.empty())return false;
    Lying l;l.id=world_.layThing(thing.key(),floor,uniform()*360);if(!l.id)return false;
    l.number=nextThing_++;l.thing=thing;l.at=floor;l.from=flat(floor);l.by=by;
    if(room){l.work=room->work;l.indoors=true;if(room->from)l.from=*room->from;else l.bots=false;}
    things_.push_back(std::move(l));return true;
}
void RoyaleHost::layLoot(size_t sites){
    std::vector<std::pair<std::string,float>> guns,sidearms,thrown;
    for(const auto& [id,arm]:arms()){
        using U=RoyaleArm::Use;
        if(arm.use==U::Gun)guns.push_back({id,arm.ammo==RoyaleAmmo::Rockets?.22f:1.f});
        else if(arm.use==U::Pistol)sidearms.push_back({id,1});
        else if(arm.use==U::Throw)thrown.push_back({id,arm.title=="Grenades"?3.f:1.f});
    }
    demand(!guns.empty(),"Battle Royale needs weapons in the level's kits");
    const auto pick=[&](const std::vector<std::pair<std::string,float>>& from){
        float all=0;for(const auto& f:from)all+=f.second;float at=uniform()*all;
        for(const auto& f:from)if((at-=f.second)<=0)return f.first;
        return from.back().first;
    };
    const auto some=[&](RoyaleSupply s){return RoyaleThing{"",s,perFind(s),1};};
    const auto supply=[&]{
        const float u=uniform();
        if(u<.22f&&!thrown.empty()){const auto id=pick(thrown);return RoyaleThing{id,RoyaleSupply::None,arms().at(id).magazine,1};}
        return some(u<.44f?RoyaleSupply::Bandage:u<.52f?RoyaleSupply::FirstAid:u<.65f?RoyaleSupply::Vest:u<.70f?RoyaleSupply::HeavyVest:
            u<.83f?RoyaleSupply::Helmet:u<.88f?RoyaleSupply::HeavyHelmet:u<.94f?RoyaleSupply::Light:RoyaleSupply::Rifle);
    };
    // What lies in one place: mostly a gun with what it shoots, sometimes with more.
    const auto find=[&]{
        std::vector<RoyaleThing> all;const float u=uniform();
        if(u<.8f){
            const auto id=u<.7f||sidearms.empty()?pick(guns):pick(sidearms);const auto& arm=arms().at(id);
            all.push_back({id,RoyaleSupply::None,arm.magazine,1});all.push_back(some(RoyaleSupply(int(arm.ammo))));
            if(uniform()<.25f)all.push_back(some(RoyaleSupply(int(arm.ammo))));
        }else all.push_back(supply());
        if(uniform()<.4f)all.push_back(supply());
        return all;
    };
    std::vector<std::vector<size_t>> houses(roomHouses_);
    for(size_t i=0;i<rooms_.size();++i)houses[rooms_[i].house].push_back(i);
    const auto put=[&](size_t r){ // beside each other, where one can stand
        std::vector<size_t> spots{r};
        for(const size_t o:houses[rooms_[r].house]){
            const V3 d=rooms_[o].at-rooms_[r].at;const float far=simd::length(flat(d));
            if(o!=r&&std::fabs(d.y)<.35f&&far>.5f&&far<2.1f&&std::none_of(spots.begin(),spots.end(),[&](size_t s){return simd::length(flat(rooms_[o].at-rooms_[s].at))<.5f;}))spots.push_back(o);
        }
        for(size_t i=spots.size();i>2;--i)std::swap(spots[i-1],spots[1+size_t(uniform()*float(i-1))%(i-1)]);
        size_t n=0;
        for(const auto& thing:find()){
            V3 at=rooms_[spots[n%spots.size()]].at;
            if(n>=spots.size()){const float a=uniform()*6.2831853f;at+=V3{std::cos(a)*.3f,0,std::sin(a)*.3f};} // a cupboard: on a heap
            lay(thing,at,&rooms_[r]);++n;
        }
    };
    // House by house, in a new order each round, so that none has a second find before every other has one.
    std::vector<size_t> order(houses.size()),taken(houses.size(),0);for(size_t i=0;i<order.size();++i)order[i]=i;
    std::vector<V3> laid;
    const auto fill=[&](size_t wanted,size_t share,float apart){ // one for so many places of a house, so many metres apart
        for(size_t round=0;round<20&&laid.size()<wanted;++round){
            for(size_t i=order.size();i>1;--i)std::swap(order[i-1],order[size_t(uniform()*float(i))%i]);
            for(const size_t h:order){
                if(laid.size()>=wanted)break;
                if(taken[h]>=std::max<size_t>(1,houses[h].size()/share))continue; // a shed holds one
                for(int tries=0;tries<20;++tries){
                    const size_t r=houses[h][size_t(uniform()*float(houses[h].size()))%houses[h].size()];
                    if(std::any_of(laid.begin(),laid.end(),[&](V3 o){return simd::distance_squared(o,rooms_[r].at)<apart*apart;}))continue;
                    put(r);laid.push_back(rooms_[r].at);++taken[h];break;
                }
            }
        }
    };
    fill(sites,5,4.5f); // one find for every five places of a house
    fill(sites*5/8,2,2.4f); // few buildings: fuller ones, so that every second player at least finds a weapon
    // Only where there are next to no buildings at all does anything lie in the open.
    for(size_t tries=0;laid.size()<std::min<size_t>(sites/2,8)&&tries<sites*40;++tries){
        const auto p=land_[size_t(uniform()*float(land_.size()))%land_.size()];const V3 at{p.x,terrain_.facetedCollisionSurfaceAt(p.x,p.y).height,p.y};
        if(std::any_of(laid.begin(),laid.end(),[&](V3 o){return simd::distance_squared(o,at)<25*25;}))continue;
        size_t n=0;
        for(const auto& thing:find()){
            const float a=float(n)*2.1f;V3 beside=n?at+V3{std::cos(a)*.8f,0,std::sin(a)*.8f}:at;
            beside.y=terrain_.facetedCollisionSurfaceAt(beside.x,beside.z).height;lay(thing,beside);++n;
        }
        laid.push_back(at);
    }
}
V3 RoyaleHost::floorBy(const SoldierPreview& soldier,V3 beside)const{
    auto& body=const_cast<SoldierPreview&>(soldier);const float feet=body.state().object.worldPosition().y+body.footOffsetY();
    const float ground=terrain_.facetedCollisionSurfaceAt(beside.x,beside.z).height;
    // Upstairs his own floor; out of the air and off a lorry the ground.
    beside.y=std::fabs(ground-feet)<1.1f||ground>feet||body.falling()||body.parachuteOpen()||body.seated()?ground:feet;return beside;
}
void RoyaleHost::spread(const SoldierPreview& soldier,std::vector<RoyaleThing> all,size_t by){
    const V3 at=const_cast<SoldierPreview&>(soldier).state().object.worldPosition();const float turn=uniform()*6.2831853f;size_t n=0;
    for(const auto& thing:all){
        const float a=turn+float(n)*2.399963f,out=.35f+.16f*std::sqrt(float(n))*2;
        lay(thing,floorBy(soldier,at+V3{std::cos(a)*out,0,std::sin(a)*out}),nullptr,by);++n;
    }
}
void RoyaleHost::forget(size_t index){world_.removeSoldierKit(things_[index].id);things_[index]=std::move(things_.back());things_.pop_back();}
bool RoyaleHost::take(size_t player,uint32_t number){
    auto& c=packs_[player];const auto found=std::find_if(things_.begin(),things_.end(),[&](const Lying& l){return l.number==number;});
    if(found==things_.end())return false;
    auto* soldier=player?ownerOf(player).soldier():human_;if(!soldier)return false;
    std::optional<RoyalePack::Place> hand;
    if(!player)if(const auto* inventory=ownerOf(0).hand.inventory.get())for(const auto p:{RoyalePack::First,RoyalePack::Second})if(inventory->selectedIndex()==slotOf(0,p))hand=p;
    if(player&&!found->thing.arm.empty()){ // one gun is enough for a bot, and he changes it for a better one only
        const auto arm=arms().find(found->thing.arm);if(arm==arms().end())return false;
        if(arm->second.use==RoyaleArm::Use::Gun&&c.pack.armed()&&arms().at(c.pack.held[RoyalePack::First].arm).worth>=arm->second.worth)return false;
        if(arm->second.use==RoyaleArm::Use::Gun&&c.pack.armed())spread(*soldier,{c.pack.put(RoyalePack::First)},player);
        // Two things on one key he can't have.
        if(arm->second.use==RoyaleArm::Use::Throw){for(const auto p:{RoyalePack::First,RoyalePack::Pistol})if(!c.pack.held[p].arm.empty()&&slotOf(player,p)==arm->second.slot)return false;}
        else if(!c.pack.held[RoyalePack::Throw].arm.empty()&&slotOf(player,RoyalePack::Throw)==arm->second.slot)spread(*soldier,{c.pack.put(RoyalePack::Throw)},player);
    }
    const auto index=size_t(found-things_.begin());const V3 at=found->at;const std::string arm=found->thing.arm;const auto what=found->thing.supply;const auto before=c.pack.held;
    const auto taken=c.pack.take(found->thing,arms(),hand);if(taken.took<=0)return false;
    for(size_t p=0;p<before.size();++p)if(c.pack.held[p].arm!=before[p].arm||c.pack.held[p].count!=before[p].count){
        c.inHands[p]=false; // what the world has there is another one, until it is built anew
        if(p<=RoyalePack::Second&&!hand)c.select=slotOf(player,RoyalePack::Place(p)); // a gun rather than the knife
    }
    if(arm.empty()&&found->thing.supply<RoyaleSupply::Vest&&taken.took<found->thing.count)found->thing.count-=taken.took;
    else if(!arm.empty()&&arms().at(arm).use==RoyaleArm::Use::Throw&&taken.back.empty()&&taken.took<found->thing.count)found->thing.count-=taken.took;
    else forget(index);
    for(const auto& back:taken.back)lay(back,at,nullptr,player); // in exchange, where the other lay
    if(taken.rearmed)c.changed=true;
    if(!player){
        soldier->triggerRefillAmmoSound();
        std::cout<<"[pack] took "<<(arm.empty()?royaleSupplyTitle(what):arms().at(arm).title)<<" x"<<taken.took<<(taken.back.empty()?"":", put "+std::to_string(taken.back.size())+" back")<<std::endl;
    }
    return true;
}
bool RoyaleHost::within(const SoldierPreview& soldier,const Lying& l,float across)const{
    auto& body=const_cast<SoldierPreview&>(soldier);const V3 at=body.state().object.worldPosition();const float feet=at.y+body.footOffsetY();
    return simd::distance_squared(flat(at),flat(l.at))<across*across&&l.at.y>feet-1.f&&l.at.y<feet+reachUp;
}
// Whether he is glad of it without being asked.
bool RoyaleHost::useful(size_t player,const RoyaleThing& t)const{
    const auto& pack=packs_[player].pack;if(pack.room(t,arms())<=0)return false;
    if(!t.arm.empty()){
        const auto& arm=arms().at(t.arm);
        return arm.use==RoyaleArm::Use::Gun?!pack.armed():arm.use==RoyaleArm::Use::Pistol?pack.held[RoyalePack::Pistol].arm.empty():
            arm.partner.empty()&&(pack.held[RoyalePack::Throw].arm.empty()||pack.held[RoyalePack::Throw].arm==t.arm);
    }
    return t.supply>RoyaleSupply::Rockets||pack.shoots(RoyaleAmmo(int(t.supply)),arms());
}
void RoyaleHost::put(size_t player,RoyaleThing thing){
    auto* soldier=player?ownerOf(player).soldier():human_;if(!soldier||(thing.arm.empty()&&thing.supply==RoyaleSupply::None))return;
    auto& object=soldier->state().object;const V3 ahead=object.worldTransform().columns[2].xyz,at=object.worldPosition();
    const float side=(uniform()-.5f)*.9f;const V3 way=simd::normalize(V3{ahead.x,0,ahead.z}+V3{ahead.z,0,-ahead.x}*side);
    lay(thing,floorBy(*soldier,at+way*.9f),nullptr,player);
}
// Between the pack and the hands: rounds that went into a gun leave the pocket, and what changed is built anew.
void RoyaleHost::carry(size_t player){
    auto& c=packs_[player];auto& owner=ownerOf(player);auto* soldier=player?owner.soldier():human_;auto* inventory=owner.hand.inventory.get();
    if(!owner.player.alive||!soldier||soldier->dead()||!inventory||!inventory->kit())return;
    const auto gun=[&](RoyalePack::Place p)->HandWeaponState*{
        if(c.pack.held[p].arm.empty())return nullptr;
        const auto i=inventory->items().find(slotOf(player,p));return i==inventory->items().end()?nullptr:i->second.get();
    };
    if(c.built){
        for(const auto p:{RoyalePack::First,RoyalePack::Second,RoyalePack::Pistol,RoyalePack::Throw}){
            auto* item=gun(p);if(!item||!c.inHands[p])continue;
            auto& held=c.pack.held[p];const auto& arm=arms().at(held.arm);held.count=std::max(0,item->firearms().ammo());
            if(p==RoyalePack::Throw){if(!held.count&&arm.partner.empty()){held={};c.changed=true;}continue;}
            const int kind=int(arm.ammo);if(kind>3)continue;
            const int behind=item->firearms().roundsBehind();
            if(behind!=c.shown[size_t(kind)])c.pack.rounds[size_t(kind)]=std::clamp(c.pack.rounds[size_t(kind)]+behind-c.shown[size_t(kind)],0,RoyalePack::most(RoyaleSupply(kind)));
        }
    }
    if(c.changed){
        SoldierPack pack;const auto& clothes=inventory->kit()->name;const auto* catalog=world_.soldierInventoryCatalog();
        const auto authored=catalog->kits.find(canonical(clothes));if(authored==catalog->kits.end())return;
        const int now=inventory->selectedIndex();bool still=now==1;
        for(const auto p:{RoyalePack::First,RoyalePack::Second,RoyalePack::Pistol,RoyalePack::Throw}){
            const auto& held=c.pack.held[p];if(held.arm.empty())continue;
            const auto& arm=arms().at(held.arm);const int slot=slotOf(player,p);const bool loose=p!=RoyalePack::Throw&&arm.ammo!=RoyaleAmmo::None;
            pack.items.push_back({slot,slot==arm.slot?held.arm:SoldierInventoryCatalog::inPlace(held.arm,slot),arm.icon,held.count,loose?c.pack.rounds[size_t(arm.ammo)]:0});
            if(!arm.partner.empty())if(const auto i=catalog->items.find(arm.partner);i!=catalog->items.end())pack.items.push_back({i->second.itemIndex,arm.partner,{},-1,0});
            if(pack.type.empty()&&p!=RoyalePack::Throw){pack.type=arm.type;pack.aiTemplate=arm.aiTemplate;}
            still|=slot==now;
        }
        if(const auto knife=authored->second.items.find(1);knife!=authored->second.items.end())
            pack.items.push_back({1,knife->second,authored->second.weaponIcons.empty()?std::string{}:authored->second.weaponIcons.front(),-1,0});
        if(pack.items.empty())return;
        // He goes on with what he held, unless that was the knife and there is a gun now.
        pack.select=c.select>0?c.select:!still||now==1?pack.items.front().slot:now;
        if(!world_.equipSoldierPack(owner,pack))return;
        c.changed=false;c.built=true;c.select=-1;inventory=owner.hand.inventory.get();if(player)bots_.forgetWeapon(player-1);
        for(int p=0;p<RoyalePack::Places;++p)c.inHands[size_t(p)]=!c.pack.held[size_t(p)].arm.empty();
        c.shots=0;
    }
    c.shown=c.pack.rounds;
    for(const auto p:{RoyalePack::First,RoyalePack::Second,RoyalePack::Pistol}){
        auto* item=gun(p);if(!item||!c.inHands[p])continue;const auto& arm=arms().at(c.pack.held[p].arm);if(arm.ammo==RoyaleAmmo::None)continue;
        if(const int pocket=c.pack.rounds[size_t(arm.ammo)];item->firearms().roundsBehind()!=pocket)item->firearms().carryRounds(item->firearms().ammo(),pocket);
    }
}
bool RoyaleHost::mend(size_t player,RoyaleSupply with){
    auto& c=packs_[player];auto* soldier=player?ownerOf(player).soldier():human_;const auto* armor=soldier?soldier->obstacleArmor():nullptr;
    if(!armor||armor->destroyed||c.mending.going()||c.pack.supply(with)<=0||soldier->seated())return false;
    if(!RoyaleHealing::helps(with,armor->hitpoints/std::max(1.f,armor->maxHitpoints)))return false;
    c.mending={with,RoyaleHealing::seconds(with),RoyaleHealing::seconds(with)};
    const auto* item=ownerOf(player).hand.inventory?ownerOf(player).hand.inventory->selectedItem():nullptr;c.shots=item?item->firearms().fireSerial():0;
    return true;
}
void RoyaleHost::things(SoldierPreview& human,const JeepLiveInput& in,float seconds){
    human_=&human;
    for(size_t i=0;i<packs_.size();++i){
        auto& c=packs_[i];auto& owner=ownerOf(i);auto* soldier=i?owner.soldier():&human;
        const bool alive=owner.player.alive&&soldier&&!soldier->dead();
        if(alive){c.was=true;c.last=soldier->state().object.worldPosition();}
        else if(c.was){ // all he had lies round him
            c.was=false;auto all=c.pack.spill();const V3 at=c.last;const float ground=terrain_.facetedCollisionSurfaceAt(at.x,at.z).height;
            if(soldier&&std::max(ground,at.y)>terrain_.waterLevelAt(at)-.5f)spread(*soldier,std::move(all),SIZE_MAX);
            c=Carried{};continue;
        }
        if(!alive)continue;
        c.hurt+=seconds;
        if(c.mending.going()){
            const auto* item=owner.hand.inventory?owner.hand.inventory->selectedItem():nullptr;
            if(soldier->seated()||(item&&item->firearms().fireSerial()!=c.shots&&c.built)||(!i&&(in.fire||in.seat)))c.mending={};
            else if((c.mending.left-=seconds)<=0){
                auto* armor=soldier->obstacleArmor();
                if(armor&&!armor->destroyed&&c.pack.put(c.mending.with,1).count>0){
                    const float now=armor->hitpoints/std::max(1.f,armor->maxHitpoints);
                    armor->heal((RoyaleHealing::after(c.mending.with,now)-now)*armor->maxHitpoints);
                }
                c.mending={};
            }
        }
        carry(i);
    }
    // The bags the game itself leaves behind have nothing in them here.
    if(tick_%10==0)for(const auto& kit:world_.droppedSoldierKits())if(!kit.definition||kit.definition->name.rfind(SoldierInventoryCatalog::looseItem,0)!=0)world_.removeSoldierKit(kit.identity);
    const bool free=players_[0].alive&&!human.seated()&&air_[0].state==Air::State::Down;
    near_.clear();kitNear_.clear();nearest_=0;
    if(!free)return;
    if(tick_%4==0)for(size_t n=0;n<things_.size();++n){ // what lies in his way
        const auto& l=things_[n];
        if(l.thing.arm.empty()&&l.by!=0&&within(human,l,underFoot)&&useful(0,l.thing)){take(0,l.number);break;}
    }
    using W=RoyaleAsk::What;auto& mine=packs_[0];const bool asks=in.royale.what!=W::Nothing;
    const V3 at=human.state().object.worldPosition();
    for(const auto& l:things_)if(within(human,l,reachAcross))near_.push_back({l.number,l.thing,simd::distance(l.at,at),packs_[0].pack.room(l.thing,arms())>0});
    std::stable_sort(near_.begin(),near_.end(),[](const Near& a,const Near& b){return (!a.thing.arm.empty())!=(!b.thing.arm.empty())?!a.thing.arm.empty():a.away<b.away;});
    float best=1e9f;
    for(const auto& n:near_)if(n.fits){ // a gun rather than a box of rounds, and what is of use first
        const float far=n.away+(n.thing.arm.empty()?2.f:0.f)+(useful(0,n.thing)?0.f:1.5f);if(far<best){best=far;nearest_=n.number;}
    }
    if(asks&&!asked2_)switch(in.royale.what){
        case W::Take:if(std::any_of(near_.begin(),near_.end(),[&](const Near& n){return n.number==in.royale.thing;}))take(0,in.royale.thing);break;
        case W::TakeNear:if(nearest_)take(0,nearest_);break;
        case W::Put:if(in.royale.which<RoyalePack::Places&&!mine.pack.held[in.royale.which].arm.empty()){
                mine.mending={};put(0,mine.pack.put(RoyalePack::Place(in.royale.which)));mine.changed=true;
            }break;
        case W::PutSupply:if(in.royale.which<royaleSupplies)put(0,mine.pack.put(RoyaleSupply(in.royale.which),in.royale.count));break;
        case W::Mend:if(in.royale.which<royaleSupplies)mend(0,RoyaleSupply(in.royale.which));break;
        default:break;
    }
    asked2_=asks;
    if(nearest_)for(const auto& n:near_)if(n.number==nearest_)kitNear_=n.thing.arm.empty()?royaleSupplyTitle(n.thing.supply):arms().at(n.thing.arm).title;
}
RoyaleMine RoyaleHost::mine()const{
    RoyaleMine m;const auto& c=packs_[0];m.pack=c.pack;m.arms=&arms();m.mending=c.mending;m.near=near_;m.nearest=nearest_;
    const auto& owner=ownerOf(0);m.open=players_[0].alive&&air_[0].state==Air::State::Down&&owner.hand.inventory;
    if(owner.hand.inventory)for(int p=0;p<RoyalePack::Places;++p)if(owner.hand.inventory->selectedIndex()==RoyalePack::slots[size_t(p)]&&!c.pack.held[size_t(p)].arm.empty())m.inHand=p;
    return m;
}
// What a bullet leaves of itself behind a vest or a helmet.
float RoyaleHost::armour(const SoldierPlayerOwner& victim,float amount,bool head){
    for(size_t i=0;i<packs_.size();++i)if(&ownerOf(i)==&victim){
        const auto* soldier=i?ownerOf(i).soldier():human_;const auto* armor=soldier?soldier->obstacleArmor():nullptr;if(!armor||armor->maxHitpoints<=0)return amount;
        packs_[i].hurt=0;return packs_[i].pack.protect(amount/armor->maxHitpoints,head)*armor->maxHitpoints;
    }
    return amount;
}
// What a bot looks for: first a gun, then rounds for it, and what keeps him alive. How much nearer it may be counted.
std::optional<float> RoyaleHost::wish(size_t player,const Lying& l,bool looting)const{
    const auto& pack=packs_[player].pack;const bool armed=pack.armed();
    if(!l.thing.arm.empty()){
        const auto& arm=arms().at(l.thing.arm);
        if(arm.use==RoyaleArm::Use::Gun)return armed?std::nullopt:std::optional(arm.ammo==RoyaleAmmo::Rockets?120.f:0.f);
        return {};
    }
    if(!armed||!useful(player,l.thing))return {};
    if(l.thing.supply<=RoyaleSupply::Rockets){
        const auto& gun=arms().at(pack.held[RoyalePack::First].arm);const int have=pack.supply(l.thing.supply)+pack.held[RoyalePack::First].count;
        return have<=gun.magazine?std::optional(60.f):looting&&have<gun.magazine*3?std::optional(230.f):std::nullopt;
    }
    if(!looting)return {};
    return l.thing.supply>=RoyaleSupply::Vest?235.f:pack.supply(l.thing.supply)<2?245.f:std::optional<float>{};
}
void RoyaleHost::gatherUp(size_t player,V3 spot){ // what else of use lies beside the thing he came for
    for(int rounds=0;rounds<8;++rounds){
        const Lying* next=nullptr;
        for(const auto& l:things_)if(l.by!=player&&simd::distance_squared(l.at,spot)<3.2f*3.2f&&useful(player,l.thing)){next=&l;if(!l.thing.arm.empty())break;}
        if(!next||!take(player,next->number))return;
    }
}
}
