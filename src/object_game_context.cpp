// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_game_context.hpp"
#include "binary.hpp"
#include "original_console_float.hpp"
#include <cmath>
#include <sstream>
#include <cstring>

namespace bf {
const std::string& ObjectGameContext::teamSkin(int32_t team)const{
    static const std::string empty;const auto at=teamSkins_.find(team);return at==teamSkins_.end()?empty:at->second;
}
AiStartupCommandResult ObjectGameContext::dispatch(const AiStartupCommand& command){
    auto name=command.name;for(auto& c:name)if(c>='A'&&c<='Z')c+=32;
    if(name=="game.freecamerabasespeed"||name=="game.freecameraslowspeed"||name=="game.freecamerafastspeed"){
        if(command.args.empty())return {AiStartupCommandStatus::Applied,{}};
        if(command.args.size()!=1)return {AiStartupCommandStatus::Rejected,"FreeCamera speed expects one value"};
        std::istringstream input(command.args.front());
        float value;
        if(!readOriginalConsoleFloat(input,value)||!std::isfinite(value))
            return {AiStartupCommandStatus::Rejected,"FreeCamera speed requires a finite number"};
        auto& speeds=*freeCameraSpeeds;
        if(name=="game.freecamerabasespeed")speeds.base=value;
        else if(name=="game.freecameraslowspeed")speeds.slow=value;
        else speeds.fast=value;
        return {AiStartupCommandStatus::Applied,{}};
    }
    if(name=="game.setteamskin"||name=="game.setkit"){
        try{
            const bool kit=name=="game.setkit";
            // Battlefield Vietnam's team skin has a number before the name (team_skin.hpp).
            demand(command.args.size()==(kit?3u:2u)||(!kit&&command.args.size()==3u),"Game team skin/kit setter has an invalid argument count");
            auto integer=[&](size_t i){int32_t value=0;std::istringstream in(command.args[i]);demand(bool(in>>value),"Game team skin/kit needs defined signed integer arguments");return value;};
            const auto team=integer(0);
            if(kit){const uint32_t raw=uint32_t(team)*256u+uint32_t(integer(1));int32_t id;std::memcpy(&id,&raw,4);kitTemplates_.emplace(id,command.args[2]);}
            else if(command.args.size()==2u)teamSkins_.emplace(team,command.args[1]);
            else if(integer(1)==1)teamSkins_.emplace(team,command.args[2]);
            return {AiStartupCommandStatus::Applied,{}};
        }catch(const std::exception& error){return {AiStartupCommandStatus::Rejected,error.what()};}
    }
    if(name!="game.isailevel"&&name!="game.setisailevel")return {};
    // The original registration has a bool argument and an optional getter.
    // This engine-command adapter admits canonical numeric setter values only;
    // getter-result plumbing and other numeric/string spellings stay explicit.
    if(command.args.size()!=1||(command.args[0]!="0"&&command.args[0]!="1"))
        return {AiStartupCommandStatus::Rejected,"Game.isAiLevel admission requires one numeric bool argument (0 or 1); getter/result conversion is not implemented here"};
    setIsAiLevel(command.args[0]=="1");source_=command.source;
    return {AiStartupCommandStatus::Applied,{}};
}
bool ObjectGameContext::admitsAiComponent(const std::function<bool()>& aiMainPresent,
    const std::function<bool()>& hasAuthoredAiName)const{
    if(!getIsAiLevel())return false;
    demand(bool(aiMainPresent),"Missing actual IAIMain instance presence");
    if(!aiMainPresent())return false;
    demand(bool(hasAuthoredAiName),"Missing actual authored AI template-name presence");
    return hasAuthoredAiName();
}
}
