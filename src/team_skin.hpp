// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "binary.hpp"
#include <charconv>
#include <sstream>

namespace bf {
struct TeamSkin {
    int team=0,slot=1;
    std::string name;
    bool indexed=false;
    static TeamSkin read(std::istream& in){
        TeamSkin row;
        std::string token;
        demand(bool(in>>row.team>>token),"Invalid game.setTeamSkin");
        if(in>>row.name){
            const auto last=token.data()+token.size();
            const auto parsed=std::from_chars(token.data(),last,row.slot);
            demand(parsed.ec==std::errc{}&&parsed.ptr==last&&row.slot>0,"Invalid game.setTeamSkin slot");
            row.indexed=true;
        }else row.name=token;
        return row;
    }
};
}
