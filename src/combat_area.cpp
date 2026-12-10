// SPDX-License-Identifier: GPL-3.0-or-later
#include "combat_area.hpp"
#include "game_profile.hpp"
#include "binary.hpp"
#include "console_arguments.hpp"
#include <cmath>
#include <functional>
#include <set>
#include <sstream>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
template<class F> void commands(const std::string& text,const F& f) {
    std::istringstream stream(text);std::string line;bool block=false;
    while(std::getline(stream,line)) {
        std::istringstream tokens(line);std::string name,args;tokens>>name;name=canonical(name);
        if(name=="beginrem"){block=true;continue;}if(name=="endrem"){block=false;continue;}
        if(block||name.empty()||name=="rem")continue;
        std::getline(tokens,args);f(name,args);
    }
}
}
void CombatAreaSettings::applyScript(const std::string& text) {
    commands(text,[&](const std::string& name,const std::string& args){
        std::istringstream input(args);
        if(name=="game.setactivecombatarea") {
            // The console registers both arity bounds as four (0x806d71b,
            // 0x806d725). A rejected statement leaves the prior area intact.
            const auto words=originalConsoleArguments(args);
            if(words.size()!=4)return;
            float bounds[4];
            for(size_t i=0;i<4;++i){
                std::istringstream value(words[i]);value.imbue(std::locale::classic());
                demand(bool(value>>bounds[i])&&std::isfinite(bounds[i]),"Invalid active combat area coordinate");
            }
            minimum={bounds[0],bounds[1]};size={bounds[2],bounds[3]};useActiveArea=true;
        }else if(name=="game.setuseactivecombatarea") {int value;demand(bool(input>>value),"Invalid combat area enable");useActiveArea=value!=0;}
        else if(name=="game.settimeallowedoutsideworld") {unsigned value;demand(bool(input>>value),"Invalid outside-world delay");timeAllowed=uint8_t(value);}
        else if(name=="game.setdamageforbeingoutsideworld") {demand(bool(input>>damagePerSecond)&&std::isfinite(damagePerSecond),"Invalid outside-world damage");}
    });
}
CombatAreaSettings CombatAreaSettings::load(Vfs& v,const std::string& levelPrefix,const std::string& modeScript) {
    CombatAreaSettings settings;std::set<std::string> active;
    // Literal projection of the original Conquest startup include order. It
    // does not evaluate console variables or execute commands from the files.
    std::function<void(std::string)> read=[&](std::string path){
        path=canonical(path);if(path.size()<4||path.substr(path.size()-4)!=".con")path+=".con";
        if(!v.contains(path))return;
        demand(active.insert(path).second,"Recursive combat-area script include");
        commands(v.text(path),[&](const std::string& name,const std::string& args){
            if(name=="run"||name=="include") {
                std::istringstream tokens(args);std::string target;tokens>>target;
                if(target.size()>1&&target.front()=='"'&&target.back()=='"')target=target.substr(1,target.size()-2);
                if(target.empty())return;
                auto p=path.find_last_of('/');read((p==std::string::npos?"":path.substr(0,p+1))+target);
            }else settings.applyScript(name+args);
        });active.erase(path);
    };
    std::string prefix=canonical(levelPrefix);if(!prefix.empty()&&prefix.back()!='/')prefix+='/';
    read(bf::gamePath("game/init.con"));read(prefix+"init.con");read(prefix+modeScript);
    return settings;
}
bool CombatAreaSettings::outside(simd::float3 p,unsigned material,simd::float2 terrain) const {
    demand(std::isfinite(p.x)&&std::isfinite(p.z)&&std::isfinite(terrain.x)&&std::isfinite(terrain.y),"Invalid combat-area position");
    auto lo=useActiveArea?minimum:simd::float2{0,0};
    auto hi=useActiveArea?minimum+size:terrain;
    // Four strict comparisons, followed by the terrain material query. No
    // altitude or team predicate exists in this original server branch.
    return p.x<lo.x||p.z<lo.y||p.x>hi.x||p.z>hi.y||material==deadlyMaterial;
}
CombatAreaUpdate CombatAreaState::update(float dt,const CombatAreaSettings& s,bool alive,
    simd::float3 p,unsigned material,simd::float2 terrain,uint32_t returnVehicleId) {
    demand(std::isfinite(dt)&&dt>=0,"Invalid combat-area timestep");CombatAreaUpdate out;
    if(!alive)return out;
    out.outside=s.outside(p,material,terrain);
    if(!out.outside){elapsed_=0;return out;}
    float next=dt+elapsed_;
    if(next>float(s.timeAllowed)) {
        out.damage=s.damagePerSecond*dt;elapsed_=float(s.timeAllowed);
        out.target=returnVehicleId==UINT32_MAX?CombatAreaDamageTarget::PrimarySoldier:CombatAreaDamageTarget::ControlledObject;
    }else elapsed_=next;
    return out;
}
}
