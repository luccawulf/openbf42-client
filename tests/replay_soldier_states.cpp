// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's soldier states (0.22.7): the recording's `st` (lower and upper animation states, aim,
// held item, state bits) found for a body at t within its own life, and its `anim` table naming the states.
// Hand-written recordings in Skandia's format v5. 0.22.8: the recorded states mapped onto this install's, as
// replay_models.mm maps them (names as the game's own tables and a client recording's have them).
#include "../ios/replay_models.h"
#include "replay_recording.hpp"
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-4){return std::fabs(a-b)<e;}
using namespace bf::replay;

int main(){
    { // the anim table: [index, name, flags], the server's with clip bits and random hub names after
        const std::string text=
            "{\"k\":\"h\",\"v\":5,\"hz\":30}\n"
            "{\"k\":\"anim\",\"t\":0,\"states\":[[2,\"Lb_RunForward\",0],[0,\"Lb_Stand\",0,1],[5,\"Ub_StandAim\",0,0,[\"Ub_StandAimA\",\"Ub_StandAimB\"]]]}\n";
        const auto rec=Recording::parse(text);
        const auto& names=rec.animationStateNames();
        check(names.size()==6,"the table runs to its highest index");
        check(names.size()==6&&names[0]=="Lb_Stand"&&names[2]=="Lb_RunForward"&&names[5]=="Ub_StandAim","each name at its index");
        check(names.size()==6&&names[1].empty()&&names[3].empty(),"an index the table skips has no name");
        const auto refused=Recording::parse("{\"k\":\"h\",\"v\":5}\n{\"k\":\"anim\",\"t\":0,\"skipped\":58059,\"limit\":4096,\"states\":[]}\n");
        check(refused.animationStateNames().empty(),"a refused table names nothing");
    }
    { // the latest state at or before t, within the body's life
        const std::string text=
            "{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"o\",\"t\":1,\"id\":7,\"tmpl\":\"USSoldier\"}\n"
            "{\"k\":\"s\",\"t\":1,\"o\":[[7,0,0,0,0,0,0,1]]}\n"
            "{\"k\":\"st\",\"t\":1,\"o\":[[7,10,20,1.5,-2,3,0]]}\n"
            "{\"k\":\"st\",\"t\":2,\"o\":[[7,10,20,4,-2,3,0]]}\n"
            "{\"k\":\"st\",\"t\":3,\"o\":[[7,11,21,4,-2,1,16]]}\n"
            "{\"k\":\"st\",\"t\":3.05,\"o\":[[7,11,22,8,0,1,16]]}\n"
            "{\"k\":\"d\",\"t\":5,\"id\":7}\n"
            "{\"k\":\"o\",\"t\":6,\"id\":7,\"tmpl\":\"GermanSoldier\"}\n"
            "{\"k\":\"s\",\"t\":6,\"o\":[[7,5,0,5,0,0,0,1]]}\n"
            "{\"k\":\"st\",\"t\":6.5,\"o\":[[7,11,22,0,0,3,0]]}\n";
        const auto rec=Recording::parse(text);
        check(!rec.soldierStateAt(7,.5).valid,"nothing before the body is there");
        check(!rec.soldierStateAt(8,1.5).valid,"nothing for an object without records");
        auto s=rec.soldierStateAt(7,1.2);
        check(s.valid&&s.lower==10&&s.upper==20&&s.item==3&&s.bits==0,"the first record's states, item and bits");
        check(near(s.t,1)&&near(s.born,1),"when it was written and when the body's life began");
        check(near(s.pitch,1.5)&&near(s.twist,-2),"aim held while the next record is more than a period away");
        s=rec.soldierStateAt(7,1.95);
        check(s.valid&&near(s.pitch,1.5+2.5*.5),"aim eased into the next record over the last period");
        s=rec.soldierStateAt(7,2.5);
        check(s.valid&&s.lower==10&&near(s.lowerSince,1)&&near(s.upperSince,1),"a state runs from the record that started it");
        s=rec.soldierStateAt(7,3.02);
        check(s.valid&&s.lower==11&&s.upper==21&&s.item==1&&s.bits==16,"a new state");
        check(near(s.lowerSince,3)&&near(s.upperSince,3),"a new state runs from its own record");
        check(near(s.pitch,4+4*(.02/.05),1e-3),"aim eased between close records");
        s=rec.soldierStateAt(7,4);
        check(s.valid&&s.lower==11&&s.upper==22&&near(s.lowerSince,3)&&near(s.upperSince,3.05),"the lower state still runs, the upper is new");
        check(near(s.pitch,8)&&near(s.twist,0),"the last record's aim held");
        check(!rec.soldierStateAt(7,5.5).valid,"nothing once the body is gone");
        s=rec.soldierStateAt(7,6.2);
        check(!s.valid,"a new body on the same id has no state before its own first record");
        s=rec.soldierStateAt(7,7);
        check(s.valid&&s.lower==11&&near(s.lowerSince,6.5)&&near(s.born,6),"a new body's state runs from its own record, even when the old one had it");
    }
    { // values that are not numbers, short entries and several soldiers in one record
        const std::string text=
            "{\"k\":\"h\",\"v\":5,\"hz\":30}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":3,\"tmpl\":\"USSoldier\"}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":4,\"tmpl\":\"USSoldier\"}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[3,0,0,0,0,0,0,1],[4,0,0,0,0,0,0,1]]}\n"
            "{\"k\":\"st\",\"t\":0,\"o\":[[3,1,2,null,\"x\",3,0],[4,5,6],[9],[\"x\",1,2]]}\n";
        const auto rec=Recording::parse(text);
        auto s=rec.soldierStateAt(3,1);
        check(s.valid&&s.lower==1&&s.upper==2&&near(s.pitch,0)&&near(s.twist,0)&&s.item==3,"an aim that is not a number is level");
        s=rec.soldierStateAt(4,1);
        check(s.valid&&s.lower==5&&s.upper==6&&s.item==-1&&s.bits==0,"a short entry: no item, no bits");
        check(rec.hasSoldierStates(),"the recording has soldier states");
        const auto none=Recording::parse("{\"k\":\"h\",\"v\":5}\n{\"k\":\"o\",\"t\":0,\"id\":3,\"tmpl\":\"USSoldier\"}\n");
        check(!none.hasSoldierStates()&&!none.soldierStateAt(3,1).valid,"a recording without st has none");
    }
    { // 0.22.8: a recording's states onto this install's. The install: a vanilla table's names (a part of it).
        const std::vector<std::string> ours{"StopDummyState","Lb_Stand","Lb_StandRelax","Lb_WalkForward","Lb_WalkBackward",
            "Lb_RunForward","Lb_RunBackward","Lb_RunJump","Lb_Crouch","Lb_Lie","Ub_StandAim","Ub_StandAimThompson",
            "Ub_StandAimMp40","Ub_RunForwardThompson","Ub_RunForwardMp40","Ub_Fire","Ub_FireThompson","Ub_FireMp40",
            "Ub_FireEndMp40","Ub_LieFire","Ub_LieFireMp40","Ub_StandReload","Ub_StandReloadMp40","Ub_CrouchMp40"};
        std::set<std::string> lowered;
        for(const auto& n:ours){std::string l;for(char c:n)l+=char(c>='A'&&c<='Z'?c-'A'+'a':c);lowered.insert(l);}
        const auto exists=[&](const std::string& n){std::string l;for(char c:n)l+=char(c>='A'&&c<='Z'?c-'A'+'a':c);return lowered.count(l)!=0;};
        // A client recording made with an expansion's weapons (its own numbering: Lb_RunForward 5, Ub_RunForwardStengun 195).
        std::vector<std::string> recorded(200);
        recorded[1]="Lb_Stand";recorded[5]="Lb_RunForward";recorded[80]="Ub_StandAimMp40";recorded[87]="Ub_StandAimStengun";
        recorded[188]="Ub_RunForwardMp40";recorded[195]="Ub_RunForwardStengun";recorded[150]="Ub_FireEndStengun";
        recorded[151]="Ub_CrouchForwardBrenLMG";recorded[152]="Lb_RunJumpBackwardSomething";recorded[153]="Ub_StandReloadGewehr43_zf4";
        const auto map=mapStateNames(recorded,ours);
        check(map[5]==5&&map[1]==1&&map[188]==14&&map[80]==12,"names the install has, by name whatever their numbers");
        check(map[195]==-1&&map[87]==-1,"an expansion's weapon states: not here by name");
        check(retargetState(recorded[195],"Mp40",exists)=="Ub_RunForwardMp40","its run, with the item in hand");
        check(retargetState(recorded[87],"Thompson",exists)=="Ub_StandAimThompson","its aim, with the item in hand");
        check(retargetState(recorded[150],"Mp40",exists)=="Ub_FireEndMp40","the longest action that fits (not Ub_Fire)");
        check(retargetState(recorded[153],"Mp40",exists)=="Ub_StandReloadMp40","a reload");
        check(retargetState(recorded[87],"",exists)=="Ub_StandAim","no item: the action's hub");
        check(retargetState(recorded[152],"",exists)=="Lb_RunJump","legs: the longest state the name starts with");
        check(retargetState(recorded[151],"Mp40",exists)=="Ub_CrouchMp40","an action this install lacks: the nearest it has");
        check(retargetState("Ub_","",exists).empty()&&retargetState("Xx_Nothing","Mp40",exists).empty(),"nothing fits");
        // Without a table the numbers are taken as ours only where they name the machine's own kind of state.
        check(stateFitsMachine("Lb_RunForward",true)&&!stateFitsMachine("Lb_RunForward",false),"legs' states for the legs");
        check(stateFitsMachine("ub_firemp40",false)&&!stateFitsMachine("Ub_FireMp40",true),"the torso's for the torso");
        check(!stateFitsMachine("StopDummyState",true)&&!stateFitsMachine("FaceAim1",false),"neither");
        // Firing states the shots need not start again.
        check(firingState("Ub_FireMp40")&&firingState("UB_LIEFIREMP40")&&firingState("Ub_Fire")&&firingState("Ub_FireGrenadeAllies"),"firing");
        check(!firingState("Ub_FireEndMp40")&&!firingState("Ub_LieFireEndMp40")&&!firingState("Ub_StandAimMp40"),"not firing");
    }
    if(failures){std::printf("replay_soldier_states: %d failed\n",failures);return 1;}
    std::printf("replay_soldier_states: all passed\n");
    return 0;
}
