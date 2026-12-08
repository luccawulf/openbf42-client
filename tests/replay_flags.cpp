// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's flags (0.22.9), the parts free of the engine: where the level places its control points, which
// placement a recorded flag stands at, which mesh a team shows, and the wave's clock (FlagBlow with its idles) as the
// game's AnimatedBundle runs it. Hand-written values.
#include "replay_flags.hpp"
#include <cmath>
#include <cstdio>
#include <set>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-4){return std::fabs(a-b)<e;}
using namespace bf::replay;

int main(){
    { // the mode's ControlPoints.con
        const std::string text=
            "\r\nrem*****************************************\r\n"
            "rem ****          AXIS BASE           *****\r\n"
            "Object.create AxisBase\r\n"
            "Object.absolutePosition 824.687/56.3022/1076.51\r\n"
            "beginRem\r\nObject.create Hidden\r\nObject.absolutePosition 1/2/3\r\nendRem\r\n"
            "rem Object.create Commented\r\n"
            "OBJECT.CREATE CammoBunker\r\n"
            "object.absoluteposition 983.121/54.9258/764.564\r\n"
            "Object.create NeverPlaced\r\n"
            "Object.create city\n"
            "Object.absolutePosition 860.903/59.871/579.522\n"
            "Object.absolutePosition 1/1/1\n"               // a second place for the same object is not a new one
            "Object.create broken\nObject.absolutePosition 1/2\n";
        const auto p=controlPointPlacements(text);
        check(p.size()==3,"three placed control points");
        if(p.size()==3){
            check(p[0].name=="axisbase"&&near(p[0].x,824.687)&&near(p[0].y,56.3022)&&near(p[0].z,1076.51),"the first, in lower case, at its place");
            check(p[1].name=="cammobunker"&&near(p[1].z,764.564),"case aside");
            check(p[2].name=="city"&&near(p[2].x,860.903),"a created object without a place is skipped, the next one kept");
        }
        check(controlPointPlacements("").empty(),"an empty file places nothing");
    }
    { // which placement a recorded flag stands at
        const std::vector<FlagPlacement> p={{"axisbase",824.687f,56.3f,1076.51f},{"city",860.9f,59.9f,579.5f},{"windmill",748.8f,82.5f,878.1f}};
        auto all=[](const FlagPlacement&){return true;};
        check(placementAt(p,824.7f,1076.5f,flagPlacementReach,all)==0,"on its placement");
        check(placementAt(p,870,590,flagPlacementReach,all)==1,"a few metres off still the nearest");
        check(placementAt(p,500,500,flagPlacementReach,all)==-1,"too far from any: none");
        check(placementAt(p,824.7f,1076.5f,flagPlacementReach,[](const FlagPlacement& f){return f.name!="axisbase";})==-1,
              "a template the level cannot draw is never chosen");
        check(placementAt(p,NAN,0,flagPlacementReach,all)==-1,"no place: none");
        const std::vector<FlagPlacement> two={{"a",0,0,0},{"b",10,0,0}};
        check(placementAt(two,6,0,flagPlacementReach,all)==1,"the nearer of two");
    }
    { // team to mesh
        const std::map<int,int> cloths={{1,4},{2,7}};
        check(clothForTeam(cloths,1)==4&&clothForTeam(cloths,2)==7,"each team its own mesh");
        check(clothForTeam(cloths,0)==-1,"neutral: the pole only");
        check(clothForTeam(cloths,3)==-1,"a team the template names no mesh for: the pole only");
        check(clothForTeam({},1)==-1,"a template without team geometry: the pole only");
    }
    { // the retail table
        const auto t=defaultFlagStates();
        check(t.states.size()==3&&t.start==0,"FlagBlow and two idles");
        check(t.states[0].loop&&near(t.states[0].speed,.8)&&near(1/t.states[0].speed,1.25)&&t.states[0].randomStart,"FlagBlow loops 1.25 s a wave from a random start");
        check(t.states[0].idles==std::vector<int>({1,2})&&near(t.states[0].morph,3),"its idles, fading in at 3 a second");
        check(!t.states[1].loop&&t.states[1].done==0&&!t.states[2].loop&&t.states[2].done==0,"each idle plays once and goes back");
        check(t.states[1].clip=="animations/flag/flagidle1.baf","the clips' paths in lower case");
    }
    { // the first frame: FlagBlow from a random start, fading in from the skeleton's own pose
        const auto t=defaultFlagStates();
        FlagWave w;w.reset(t.start);FlagRandom r{flagSeed(7)};
        FlagSample s[2];
        check(w.samples(t,s)==0,"nothing to lay before the first update");
        const float dt=1.f/60;
        w.advance(t,dt,r);
        check(w.current==0&&w.active==0,"FlagBlow is chosen");
        check(w.phase>=0&&w.phase<=1,"a start within the clip");
        check(w.idleTime>=4-dt-1e-4&&w.idleTime<=7-dt+1e-4,"an idle in 4 to 7 s");
        check(near(w.blend,0),"it fades in from nothing");
        check(w.samples(t,s)==1&&s[0].state==0&&near(s[0].weight,0)&&s[0].loop,"one clip, weightless at first");
        const float start=w.phase;
        for(int i=0;i<20;++i)w.advance(t,dt,r);
        check(near(w.blend,1),"fully in after a third of a second");
        check(near(w.phase,start+20*dt*.8f,1e-3),"0.8 of a wave a second");
        // Two flags never start in step.
        FlagWave a,b;a.reset(0);b.reset(0);FlagRandom ra{flagSeed(1)},rb{flagSeed(2)};
        a.advance(t,dt,ra);b.advance(t,dt,rb);
        check(!near(a.phase,b.phase,1e-3)||!near(a.idleTime,b.idleTime,1e-3),"two flags, two starts");
    }
    { // a long stretch: waves of 4 to 7 s, each followed by one idle played once, back to a fresh FlagBlow
        const auto t=defaultFlagStates();
        FlagWave w;w.reset(t.start);FlagRandom r{flagSeed(42)};
        const float dt=1.f/90;
        int last=-1;double since=0,now=0;std::set<int> idlesSeen;bool blowOk=true,idleOk=true;int switches=0,blows=0;
        for(int i=0;i<90*240;++i){
            w.advance(t,dt,r);now+=dt;
            if(w.current!=last){
                if(last==0&&blows>0)blowOk=blowOk&&now-since>=4-2*dt&&now-since<=7+3*dt;
                if(last==1||last==2)idleOk=idleOk&&near(now-since,1.25,4*dt);
                if(w.current==0)++blows;
                if(w.current==1||w.current==2)idlesSeen.insert(w.current);
                if(last>=0)++switches;
                last=w.current;since=now;
            }
            check(w.phase>=0&&(w.current==0||w.phase<=1+dt),"an idle's phase stays on its clip (a wave's runs on, wrapped when laid)");
            if(failures)break;
        }
        check(switches>40,"it keeps going");
        check(blowOk,"each wave lasts its 4 to 7 s");
        check(idleOk,"each idle plays once, 1.25 s");
        check(idlesSeen.size()==2,"both idles show");
    }
    { // idles whose clips the install lacks: straight back to FlagBlow in the same frame, a fresh start the next
        auto t=defaultFlagStates();t.states[1].clip.clear();t.states[2].clip.clear();
        FlagWave w;w.reset(0);FlagRandom r{flagSeed(3)};
        bool stays=true;int bare=0;const int frames=60*30;
        for(int i=0;i<frames;++i){
            w.advance(t,1.f/60,r);
            stays=stays&&w.current==0;
            FlagSample s[2];
            if(w.samples(t,s)==0)++bare;
        }
        check(stays,"it never rests in an idle it cannot show");
        check(bare>2&&bare<frames/20,"a frame with nothing laid at each pass (the pose holds), then the wave again");
    }
    { // a paused frame (no time) moves nothing
        const auto t=defaultFlagStates();
        FlagWave w;w.reset(0);FlagRandom r{flagSeed(5)};
        w.advance(t,1.f/60,r);const float phase=w.phase;
        w.advance(t,0,r);
        check(near(w.phase,phase),"no time, no wave");
        w.advance(t,NAN,r);
        check(near(w.phase,phase),"a bad clock moves nothing");
    }
    if(failures){std::printf("%d failures\n",failures);return 1;}
    std::printf("replay_flags: all passed\n");
    return 0;
}
