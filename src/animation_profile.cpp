// SPDX-License-Identifier: GPL-3.0-or-later
#include <iostream>
#include "animation_profile.hpp"
#include "animation_script_syntax.hpp"
#include "binary.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
namespace bf {
namespace {
float number(const std::string& s) {
    size_t n=0;float v=std::stof(s,&n);demand(n==s.size()&&std::isfinite(v),"Nonliteral animation number");return v;
}
unsigned inputId(const std::string& s) {
    static const std::map<std::string,unsigned> ids={{"c_PIYaw",0},{"c_PIThrottle",3},{"c_PIMouseLookX",4},{"c_PIFire",8},{"c_PIAction",9},{"c_PIWalk",12},{"c_PILie",28},{"c_PICrouch",29}};
    auto i=ids.find(s);demand(i!=ids.end(),"Unresolved animation input constant");return i->second;
}
int soundId(const std::string& s) {
    static const std::map<std::string,int> ids={{"c_SstStand",1},{"c_SstWalk",2},{"c_SstRun",3},{"c_SstJump",4},{"c_SstToCrouch",6},{"c_SstFromCrouch",7},{"c_SstCrouchMove",8},{"c_SstToCrawl",9},{"c_SstStandUp",10},{"c_SstCrawlMove",11},{"c_SstToSwim",12},{"c_SstSwim",13},{"c_SstSwimStand",14},{"c_SstFromSwim",15}};
    if(s=="c_SstKilled")return 21;
    if(s=="c_SstFallingHigh")return 17;
    if(s=="c_SstClimbLadder")return 23; // Retail registration 0xf49ec.
    if(s=="c_SstOpenParachute")return 16;
    if(s=="c_SstParachuteLand")return 18;
    auto i=ids.find(s);demand(i!=ids.end(),"Unresolved animation sound constant");return i->second;
}
struct Pending {std::string returns,done;std::vector<std::string> transitions,idles;};
}
AnimationProjection loadAnimationProjection(const std::function<std::string(const std::string&)>& read,
    const std::string& root,const std::vector<std::string>& selected) {
    AnimationProjection out;std::set<std::string> wanted(selected.begin(),selected.end()),created,stack;
    demand(!wanted.empty()&&wanted.size()==selected.size(),"Invalid animation projection selection");
    std::map<std::string,Pending> pending;std::string active;bool initialized=false;
    std::function<void(const std::string&,const std::vector<std::string>&)> visit;
    visit=[&](const std::string& path,const std::vector<std::string>& args) {
        demand(stack.size()<32&&stack.insert(path).second,"Recursive animation script");
        if(std::find(out.scripts.begin(),out.scripts.end(),path)==out.scripts.end())out.scripts.push_back(path);
        std::istringstream lines(read(path));std::string line;bool block=false;size_t lineNumber=0;
        while(std::getline(lines,line)) {
            ++lineNumber;
            try {
                std::istringstream tokens(line);std::vector<std::string> w;std::string word;
                while(tokens>>word)w.push_back(word);
                if(w.empty())continue;
                auto key=canonical(w[0]);
                if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}
                // The complete ASM reader retains WrongSyntax diagnostics.
                if(block||key=="rem"||animationScriptSeparator(w)!=AnimationScriptSeparator::None)continue;
                for(auto& token:w)if(token.rfind("v_arg",0)==0) {
                    auto n=token.substr(5);demand(n.size()==1&&n[0]>='1'&&n[0]<='9',"Unsupported animation argument");
                    size_t i=size_t(n[0]-'1');if(i<args.size())token=args[i];
                }
                auto count=[&](size_t n){demand(w.size()==n,"Unsupported animation command arguments");};
                if(animationScriptArgumentCountError(key,w.size()))continue;
                if(key=="run"||key=="include"||key=="softinclude"||key=="softrun") {
                    demand(w.size()>=2,"Missing animation script path");
                    auto child=std::filesystem::path(path).parent_path()/w[1];if(!child.has_extension())child+=".con";
                    const auto childPath=canonical(child.lexically_normal().generic_string());
                    // BFV's softinclude names a mod's optional hook (multiShotWeaponsMod.inc): absent in the retail game.
                    if(key=="softinclude"||key=="softrun")try{(void)read(childPath);}catch(const std::exception&){continue;}
                    visit(childPath,{w.begin()+2,w.end()});continue;
                }
                if(key=="animationstatemachine.init") {
                    count(1);demand(!initialized&&created.empty(),"Animation reset after selected definitions");initialized=true;active.clear();continue;
                }
                if(key=="animationstatemachine.createstate"||key=="animationstatemachine.setactivestate") {
                    count(2);demand(w[1].rfind("v_arg",0)!=0,"Unresolved animation state selection");active=w[1];if(!wanted.count(active))continue;
                    if(key=="animationstatemachine.createstate") {
                        demand(created.insert(active).second,"Duplicate selected animation definition");
                        AnimationState s;s.name=active;out.definitions.states.push_back(s);
                    } else demand(created.count(active),"Selected animation activated before creation");
                    continue;
                }
                if(key=="animationstatemachine.set3panimationspeed"||key=="animationstatemachine.set1panimationspeed"||key=="animationstatemachine.setanimationspeed") {
                    count(key=="animationstatemachine.setanimationspeed"?4:3);if(!wanted.count(w[1]))continue;
                    int id=out.definitions.find(w[1]);demand(id>=0,"Animation speed override before creation");
                    auto& clips=out.definitions.states[id].clips;
                    auto set=[&](size_t i,float speed){if(speed!=4711.0f&&i<clips.size())clips[i].speed=speed;};
                    if(key=="animationstatemachine.setanimationspeed"){set(0,number(w[2]));set(1,number(w[3]));}
                    else set(key=="animationstatemachine.set1panimationspeed"?1:0,number(w[2]));
                    continue;
                }
                bool touches=wanted.count(active);
                // A transition in an omitted state may *refer* to a selected
                // state without mutating it. Named mutators still need guards.
                if(key.find("copystate")!=std::string::npos||key.find("animationspeed")!=std::string::npos)
                    for(size_t i=1;i<w.size();++i)touches|=wanted.count(w[i])!=0;
                if(!touches) {
                    // Only commands in the known animation namespace may be
                    // omitted. Control flow/variables could alter the projection.
                    demand(key.rfind("animationstatemachine.",0)==0,"Unsupported animation script control flow");continue;
                }
                int id=out.definitions.find(active);demand(id>=0,"Unresolved selected animation mutation");
                for(size_t i=1;i<w.size();++i)demand(w[i].rfind("v_arg",0)!=0,"Missing selected animation argument");
                auto& s=out.definitions.states[id];auto& p=pending[active];
                if(key=="animationstatemachine.addanimation") {
                    count(4);demand(s.clips.size()<2,"Too many animation clips");
                    demand(!s.clips.empty()||w[1].find("1p")==std::string::npos,"Unresolved first-person-only clip slot");
                    const auto mode=canonical(w[3]);float loop=mode=="c_asmlooping"||mode=="c_asmplaylooping"?1:mode=="c_asmplayonce"?0:number(w[3]); // BFV also writes c_AsmPlayonce
                    demand(loop==0||loop==1,"Invalid loop flag");s.clips.push_back({w[1],number(w[2]),loop!=0});
                } else if(key=="animationstatemachine.setsoundtrigger") {count(2);s.sound=soundId(w[1]);}
                else if(key=="animationstatemachine.setflag") {
                    count(2);static const std::map<std::string,uint32_t> flags={{"c_AsmIsCrouching",0x20},{"c_AsmIsLying",0x40},{"c_AsmHideWeapon",2},{"c_AsmIsSwimming",8},{"c_AsmIsClimbing",0x10},{"c_AsmLockFreeLook",4},
                        {"c_AsmToCrouching",0},{"c_AsmToLying",0}}; // BFV's transition flags: known, not acted on (animation_script.cpp)
                    demand(flags.count(w[1]),"Unresolved animation state flag");s.flags|=flags.at(w[1]);
                }
                else if(key=="animationstatemachine.setotherstate") {count(3);demand(w[1]=="c_AsmFaceState","Unsupported other animation state");s.faceState=w[2];}
                else if(key=="animationstatemachine.setspeed") {count(4);s.movement={number(w[1]),number(w[2]),number(w[3])};}
                else if(key=="animationstatemachine.setmorphfactor") {count(2);s.morph=number(w[1]);}
                else if(key=="animationstatemachine.addtransitionone") {
                    count(5);s.transitions.push_back({{{inputId(w[1]),number(w[2]),number(w[3])}},-2});p.transitions.push_back(w[4]);
                } else if(key=="animationstatemachine.addtolatesttransition") {
                    count(4);demand(!s.transitions.empty()&&s.transitions.back().conditions.size()==1,"Invalid second animation condition");
                    s.transitions.back().conditions.push_back({inputId(w[1]),number(w[2]),number(w[3])});
                } else if(key=="animationstatemachine.addtransitionwhendone") {count(2);p.done=w[1];}
                else if(key=="animationstatemachine.returntostate") {count(2);p.returns=w[1];}
                else if(key=="animationstatemachine.addidle") {count(2);p.idles.push_back(w[1]);}
                else if(key=="animationstatemachine.addtransitionitem") {count(1);s.itemTransition=true;}
                else if(key=="animationstatemachine.resetskeleton") {count(1);s.resetSkeleton=true;}
                else if(key.rfind("animationstatemachine.setcamerashake",0)==0)++out.visualCommands;
                else throw std::runtime_error("Unsupported selected animation command: "+w[0]);
            } catch(const std::exception& e) {throw std::runtime_error(path+":"+std::to_string(lineNumber)+": "+e.what());}
        }
        demand(!block,"Unclosed animation comment");stack.erase(path);
    };
    visit(canonical(root),{});
    if(created!=wanted){std::string missing;for(const auto& n:wanted)if(!created.count(n))missing+=(missing.empty()?"":", ")+n;
#ifdef OPENBF42_BFV
        // Battlefield Vietnam lacks a few of BF1942's states (Ub_Stand); the projection goes on without them.
        std::clog<<"Animations: Battlefield Vietnam has no state "<<missing<<'\n';
#else
        throw std::runtime_error("Missing selected animation states: "+missing);
#endif
    }
    auto resolve=[&](const std::string& name){if(name=="_POSE_")return 65535;int id=out.definitions.find(name);demand(id>=0,"Animation transition leaves supported projection");return id;};
    for(auto& s:out.definitions.states) {
        const auto& p=pending[s.name];if(!p.returns.empty())s.returnState=resolve(p.returns);if(!p.done.empty())s.doneState=resolve(p.done);
        for(size_t i=0;i<p.transitions.size();++i)s.transitions[i].target=resolve(p.transitions[i]);
        for(const auto& name:p.idles)s.idleStates.push_back(resolve(name));
    }
    out.definitions.validate();return out;
}
static AnimationProjection loadSoldierAnimations(Vfs& v,bool prone,bool swim=false,bool climb=false,bool health=false) {
    std::istringstream common(v.text("objects/soldiers/common/commonsoldierdata.inc"));std::string line;std::map<int,std::string> defaults;
    while(std::getline(common,line)) {
        std::istringstream tokens(line);std::string key,name;int index;tokens>>key;
        if(canonical(key)=="objecttemplate.setanimationstate") {
            demand(bool(tokens>>index>>name),"Unresolved soldier default animation");defaults[index]=name;
        }
    }
    demand(defaults[0]=="Lb_Stand"&&defaults[1]=="Ub_StandAim","Unsupported soldier animation defaults");
    std::vector<std::string> selected={"Lb_Stand","Lb_StandRelax","Lb_WalkForward","Lb_WalkBackward","Lb_RunForward","Lb_RunBackward",
        "Lb_TurnLeft","Lb_TurnRight","Lb_StrafeLeft","Lb_StrafeRight","Lb_StandJump","Lb_RunJump","Lb_RunJumpBackward","Ub_StandAim",
        "Lb_StandToCrouch","Lb_CrouchToStand","Lb_Crouch","Lb_CrouchForward","Lb_CrouchBackward",
        "Lb_CrouchStrafeLeft","Lb_CrouchStrafeRight","Lb_CrouchTurnLeft","Lb_CrouchTurnRight"};
    if(prone)for(auto name:{"Lb_StandToLie","Lb_CrouchToLie","Lb_LieToCrouch","Lb_LieToStand","Lb_RunStandToLie",
        "Lb_Lie","Lb_LieForward","Lb_LieBackward","Lb_LieTurnLeft","Lb_LieTurnRight","Lb_LieStrafeLeft","Lb_LieStrafeRight"})selected.push_back(name);
    if(swim)for(auto name:{"Lb_StartSwim","Lb_Floating","Lb_SwimForward","Lb_SwimBackward","Lb_EndSwim",
        "Ub_StartSwim","Ub_Floating","Ub_SwimForward","Ub_SwimBackward","Ub_EndSwim","Ub_Stand"})selected.push_back(name);
    if(climb) {
        for(auto prefix:{"Lb_","Ub_"})for(auto suffix:{"ClimbLadderIdle1","ClimbLadderIdle2","ClimbLadder1","ClimbLadder1B",
            "ClimbLadder2","ClimbLadder2B","ClimbLadderEnd1","ClimbLadderEnd2","ClimbLadderExit"})selected.push_back(std::string(prefix)+suffix);
        selected.push_back("Ub_ClimbLadderStart1");selected.push_back("StopClimbing");
    }
    if(health) {
        for(auto prefix:{"Lb_","Ub_"})for(auto suffix:{"DieChestStand","DieBackStand","DieChestCrouch","DieBackCrouch","DieLie","DieInVehicle","DieHead","DieSlow","DieSwim","DieByVehicle","DieHitGround","ParachuteDie",
            "ExplosionForward","ExplosionBackward","ExplosionLandFront","ExplosionLandBack","ExplosionLandFrontSurvive","ExplosionLandBackSurvive","ExplosionLandFrontSurviveStandUp","ExplosionLandBackSurviveStandUp","ExplosionBounceFront","ExplosionBounceBack"})selected.push_back(std::string(prefix)+suffix);
        for(auto suffix:{"HitLie","HitBackCrouch","HitChestCrouch","HitBackStand","HitChestStand"})selected.push_back(std::string("Ub_")+suffix);
        for(auto prefix:{"Lb_","Ub_"})for(auto suffix:{"ParachuteFall","ParachuteOpen","ParachuteHitGround","ParachuteDeadHitGround"})
            selected.push_back(std::string(prefix)+suffix);
        selected.push_back("Lb_ParachuteIdle");selected.push_back("OpenParachute");selected.push_back("IdleParachute");
    }
    std::vector<std::string> absent;
    auto result=loadAnimationProjection([&](const auto& path){
        // OldConsole::include reports a missing file to its caller and the
        // next line executes. Nested hook filenames are supplied by the mod.
        if(path!="animations/animationstates.con"&&!v.contains(path)) {
            if(std::find(absent.begin(),absent.end(),path)==absent.end())absent.push_back(path);
            return std::string{};
        }
        return v.text(path);
    },"animations/animationstates.con",selected);
    result.absentModHooks=std::move(absent);return result;
}
AnimationProjection loadUprightAnimations(Vfs& v){return loadSoldierAnimations(v,false);}
AnimationProjection loadLandAnimations(Vfs& v){return loadSoldierAnimations(v,true);}
AnimationProjection loadSwimmingAnimations(Vfs& v){return loadSoldierAnimations(v,true,true);}
AnimationProjection loadGameplayAnimations(Vfs& v){return loadSoldierAnimations(v,true,true,true,true);}
AnimationProjection loadMovementAnimations(Vfs& v){return loadSoldierAnimations(v,true,true,true);}
}
