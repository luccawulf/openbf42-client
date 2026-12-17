// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>
// What one carries in Battle Royale: a knife, two guns, a pistol, something to throw, rounds by the kind of gun that
// takes them, bandages, a vest and a helmet. Only rules: no world, no screen, and the weapons are names with what one
// has to know of them, whatever game they come from.
namespace bf {
enum class RoyaleAmmo:uint8_t {Light,Rifle,Shells,Rockets,None};
enum class RoyaleSupply:uint8_t {Light,Rifle,Shells,Rockets,Bandage,FirstAid,Vest,HeavyVest,Helmet,HeavyHelmet,None};
constexpr int royaleSupplies=int(RoyaleSupply::None);
inline const char* royaleSupplyTitle(RoyaleSupply s){
    static const char* titles[]={"Light ammo","Rifle ammo","Shells","Explosive rounds","Bandages","First aid kit","Vest","Heavy vest","Helmet","Heavy helmet",""};
    return titles[size_t(s)];
}
// As a name in the same catalogue the weapons are in, for what lies about.
inline std::string royaleSupplyKey(RoyaleSupply s){return "+"+std::to_string(int(s));}
struct RoyaleArm {
    enum class Use:uint8_t {Knife,Pistol,Gun,Throw,Other} use=Use::Other;
    std::string title,icon;
    RoyaleAmmo ammo=RoyaleAmmo::None;
    int magazine=1;       // rounds it holds; of things to throw, how many one finds at a time
    int slot=0;           // where the game itself puts it
    std::string partner;  // what has to come along: the charge's detonator
    std::string type,aiTemplate; // of the kit it belongs to, for the bots' judgement
    float worth=1;        // to a bot, against men
};
using RoyaleArms=std::map<std::string,RoyaleArm>;
// One thing, lying about or handed over.
struct RoyaleThing {
    std::string arm;                              // a weapon; empty for a supply
    RoyaleSupply supply=RoyaleSupply::None;
    int count=1;                                  // rounds in the gun, how many to throw, how many of a supply
    float left=1;                                 // of a vest's or a helmet's strength
    std::string key()const{return arm.empty()?royaleSupplyKey(supply):arm;}
};
struct RoyalePack {
    enum Place:uint8_t {First,Second,Pistol,Throw,Places};
    static constexpr std::array<int,Places> slots{3,5,2,4}; // the keys a player here finds them on
    struct Held {std::string arm;int count=0;};
    std::array<Held,Places> held;
    std::array<int,4> rounds{};
    int bandages=0,firstAid=0;
    struct Wear {int level=0;float left=0;} vest,helmet;

    static int most(RoyaleSupply s){
        static const int caps[]={180,200,30,6,10,3,1,1,1,1,0};return caps[size_t(s)];
    }
    static constexpr int mostThrown=5;
    bool armed()const{return !held[First].arm.empty()||!held[Second].arm.empty();}
    bool empty()const{
        for(const auto& h:held)if(!h.arm.empty())return false;
        for(int r:rounds)if(r>0)return false;
        return !bandages&&!firstAid&&!vest.level&&!helmet.level;
    }
    int* store(RoyaleSupply s){
        if(s<=RoyaleSupply::Rockets)return &rounds[size_t(s)];
        return s==RoyaleSupply::Bandage?&bandages:s==RoyaleSupply::FirstAid?&firstAid:nullptr;
    }
    int supply(RoyaleSupply s)const{const auto* n=const_cast<RoyalePack*>(this)->store(s);return n?*n:0;}
    // Whether a round of this kind fits anything he carries.
    bool shoots(RoyaleAmmo a,const RoyaleArms& arms)const{
        for(const auto& h:held)if(const auto i=arms.find(h.arm);i!=arms.end()&&i->second.ammo==a)return true;
        return false;
    }
    static RoyaleSupply wearKind(bool helmet,int level){return RoyaleSupply(int(helmet?RoyaleSupply::Helmet:RoyaleSupply::Vest)+std::max(0,level-1));}
    // What he has of it now: {how many more he can take}. A vest counts if it is better than the one he wears.
    int room(const RoyaleThing& t,const RoyaleArms& arms)const{
        if(!t.arm.empty()){
            const auto i=arms.find(t.arm);if(i==arms.end())return 0;
            if(i->second.use==RoyaleArm::Use::Throw&&held[Throw].arm==t.arm)return std::max(0,mostThrown-held[Throw].count);
            return i->second.use==RoyaleArm::Use::Knife||i->second.use==RoyaleArm::Use::Other?0:t.count>0?t.count:1;
        }
        if(t.supply>=RoyaleSupply::Vest){
            if(t.supply==RoyaleSupply::None)return 0;
            const bool head=t.supply>=RoyaleSupply::Helmet;const auto& now=head?helmet:vest;
            const int level=1+(int(t.supply)-int(head?RoyaleSupply::Helmet:RoyaleSupply::Vest));
            return level>now.level||(level==now.level&&t.left>now.left+.02f)?1:0;
        }
        return std::max(0,most(t.supply)-supply(t.supply));
    }
    struct Taken {int took=0;bool rearmed=false;std::vector<RoyaleThing> back;}; // what he puts down for it
    // inHand: the place whose weapon gives way when both gun places are full.
    Taken take(const RoyaleThing& t,const RoyaleArms& arms,std::optional<Place> inHand={}){
        Taken out;const int fits=room(t,arms);if(fits<=0)return out;
        if(t.arm.empty()){
            if(t.supply>=RoyaleSupply::Vest){
                const bool head=t.supply>=RoyaleSupply::Helmet;auto& now=head?helmet:vest;
                if(now.level>0&&now.left>.05f)out.back.push_back({"",wearKind(head,now.level),1,now.left});
                now={1+(int(t.supply)-int(head?RoyaleSupply::Helmet:RoyaleSupply::Vest)),t.left};out.took=1;return out;
            }
            out.took=std::min(fits,t.count);*store(t.supply)+=out.took;return out;
        }
        const auto& arm=arms.at(t.arm);Place to=First;
        if(arm.use==RoyaleArm::Use::Pistol)to=Pistol;
        else if(arm.use==RoyaleArm::Use::Throw){
            to=Throw;if(held[Throw].arm==t.arm){out.took=std::min(fits,t.count);held[Throw].count+=out.took;out.rearmed=true;return out;}
        }else if(held[First].arm.empty())to=First;
        else if(held[Second].arm.empty())to=Second;
        else to=inHand==Second?Second:First;
        if(!held[to].arm.empty())out.back.push_back(put(to));
        held[to]={t.arm,arm.use==RoyaleArm::Use::Throw?std::min(t.count,mostThrown):t.count};
        out.took=std::max(1,held[to].count);out.rearmed=true;return out;
    }
    // Lays one of his weapons down, with the rounds that are in it.
    RoyaleThing put(Place p){RoyaleThing t{held[p].arm,RoyaleSupply::None,held[p].count,1};held[p]={};return t;}
    RoyaleThing put(RoyaleSupply s,int count){
        if(s>=RoyaleSupply::Vest){
            const bool head=s>=RoyaleSupply::Helmet;auto& now=head?helmet:vest;
            RoyaleThing t{"",now.level?wearKind(head,now.level):RoyaleSupply::None,now.level?1:0,now.left};now={};return t;
        }
        auto* have=store(s);const int n=have?std::clamp(count,0,*have):0;if(have)*have-=n;return {"",n?s:RoyaleSupply::None,n,1};
    }
    std::vector<RoyaleThing> spill(){ // all of it, when he is dead
        std::vector<RoyaleThing> out;
        for(int p=0;p<Places;++p)if(!held[size_t(p)].arm.empty())out.push_back(put(Place(p)));
        for(int s=0;s<royaleSupplies;++s)if(auto t=put(RoyaleSupply(s),1000);t.count>0&&t.supply!=RoyaleSupply::None&&t.left>.05f)out.push_back(std::move(t));
        return out;
    }
    // A hit on him: what gets through, and the wear on what stopped the rest. share is the damage as a share of full
    // health, as is what a vest can stop in all.
    static float stops(int level){return level>=2?.45f:level==1?.3f:0;}
    float protect(float share,bool head){
        auto& worn=head?helmet:vest;if(!worn.level||worn.left<=0||share<=0)return share;
        const float stopped=std::min(share*stops(worn.level),worn.left*lasting(worn.level));
        worn.left-=stopped/lasting(worn.level);
        if(worn.left<=.001f)worn={};
        return share-stopped;
    }
    static float lasting(int level){return level>=2?1.1f:.7f;}
};
// Bandages mend a little at a time and only so far; a first aid kit takes longer and mends it all.
struct RoyaleHealing {
    RoyaleSupply with=RoyaleSupply::None;
    float left=0,lasts=0;
    bool going()const{return with!=RoyaleSupply::None;}
    static float seconds(RoyaleSupply s){return s==RoyaleSupply::FirstAid?6.f:3.5f;}
    static float upTo(RoyaleSupply s){return s==RoyaleSupply::FirstAid?1.f:.75f;}
    static float mends(RoyaleSupply s){return s==RoyaleSupply::FirstAid?1.f:.15f;}
    static bool helps(RoyaleSupply s,float health){return (s==RoyaleSupply::Bandage||s==RoyaleSupply::FirstAid)&&health<upTo(s)-.005f;}
    // The share of full health he has afterwards.
    static float after(RoyaleSupply s,float health){return std::max(health,std::min(upTo(s),health+mends(s)));}
};
// What the screen shows of the player at this machine: what he has, and what he could reach from here.
struct RoyaleNear {uint32_t number=0;RoyaleThing thing;float away=0;bool fits=true;};
struct RoyaleMine {
    RoyalePack pack;const RoyaleArms* arms=nullptr;RoyaleHealing mending;
    std::vector<RoyaleNear> near;uint32_t nearest=0; // what the use key would take
    int inHand=-1;                                   // a place, -1 for the knife
    bool open=false;                                 // on his feet and alive: he may look into his pack
};
// A weapon's name as one would say it. The games themselves only have pictures for them.
std::string royaleArmTitle(const std::string& name);
// A request of one player, as it goes through the recorded input (and one day over the network).
struct RoyaleAsk {
    enum class What:uint8_t {Nothing,Take,TakeNear,Put,PutSupply,Mend} what=What::Nothing;
    uint8_t which=0;   // a place, or a supply
    uint16_t count=0;
    uint32_t thing=0;  // what lies about, by its number
};
}
