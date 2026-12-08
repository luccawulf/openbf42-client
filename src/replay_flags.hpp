// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.9): the game's own Conquest flags, the parts free of the engine's types, so
// tests/replay_flags.cpp checks them on any compiler; ios/replay_flags.mm feeds them from the game files.
// Design: docs/superpowers/specs/2026-12-08-replay-table-0229-design.md, section 2.
//
// A control point is its template's pole (the ControlPoint's own geometry) with an AnimatedFlag on it; the team that
// holds it chooses the flag's mesh (ControlPoint::setTeamGeometry), and the flag waves by its AnimatedBundle's state
// machine (FlagBlow in the retail files). Here: where the level places each template, which one a recorded flag is,
// which mesh a team shows, and the wave's clock, as src/animation_state.cpp runs it for an AnimatedBundle.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace bf::replay {

// Where the level places its control points (its mode's ControlPoints.con): `Object.create <template>`, then
// `Object.absolutePosition x/y/z` in BF metres. rem lines and beginRem..endRem blocks are skipped and case is put
// aside, as the game's console does; a template created and never placed is left out.
struct FlagPlacement {std::string name;float x=0,y=0,z=0;};
inline std::vector<FlagPlacement> controlPointPlacements(const std::string& text){
    auto lower=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;};
    std::vector<FlagPlacement> out;
    std::istringstream lines(text);std::string line;bool block=false;
    std::string created;bool open=false;
    while(std::getline(lines,line)){
        std::istringstream words(line);std::string key,argument;
        if(!(words>>key))continue;
        key=lower(key);
        if(key=="beginrem"){block=true;continue;}
        if(key=="endrem"){block=false;continue;}
        if(block||key=="rem")continue;
        if(key=="object.create"){open=bool(words>>created);created=lower(created);continue;}
        if(key!="object.absoluteposition"||!open||!(words>>argument))continue;
        float v[3];const char* p=argument.c_str();bool ok=true;
        for(int k=0;k<3&&ok;++k){
            char* end=nullptr;v[k]=std::strtof(p,&end);
            ok=end!=p&&std::isfinite(v[k]);p=end;
            if(k<2){ok=ok&&*p=='/';++p;}
        }
        if(!ok)continue;
        out.push_back({created,v[0],v[1],v[2]});
        open=false; // one place for each created object
    }
    return out;
}

// The placement a recorded flag stands at: the nearest on the ground (x and z, BF metres) within `reach`, of the
// ones `drawable` accepts (a template the level's files could build); -1 when none is that near.
template<class Drawable>
int placementAt(const std::vector<FlagPlacement>& placements,float x,float z,float reach,Drawable drawable){
    int best=-1;double nearest=double(reach)*reach;
    if(!std::isfinite(x)||!std::isfinite(z))return -1;
    for(size_t i=0;i<placements.size();++i){
        if(!drawable(placements[i]))continue;
        const double dx=double(placements[i].x)-x,dz=double(placements[i].z)-z,d=dx*dx+dz*dz;
        if(d<=nearest){nearest=d;best=int(i);}
    }
    return best;
}
// Control points are far apart (100 m and more on the retail maps); a recorded flag stands on its placement.
constexpr float flagPlacementReach=30;

// The flag mesh a team shows (conquest_flag.cpp selectTeam): the team's own from setTeamGeometry, else none (-1).
// With none the game hides the AnimatedFlag and everything under it, so the pole stands alone: neutral (team 0)
// shows no flag; there is no rising or lowering, only the swap.
inline int clothForTeam(const std::map<int,int>& cloths,int team){
    const auto found=cloths.find(team);
    return found==cloths.end()?-1:found->second;
}

// The flag's animation states, as the game's state table gives them (AnimationStatesMisc.con, its speeds from
// MiscAnimationsTweaking.con), numbered among themselves: each state's third-person clip ("" when the file lacks
// it), the clip's speed (the phase it covers in a second) and looping, the morph factor (how fast it fades in, a
// second's worth), the random start (setUserRandomStartTime), its idles, its return state and its done state
// (-1 / -2 none, doneDefault for _POSE_: the bundle's own state).
struct FlagState {
    std::string name,clip;
    float speed=1;bool loop=true;
    float morph=5;bool randomStart=false;
    std::vector<int> idles;
    int returns=-1,done=-2;
};
constexpr int doneDefault=65535;
struct FlagStates {std::vector<FlagState> states;int start=0;}; // start: the template's setAnimationState
// The retail table, for an install whose own cannot be read: FlagBlow loops FlagBlow.baf at 0.8 (1.25 s a wave)
// from a random start and plays FlagIdle1 or FlagIdle2 once after 4 to 7 s, each fading in over a third of a second.
inline FlagStates defaultFlagStates(){
    FlagStates out;
    FlagState blow;blow.name="FlagBlow";blow.clip="animations/flag/flagblow.baf";blow.speed=.8f;blow.morph=3;blow.randomStart=true;blow.idles={1,2};
    out.states.push_back(blow);
    for(const char* idle:{"FlagIdle1","FlagIdle2"}){
        FlagState s;s.name=idle;s.clip=std::string("animations/flag/")+idle+".baf";
        for(auto& c:s.clip)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
        s.speed=.8f;s.loop=false;s.morph=3;s.done=0;
        out.states.push_back(s);
    }
    return out;
}

// The game's rand() (libc's, as bf::AnimationRandomStream): each flag draws from its own, seeded by the flag, so no
// two flags wave in step.
struct FlagRandom {
    uint32_t seed=1;
    uint32_t next(){seed=seed*1103515245u+12345u;return (seed>>16)&0x7fffu;}
};
inline uint32_t flagSeed(uint32_t id){return id*2654435761u+0x9e3779b9u;}

// A clip to lay on the skeleton: its state, phase (0..1 over the clip; a loop wraps), weight and looping.
struct FlagSample {int state=-1;float phase=0,weight=0;bool loop=true;};

// The wave's clock: bf::AnimationInstance as an AnimatedBundle runs it (ConquestFlagModel::updateVisual: the idle
// check, then the update, every frame the flag is drawn), for the states above. Each state has one clip (the
// bundle samples clip 0). On entering a state: a looping clip with a random start begins at rand()&255 / 255 of
// its length, a clip played once at its start; the idle clock is set to 4 + (rand()&3) seconds, and the clip fades
// in at `morph` a second. When the idle clock has run out the next check picks one of the state's idles at random;
// a clip played once ends in its done state. The skeleton keeps its pose between frames: a clip fading in is laid
// over the last frame's pose with its weight (AnimatedBundleModel::update).
class FlagWave {
public:
    int current=-2,previousState=-1,defaultState=0;
    int active=-1,previousClip=-1; // the state whose clip is sampled, and the one fading out (-1 none)
    float phase=0,previousPhase=0,blend=0,idleTime=1000;
    void reset(int state){
        current=defaultState=state;previousState=-1;idleTime=1000;active=-1;previousClip=-1;phase=0;
    }
    bool setCurrent(int state){
        if(state==current)return false;
        current=state;idleTime=1000;
        if(previousClip<0){previousClip=active;previousPhase=phase;}
        active=-1;return true;
    }
    // The bundle's idle check (AnimationInstance::checkTransitions without input): the return state, or an idle
    // once the idle clock has run out.
    void checkTransitions(const FlagStates& table,FlagRandom& random){
        if(!valid(table,current))return;
        const auto& s=table.states[size_t(current)];
        if(current!=previousState)idleTime=1000;
        int target=s.returns==-1?current:s.returns;
        if(idleTime<0&&target==current&&!s.idles.empty())target=s.idles[random.next()%s.idles.size()];
        if(target>=0&&target!=current)setCurrent(target);
    }
    void update(const FlagStates& table,float dt,FlagRandom& random){
        if(!std::isfinite(dt)||dt<0)dt=0;
        step(table,dt,random,0);
    }
    // One frame the flag is drawn.
    void advance(const FlagStates& table,float dt,FlagRandom& random){checkTransitions(table,random);update(table,dt,random);}
    // What AnimatedBundleModel::update lays on the skeleton this frame, in order: the clip fading out (weight
    // 1 - blend), then the current one (weight blend); nothing while the current state has no clip chosen.
    int samples(const FlagStates& table,FlagSample (&out)[2]) const{
        if(!valid(table,current)||active<0||table.states[size_t(current)].clip.empty())return 0;
        int n=0;
        if(previousClip>=0&&valid(table,previousClip)&&!table.states[size_t(previousClip)].clip.empty())
            out[n++]={previousClip,previousPhase,1-blend,table.states[size_t(previousClip)].loop};
        out[n++]={active,phase,blend,table.states[size_t(active)].loop};
        return n;
    }
private:
    static bool valid(const FlagStates& table,int state){return state>=0&&size_t(state)<table.states.size();}
    void step(const FlagStates& table,float dt,FlagRandom& random,size_t depth){
        if(!valid(table,current)||depth>table.states.size())return;
        const auto& s=table.states[size_t(current)];
        if(current!=previousState||active<0){
            previousState=current;idleTime=4.0f+float(random.next()&3);
            if(s.clip.empty()){active=-1;previousClip=-1;phase=100;} // no clip: on to its done state
            else{
                active=current;previousClip=-1;
                blend=s.morph>1000?1:0;
                if(s.loop){if(s.randomStart)phase=float(random.next()&255)/255.0f;}
                else phase=s.speed>=0?0:1;
            }
        }else{
            phase=std::fma(1.f,dt*s.speed,phase);
            blend=std::fma(dt,s.morph,blend);
            if(blend>=1){blend=1;previousClip=-1;}
            else if(previousClip>=0)previousPhase=std::fma(dt,table.states[size_t(previousClip)].speed,previousPhase);
        }
        idleTime-=dt;
        int target=-1;
        if(s.done>=0){if(phase>1||phase<0)target=s.done;}
        if(target==doneDefault)target=defaultState;
        if(target>=0&&valid(table,target)&&target!=current){
            setCurrent(target);
            if(target!=defaultState)step(table,dt,random,depth+1);
        }
    }
};

}
