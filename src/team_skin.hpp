// SPDX-License-Identifier: GPL-3.0-or-later
// game.setTeamSkin: BF1942 writes "team name"; Battlefield Vietnam writes "team number name", four skins a team
// (Operation Hastings: "game.setTeamSkin 1 1 NVAArmyA1" to "1 4 NVAArmyB2"). Until the soldiers' skins vary, the
// first numbered skin stands for its team.
#pragma once
#include <optional>
#include <sstream>
#include <string>
#include <utility>
namespace bf {
inline std::optional<std::pair<int,std::string>> teamSkinArguments(const std::string& args){
    std::istringstream in(args);int team=0;std::string first,second;
    if(!(in>>team>>first))return std::nullopt;
    if(!(in>>second))return std::make_pair(team,first); // BF1942
    int number=0;std::istringstream index(first);
    if(!(index>>number)||!index.eof())return std::make_pair(team,first);
    if(number!=1)return std::nullopt; // Vietnam: only the first skin names the team's soldier
    return std::make_pair(team,second);
}
}
