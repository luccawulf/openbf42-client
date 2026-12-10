// SPDX-License-Identifier: GPL-3.0-or-later
#include "respawn_settings.hpp"
#include "game_profile.hpp"
#include <sstream>
namespace bf {
namespace {
bool setting(const std::string& key){
    return key=="game.spawndelay"||key=="game.spawnwaves"||key=="game.spawnwavetime"||
        key=="game.timetonextwave"||key=="game.spawnplayers"||key=="game.spawndelaypenaltyfortk";
}
}
AiStartupCommandResult applyRespawnSetting(RespawnClock& c,const AiStartupCommand& cmd){
    const auto key=canonical(cmd.name);if(!setting(key))return {};
    float value=0;std::string extra;
    if(cmd.args.size()!=1)return {AiStartupCommandStatus::Rejected,"Respawn setting requires one value"};
    std::istringstream input(cmd.args.front());
    if(!(input>>value)||(input>>extra)||!std::isfinite(value))return {AiStartupCommandStatus::Rejected,"Invalid respawn setting"};
    // Direct setters preserve authored values. UI ranges are separate.
    if(key=="game.spawndelay")c.fixedDelay=value;
    else if(key=="game.spawnwaves")c.waves=value!=0;
    else if(key=="game.spawnwavetime")c.windowDuration=c.windowRemaining=value;
    else if(key=="game.timetonextwave")c.waitInterval=value;
    else if(key=="game.spawnplayers")c.spawnPlayers=value!=0;
    else c.teamKillPenalty=value;
    return {AiStartupCommandStatus::Applied,{}};
}
RespawnClock loadRespawnSettings(Vfs& v,const std::string& prefix,const std::string& mode,RespawnClock result){
    AiStartupConsole console([&](const std::string& name)->std::optional<std::string>{
        return v.contains(name)?std::optional<std::string>(v.text(name)):std::nullopt;
    },[&](const AiStartupCommand& cmd){return applyRespawnSetting(result,cmd);});
    console.readProperty=[&](const std::string& name){return v.levelScriptMode.readProperty(name);};
    console.relativePaths=true;console.constant=originalAiStartupConstant;console.projectCommand=setting;
    auto root=std::filesystem::path(prefix);
    for(const auto& path:{std::string(bf::gamePath("game/init.con")),(root/"init.con").generic_string()})
        demand(console.run({path,{}}),("Missing respawn startup script: "+path).c_str());
    const auto modePath=(root/mode).generic_string();
    demand(console.run({modePath,{"host"}}),("Missing respawn mode script: "+modePath).c_str());
    // The original console reports/rejects individual malformed statements
    // and continues. Preserve that behavior; unresolved native branches still
    // stop this projection instead of silently inventing settings.
    for(const auto& d:console.diagnostics)if(!d.originalError)
        throw std::runtime_error(d.source.file+":"+std::to_string(d.source.line)+": "+d.message);
    return result;
}
}
