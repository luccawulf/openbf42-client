// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "binary.hpp"
#include "scene.hpp"
#include <map>
#include <sstream>

namespace bf {
struct EagleHud {
    std::array<float,6> matrix;
    std::string prefix;
    std::map<std::string,int> itemCells;
    EagleHud(const Bytes& bytes,const std::string& items,std::string folder):prefix(std::move(folder)){
        Reader input{bytes};
        for(auto& v:matrix)v=input.f32();
        demand(input.p==bytes.size(),"Unexpected CE paper map transform");
        std::istringstream stream(items);std::string name;int cell;
        while(stream>>name){
            demand(bool(stream>>cell)&&cell>=0&&cell<32&&itemCells.emplace(name,cell).second,
                   "Invalid CE selector sprite");
        }
    }
    V2 mapPoint(V3 p)const{
        return {64+matrix[0]*p.x+matrix[1]*p.z+matrix[2],matrix[3]*p.x+matrix[4]*p.z+matrix[5]};
    }
};
}
