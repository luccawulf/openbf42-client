// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "royale.hpp"
#include "royale_pack.hpp"
#include "royale_screen.hpp"
#include "conquest.hpp"
#include "soldier_lifecycle.hpp"
#include <functional>
#include <map>
#include <optional>
#include <string>
namespace bf {
class JeepLiveWorld;
class AiHostedRound;
class SoldierPreview;
class SoldierPlayerOwner;
struct JeepLiveInput;
struct CombatAreaSettings;
struct Scene;
struct Terrain;
// Runs a Battle Royale match (royale.hpp) in a world of this machine: it finds the ground, lays the loot, flies
// everybody over it and lets them out, hurts those outside and tells the bots where to go. It is the only part that knows both the rules and the
// game. Player 0 is the one at this machine, the bots follow; to the rules they are all the same.
class RoyaleHost {
    JeepLiveWorld& world_;
    AiHostedRound& bots_;
    const Terrain& terrain_;
    std::vector<simd::float2> land_; // where one can stand
    std::unique_ptr<RoyaleMatch> match_;
    uint32_t random_;
    unsigned tick_=0;
    bool landed_=false;
    float after_=0;
    enum class Pace:uint8_t {Fight,Go,Run,Quiet}; // AiHostedRound's
    struct Mind {
        simd::float2 goal={0,0},spot={0,0}; // where he is going, and where he last stood still
        float since=0,patience=0,eager=1,search=0,stood=0,push=0;
        uint32_t thing=0;float after=0;std::vector<uint32_t> given; // what he is after, for how long, and what he has given up
        bool ordered=false;Pace pace=Pace::Fight;
    };
    std::vector<Mind> minds_;
    // Everything that lies about (royale_host_things.cpp): where, from where a bot gets at it, and the seconds that costs him.
    struct Lying {
        uint32_t number=0;uint64_t id=0;RoyaleThing thing;V3 at;simd::float2 from={0,0};float work=0;
        bool indoors=false,bots=true;size_t by=SIZE_MAX; // who put it there: he won't pick it up again by walking over it
    };
    std::vector<Lying> things_;uint32_t nextThing_=1;
    struct Carried {
        RoyalePack pack;RoyaleHealing mending;
        std::array<bool,RoyalePack::Places> inHands{}; // whether the world's weapon there is the pack's
        std::array<int,4> shown{};                     // the rounds the world's weapons know of
        bool changed=false,built=false,was=false;int select=-1;uint32_t shots=0;float hurt=99;V3 last={0,0,0};
    };
    std::vector<Carried> packs_; // by player
    SoldierPreview* human_=nullptr;std::vector<RoyaleNear> near_;uint32_t nearest_=0;bool asked2_=false;
    using Near=RoyaleNear;
    const RoyaleArms& arms()const;
    SoldierPlayerOwner& ownerOf(size_t player)const;
    int slotOf(size_t player,RoyalePack::Place)const;
    float spacing_=8; // metres between the places looked at
    int side_=0;std::vector<uint8_t> main_; // the same ground as a grid
    std::optional<simd::float2> landNear(simd::float2,float reach)const;
    std::string kitNear_;
    struct Room {V3 at;size_t house=0;std::optional<simd::float2> from;float work=0;}; // indoors; from: the nearest a bot can walk to it
    std::vector<Room> rooms_;size_t roomHouses_=0;
    bool lay(const RoyaleThing&,V3 floor,const Room* =nullptr,size_t by=SIZE_MAX);
    void forget(size_t index);
    bool take(size_t player,uint32_t number);
    void put(size_t player,RoyaleThing);
    void spread(const SoldierPreview&,std::vector<RoyaleThing>,size_t by);
    V3 floorBy(const SoldierPreview&,V3 beside)const;
    bool within(const SoldierPreview&,const Lying&,float across)const;
    bool useful(size_t player,const RoyaleThing&)const;
    bool mend(size_t player,RoyaleSupply);
    void carry(size_t player);
    void things(SoldierPreview& human,const JeepLiveInput&,float seconds);
    float armour(const SoldierPlayerOwner& victim,float amount,bool head);
    std::optional<float> wish(size_t player,const Lying&,bool looting)const;
    void gatherUp(size_t player,V3 spot);
    std::vector<RoyalePlayer> players_;
    struct Watch {simd::float3 eye={0,0,0},at={0,0,0};};
    float uniform();
    void findLand(const CombatAreaSettings&);
    void findRooms(const Scene&);
    void layLoot(size_t sites);
    // From the plane to the ground. Aboard nobody is in the world yet: each has a spawn point of his own, under the
    // plane at the moment he leaves it.
    struct Air {
        enum class State:uint8_t {Aboard,Out,Falling,Canopy,Down} state=State::Aboard;
        simd::float2 goal={0,0}; // where a bot wants to come down
        float leave=0,open=55;   // when he goes, in seconds of the flight, and how high he opens his canopy
        unsigned waited=0;
    };
    std::vector<Air> air_; // by player
    float yaw_=0,pitch_=-16;Watch ride_,rideBefore_;bool asked_=false; // the view from outside the plane
    bool flying()const{return air_[0].state<=Air::State::Out&&match_->view().phase!=RoyalePhase::Over;}
    void boardPlane();
    void lookOut(float turned,float tilted);
    void leavePlane(size_t player);
    void fly(SoldierPreview& human,const JeepLiveInput&);
    void glide(size_t player,SoldierPreview&);
    void hurt(SoldierPreview& human);
    void think(size_t bot);
    void send(size_t bot,simd::float2 place,Pace=Pace::Fight);
    std::optional<simd::float2> about(const RoyalePlayer& prey,float nearest,float furthest);
    std::optional<simd::float2> landIn(const RoyaleCircle&,std::optional<simd::float2> near={});
    void gather(SoldierPreview& human);
    void step(SoldierPreview& human,const JeepLiveInput&,float seconds);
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
    // What the player at this machine has, and what he could reach.
    RoyaleMine mine()const;
    size_t thingsLying()const{return things_.size();}
    const RoyalePack& packOf(size_t player)const{return packs_.at(player).pack;} // for tests and logs
    // What he could take from where he stands; empty if nothing.
    const std::string& kitNear()const{return kitNear_;}
    int myPlace()const{return match_->place(0);}
    // What the screen needs of the player here; kills come from the scores.
    RoyaleMe me(int kills=0)const{
        RoyaleMe m{match_->place(0),players_[0].alive,players_[0].place,kills};
        m.aboard=flying();m.falling=air_[0].state==Air::State::Falling;m.mayJump=m.aboard&&match_->mayJump()&&air_[0].state==Air::State::Aboard;return m;
    }
    // The plane as it is seen between two steps, while it is over the map or near it, and its propellers' turns.
    std::optional<M4> plane(float part)const;
    V3 planeVelocity()const{const auto v=match_->view().flight.velocity();return {v.x,0,v.y};}
    static constexpr float planeHeight=450; // over the ground as it lies on average
    int winner()const; // a player id, -1 if none
    const RoyaleView& view()const{return match_->view();}
    const RoyaleMatch& match()const{return *match_;}
    std::string mindOf(size_t bot)const; // for tests and logs
    size_t landPlaces()const{return land_.size();}
    size_t housePlaces()const{return rooms_.size();}
    size_t houses()const{return roomHouses_;}
    std::vector<V3> roomPlaces()const{std::vector<V3> all;for(const auto& r:rooms_)all.push_back(r.at);return all;}
    size_t botPlaces()const{size_t n=0;for(const auto& r:rooms_)n+=r.from.has_value();return n;}
    static constexpr int firstDropGroup=20000;
};
}
