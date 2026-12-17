// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "royale.hpp"
#include "conquest.hpp"
#include "soldier_lifecycle.hpp"
#include <functional>
#include <map>
#include <string>
namespace bf {
class JeepLiveWorld;
class AiHostedRound;
class SoldierPreview;
struct CombatAreaSettings;
struct Scene;
struct Terrain;
// Runs a Battle Royale match (royale.hpp) in a world of this machine: it finds the ground, drops everybody, lays the
// loot, hurts those outside and tells the bots where to go. It is the only part that knows both the rules and the
// game. Player 0 is the one at this machine, the bots follow; to the rules they are all the same.
class RoyaleHost {
    JeepLiveWorld& world_;
    AiHostedRound& bots_;
    const Terrain& terrain_;
    std::vector<simd::float2> land_,houses_; // where one can stand, and which of that lies by a house
    std::unique_ptr<RoyaleMatch> match_;
    uint32_t random_;
    unsigned tick_=0;
    bool dropped_=false;
    float after_=0;
    struct Mind {simd::float2 goal={0,0};float since=0,patience=0,eager=1;uint64_t kit=0;bool ordered=false;};
    std::vector<Mind> minds_;
    struct Loot {uint64_t id;simd::float2 place;std::string kind;}; // what bots may take: they can't fly a rocket pack
    float spacing_=8; // metres between the places looked at
    std::vector<Loot> loot_;std::string kitNear_;
    std::vector<RoyalePlayer> players_;
    float uniform();
    void findLand(const Scene&,const CombatAreaSettings&);
    void layLoot(size_t count);
    void drop();
    void hurt(SoldierPreview& human);
    void think(size_t bot);
    void send(size_t bot,simd::float2 place,bool hurry=false);
    std::optional<simd::float2> landIn(const RoyaleCircle&,std::optional<simd::float2> near={});
    void gather(SoldierPreview& human);
    void step(SoldierPreview& human,float seconds);
    struct Watch {simd::float3 eye={0,0,0},at={0,0,0};};
    int watched_=-1;Watch watch_,watchBefore_;bool watching_=false,firing_=false;float dead_=0;
    void next();
    void watch(bool fire);
    static M4 view(const Watch&);
public:
    // Before the world is made: everybody starts light, and every vehicle is there to be taken.
    static void prepare(SoldierSpawnCatalog&);
    static void prepare(ConquestCatalog&);
    RoyaleHost(JeepLiveWorld&,AiHostedRound&,const Terrain&,const Scene&,const CombatAreaSettings&,uint32_t seed);
    ~RoyaleHost();
    // Runs by itself after each step of the world. The dead watch somebody who is still alive, the fire button
    // somebody else.
    std::optional<M4> shownCamera(float part)const; // between two steps, for drawing
    std::string watchedName()const;
    // The kind of kit the player at this machine could take from where he stands; empty if none.
    const std::string& kitNear()const{return kitNear_;}
    int myPlace()const{return match_->place(0);}
    bool outside()const{return players_[0].alive&&match_->hurtAt(players_[0].place)>0;}
    int winner()const; // a player id, -1 if none
    const RoyaleView& view()const{return match_->view();}
    const RoyaleMatch& match()const{return *match_;}
    std::string mindOf(size_t bot)const; // for tests and logs
    size_t landPlaces()const{return land_.size();}
    size_t housePlaces()const{return houses_.size();}
    static constexpr float dropHeight=150;
    static constexpr int firstDropGroup=20000;
};
}
