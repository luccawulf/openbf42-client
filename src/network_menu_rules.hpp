// SPDX-License-Identifier: GPL-3.0-or-later
// Small decisions in the menu startup that a server join replays. Plain C++ so
// they can be tested on any machine.
#pragma once
#include <cstdint>
#include <set>
#include <string>

namespace bf::net {
// The original's hardware tier for new player profiles: 1 low, 2 medium, 3 high.
// A clock that cannot be read counts as 0 MHz.
inline unsigned profileQuality(uint32_t clockMHz,uint32_t memoryMB,uint32_t processors){
    const uint32_t speed=processors>1?clockMHz+(clockMHz>>2):clockMHz;
    if(memoryMB<250||speed<=1000)return 1;
    return speed>=2000?3:2;
}
inline bool originalLevelMetadataCommand(const std::string& key){
    // LevelManager's contiguous setters at 0x4c1ff4..0x4c26bc write only
    // the current level's boolean or string. Menus consume those later.
    static const std::set<std::string> names{
        "game.setlocalized","game.setalliedcampaign","game.setalliedhints","game.setalliedobjectives","game.setalliedskirmish",
        "game.setaxiscampaign","game.setaxishints","game.setaxisobjectives","game.setaxisskirmish",
        "game.setallieddebriefingmajorvictory","game.setallieddebriefingminorvictory","game.setallieddebriefingmajordefeat",
        "game.setallieddebriefingminordefeat","game.setaxisdebriefingmajorvictory","game.setaxisdebriefingminorvictory",
        "game.setaxisdebriefingmajordefeat","game.setaxisdebriefingminordefeat","game.setmultiplayerbriefingobjectives",
        "game.setloadpicture","game.setserverinfoicon","game.setmapid","game.setbackgroundmusic","game.setmultiplayerbriefingmaptype",
        "game.setobjectivebriefing","game.setobjectivealliedvictory","game.setobjectiveallieddefeat",
        "game.setobjectiveaxisvictory","game.setobjectiveaxisdefeat"
    };
    return names.count(key)!=0;
}
// While levels are listed, their descriptions are read elsewhere. A first word
// without a dot is no engine command: some maps wrap briefing text onto new lines,
// which the original console reports and skips.
inline bool levelMenuCommandNeedsDispatch(const std::string& lowerName){
    // BF1942.exe registers setObjectTemplate once, on ObjectTemplate and not on Game.
    return lowerName.find('.')!=std::string::npos&&lowerName!="game.setobjecttemplate"&&!originalLevelMetadataCommand(lowerName);
}
}
