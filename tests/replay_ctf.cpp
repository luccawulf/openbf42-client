// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's Capture the Flag timeline (0.22.7). The fixture is written for this test.
#include "replay_ctf.hpp"
#include <cmath>
#include <cstdio>
#include <optional>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-3){return std::fabs(a-b)<e;}

using namespace bf::replay;

static const char* ctfRound=
R"({"k":"h","v":5,"hz":10}
{"k":"e","t":0,"e":"setLevel","level":"bf1942/levels/bocage/","mode":"ctf.con"}
{"k":"e","t":0,"e":"createPlayer","pid":26,"name":"Runner","team":2}
{"k":"e","t":0,"e":"createPlayer","pid":7,"name":"Guard","team":1}
{"k":"o","t":1,"id":518,"tmpl":"GermanFlag","team":-1}
{"k":"s","t":1,"o":[[518,590,41.5,1078,0,0,0,1]]}
{"k":"o","t":1,"id":519,"tmpl":"AmericanFlag","team":-1}
{"k":"s","t":1,"o":[[519,1214,28.2,566,0,0,0,1]]}
{"k":"o","t":1,"id":600,"tmpl":"AnimatedGermanFlag"}
{"k":"e","t":10,"e":"raw","type":30,"size":14,"raw":"011a"}
{"k":"e","t":10,"e":"score","kind":1,"pid":26,"victim":0,"weapon":0}
{"k":"d","t":10,"id":518}
{"k":"e","t":20,"e":"raw","type":30,"size":14,"raw":"001a"}
{"k":"o","t":20,"id":518,"tmpl":"GermanFlag","team":-1}
{"k":"s","t":20,"o":[[518,700,30,900,0,0,0,1]]}
{"k":"e","t":25,"e":"score","kind":2,"pid":7,"victim":0,"weapon":0}
{"k":"o","t":25,"id":518,"tmpl":"GermanFlag","team":-1}
{"k":"s","t":25,"o":[[518,590,41.5,1078,0,0,0,1]]}
{"k":"e","t":29,"e":"raw","type":30,"size":14,"raw":"zz1a"}
{"k":"e","t":30,"e":"raw","type":30,"size":14,"raw":"011a"}
{"k":"e","t":40,"e":"score","kind":0,"pid":26,"victim":0,"weapon":0}
)";

// A server file: no flag-holder events; the score and the carrier's death tell it. A mod's flag name.
static const char* serverRound=
R"({"k":"h","v":5,"hz":10}
{"k":"e","t":0,"e":"setLevel","level":"bf1942/levels/berlin/","mode":"Ctf"}
{"k":"e","t":0,"e":"createPlayer","pid":3,"name":"Ivan","team":2}
{"k":"e","t":0,"e":"createPlayer","pid":4,"name":"Hans","team":1}
{"k":"o","t":1,"id":40,"tmpl":"RedBannerFlag","team":-1}
{"k":"s","t":1,"o":[[40,100,10,100,0,0,0,1],[41,5,5,5,0,0,0,1]]}
{"k":"o","t":1,"id":42,"tmpl":"GermanFlag","team":-1}
{"k":"s","t":1,"o":[[42,900,10,900,0,0,0,1]]}
{"k":"e","t":5,"e":"score","kind":1,"pid":3,"victim":0,"weapon":0}
{"k":"d","t":5,"id":42}
{"k":"e","t":9,"e":"score","kind":3,"pid":4,"victim":3,"weapon":0}
{"k":"o","t":9.5,"id":77,"tmpl":"GermanFlag","team":-1}
{"k":"s","t":9.5,"o":[[77,500,12,500,0,0,0,1]]}
{"k":"s","t":40,"o":[[77,900,10,900,0,0,0,1]]}
)";

// A copy: the list flagsAt returns is often a temporary.
static std::optional<CtfFlag> flagOf(const std::vector<CtfFlag>& flags,int team){
    for(const auto& f:flags)if(f.team==team)return f;
    return std::nullopt;
}

int main(){
    const auto ctf=CtfTimeline::parse(ctfRound);
    check(ctf.active(),"a CTF round");
    check(!CtfTimeline::parse("{\"k\":\"e\",\"t\":0,\"e\":\"setLevel\",\"level\":\"x/\",\"mode\":\"conquest.con\"}").active(),"conquest is not CTF");
    { // at home
        const auto flags=ctf.flagsAt(5);
        check(flags.size()==2,"two flags, not the ship's animated flag");
        const auto axis=flagOf(flags,1);const auto allies=flagOf(flags,2);
        check(axis&&axis->nation=="ger"&&axis->state==CtfState::Home&&near(axis->x,590)&&axis->carrier==-1,"the German flag at home");
        check(allies&&allies->nation=="us"&&near(allies->z,566),"the American flag at home");
    }
    { // taken by pid 26 (an Allied player takes the Axis flag)
        const auto flags=ctf.flagsAt(15);
        const auto axis=flagOf(flags,1);
        check(axis&&axis->state==CtfState::Carried&&axis->carrier==26,"carried by 26");
        check(ctf.carrierOf(26,15)==1&&ctf.carrierOf(26,5)==0,"26 carries team 1's flag only while carrying");
    }
    { // dropped
        const auto axis=flagOf(ctf.flagsAt(22),1);
        check(axis&&axis->state==CtfState::Dropped&&near(axis->x,700)&&axis->carrier==-1,"dropped where it fell");
    }
    { // returned
        const auto axis=flagOf(ctf.flagsAt(27),1);
        check(axis&&axis->state==CtfState::Home&&near(axis->x,590),"returned home");
    }
    { // captured: home again
        const auto axis=flagOf(ctf.flagsAt(45),1);
        check(axis&&axis->state==CtfState::Home&&axis->carrier==-1&&ctf.carrierOf(26,45)==0,"captured, back home");
    }
    { // the log
        const auto lines=ctf.linesUpTo(50);
        check(lines.size()==5,"took, dropped, returned, took, captured");
        check(lines.size()==5&&lines[0].kind==CtfEvent::Took&&lines[0].pid==26&&lines[0].flagTeam==1,"took the Axis flag");
        check(lines.size()==5&&lines[2].kind==CtfEvent::Returned&&lines[2].pid==7,"returned by 7");
        check(lines.size()==5&&lines[4].kind==CtfEvent::Captured&&lines[4].pid==26,"captured by 26");
    }
    { // the server file
        const auto server=CtfTimeline::parse(serverRound);
        check(server.active(),"Ctf in a server file");
        const auto ger=flagOf(server.flagsAt(6),1);
        check(ger&&ger->state==CtfState::Carried&&ger->carrier==3,"taken by the score alone");
        const auto red=flagOf(server.flagsAt(6),2);
        check(red&&red->tmpl=="RedBannerFlag"&&red->state==CtfState::Home&&near(red->x,100),"an unnamed flag takes the other team");
        const auto dropped=flagOf(server.flagsAt(9.2),1);
        check(dropped&&dropped->state==CtfState::Dropped&&dropped->lastCarrier==3&&dropped->placed&&near(dropped->x,500),"dropped when the carrier dies, placed by the next sample");
        const auto home=flagOf(server.flagsAt(41),1);
        check(home&&home->state==CtfState::Home&&near(home->x,900),"home again after its time-out");
        const auto lines=server.linesUpTo(50);
        check(lines.size()==3&&lines[2].kind==CtfEvent::Returned&&lines[2].pid==-1,"took, dropped, went home");
        check(server.flagsAt(0.5).empty(),"no flags before they are in the round");
    }
    if(failures){std::printf("replay_ctf: %d failed\n",failures);return 1;}
    std::printf("replay_ctf: all passed\n");return 0;
}
