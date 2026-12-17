// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cstdint>
#include <vector>
namespace bf {
// Battle Royale's rules, and nothing else: no drawing, no sound, no menus, no idea which player is the one at this
// screen. Whoever runs the match steps it thirty times a second and tells it who lives and where they are. The same
// ground, seed and events always give the same match. Everything anyone else needs to know is in RoyaleView.
struct RoyaleCircle {
    simd::float2 centre={0,0};
    float radius=0;
    bool holds(simd::float2 p)const{return simd::distance_squared(p,centre)<=radius*radius;}
};
struct RoyaleStage {
    float wait=0,shrink=0; // seconds until the circle starts to close, and that it takes
    float size=0;          // the next circle, as a share of the ground's own size
    float hurt=0;          // share of a full health bar lost each second outside
};
// First everybody crosses the map in a plane and jumps where he likes, then there is time to look for weapons with no
// circle at all. After that the circles come, one inside the other.
enum class RoyalePhase:uint8_t {Flight,Loot,Wait,Shrink,Closed,Over};
// The plane's way over the map: a straight line at one height and one speed.
struct RoyaleFlight {
    simd::float2 from={0,0},to={0,0};
    float seconds=0,opens=0,closes=0; // the whole way; when one may jump, and when the last must be out
    float height=0;                   // over the sea; whoever runs the match sets it, the rules know no hills
    simd::float2 at(float flown)const{return from+(to-from)*(seconds>0?std::clamp(flown/seconds,0.f,1.f):1.f);}
    simd::float2 velocity()const{return seconds>0?(to-from)/seconds:simd::float2{0,0};}
};
// Small and plain on purpose: the screen draws from this alone, so a match may as well be run by another machine.
struct RoyaleView {
    RoyalePhase phase=RoyalePhase::Flight;
    RoyaleFlight flight;
    float flown=0;            // seconds since the plane set out; it flies on while the rest has begun
    uint16_t aboard=0;        // who has not jumped yet
    uint8_t stage=0,stages=0;
    RoyaleCircle circle,next; // next has no radius until it is announced
    bool announced=false;
    bool last=false;          // this closing leaves nothing
    float remaining=0;        // seconds left in this phase
    float lasts=0;            // and that it takes in all
    float shrink=0;           // seconds the coming closing will take, or this one does
    float hurt=0;
    uint16_t alive=0,players=0;
    int32_t winner=-1;        // a side, once the match is over; 0 when the last ones died together
};
struct RoyalePlayer {
    int side=0; // squad
    bool alive=false;
    simd::float2 place={0,0};
};
struct RoyaleGround {
    std::vector<simd::float2> land; // where one can stand and walk to everywhere else, evenly spread
    float world=2048;
};
class RoyaleMatch {
    std::vector<RoyaleCircle> circles_; // [0] holds everything, then one per stage
    std::vector<RoyaleStage> stages_;
    std::vector<simd::float2> land_;
    std::vector<int> placing_;          // by player: 0 while alive, then the place he finished in
    std::vector<bool> seen_;            // has been alive at all: nobody is out before he has jumped
    RoyaleView view_;
    float lootSeconds_=180;
    uint32_t random_;
    float uniform();
    simd::float2 placeInside(const RoyaleCircle& outer,float radius);
    void enter(RoyalePhase,float seconds);
    void chart();
public:
    static const std::vector<RoyaleStage>& usualStages();
    RoyaleMatch(RoyaleGround,uint32_t seed,size_t players,std::vector<RoyaleStage> =usualStages());
    // players keep their index for the whole match.
    void step(float seconds,const std::vector<RoyalePlayer>& players);
    const RoyaleView& view()const{return view_;}
    // The share of a full health bar this place costs each second; nothing inside, or before the first circle closes.
    float hurtAt(simd::float2 place)const;
    // Where the circle will be when this stage is done: what a bot (and the map, once announced) may aim for.
    const RoyaleCircle& goal()const{return circles_[std::min<size_t>(view_.stage,circles_.size()-1)];}
    float secondsToGoal()const;
    void flyAt(float height){view_.flight.height=height;}
    bool mayJump()const{const auto& v=view_;return v.phase==RoyalePhase::Flight&&v.flown>=v.flight.opens;}
    bool mustJump()const{return view_.flown>=view_.flight.closes;}
    int place(size_t player)const{return placing_.at(player);}
    // 0 (a clear day) to 1 (the storm of the last circle), for the weather.
    float storm()const;
};
}
