// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "terrain.hpp"
#include <algorithm>
#include <sstream>
#include <optional>
#include <charconv>
#include <cctype>

namespace bf {
struct ProvingGround {
    struct Entry {std::string section,name;simd::float3 position;};
    std::vector<Entry> entries;
    size_t selected=0;
    bool searching=false;
    std::string query;
    static std::string folded(std::string text){
        for(auto& c:text)c=char(std::tolower(static_cast<unsigned char>(c)));
        return text;
    }
    std::optional<size_t> match()const{
        if(query.empty())return {};
        const auto needle=folded(query);
        size_t number=0;
        auto end=query.data()+query.size();
        auto parsed=std::from_chars(query.data(),end,number);
        if(parsed.ec==std::errc{}&&parsed.ptr==end&&number&&number<=entries.size())return number-1;
        std::optional<size_t> partial;
        for(size_t i=0;i<entries.size();++i){
            auto name=folded(entries[i].name);
            if(name==needle)return i;
            if(!partial&&name.find(needle)!=std::string::npos)partial=i;
        }
        return partial;
    }
    static ProvingGround read(const std::string& text,const Terrain& t){
        ProvingGround result;
        std::istringstream rows(text);
        for(std::string line;std::getline(rows,line);){
            if(line.empty())continue;
            std::istringstream row(line);
            Entry item;float x,y,z;std::string extra;
            if(!(row>>item.section>>item.name>>x>>y>>z)||row>>extra||result.entries.size()>=8192||
               item.name.size()>96||item.section.size()>24||!(x>=0&&x<t.worldSize&&z>=0&&z<t.worldSize&&y>=0&&y<10000))
                throw std::runtime_error("Invalid local proving ground directory");
            item.position={x,y,z};
            result.entries.push_back(std::move(item));
        }
        if(result.entries.empty())throw std::runtime_error("Empty local proving ground directory");
        return result;
    }
    size_t nearest(simd::float3 at)const{
        size_t best=selected;
        float distance=simd_distance_squared(at,entries[best].position);
        for(size_t i=0;i<entries.size();++i){
            const auto d=simd_distance_squared(at,entries[i].position);
            if(d<distance){best=i;distance=d;}
        }
        return best;
    }
    const Entry& step(bool forward,bool section){
        const size_t n=entries.size(),start=selected;
        do { selected=(selected+(forward?1:n-1))%n; }
        while(section&&selected!=start&&entries[start].section==entries[selected].section);
        if(section&&selected==start)return entries[selected];
        if(section&&!forward)while(selected&&entries[selected-1].section==entries[selected].section)--selected;
        return entries[selected];
    }
};
}
