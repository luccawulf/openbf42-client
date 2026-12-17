// SPDX-License-Identifier: GPL-3.0-or-later
// The console's test switches (0.18.0): the client's own effects turned off and on while playing, so a
// device's log can tell what each costs (`openbf42.cloudHoles 0` and so on); and the names of the keys a
// console line can be bound to. docs/superpowers/specs/2026-12-06-ios-0180-batch.md
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bf {
struct ClientSwitches {
    bool cloudHoles=true,wetLook=true,sunRays=true,lensFlare=true,cloudShadows=true,rain=true,volumetricClouds=true,shadows=true,
         reflections=true, // the ray-traced water reflections, where they are built (0.19.0)
         swell=true,rainRings=true,mist=true,roofs=true,enhancedWater=true,plainSeaBed=true; // 0.24.1: the storm sea's parts
    struct Switch {const char* name;bool* value;};
    std::vector<Switch> all(){
        return {{"cloudHoles",&cloudHoles},{"wetLook",&wetLook},{"sunRays",&sunRays},{"lensFlare",&lensFlare},
                {"cloudShadows",&cloudShadows},{"rain",&rain},{"volumetricClouds",&volumetricClouds},{"shadows",&shadows},{"reflections",&reflections},
                {"swell",&swell},{"rainRings",&rainRings},{"mist",&mist},{"roofs",&roofs},{"enhancedWater",&enhancedWater},{"plainSeaBed",&plainSeaBed}};
    }
    // The ones turned off, for the log: "cloudHoles,rain", or empty.
    std::string offList(){
        std::string out;for(const auto& s:all())if(!*s.value){if(!out.empty())out+=",";out+=s.name;}
        return out;
    }
    // By its console name, any case: openbf42.<name>.
    bool* find(const std::string& command){
        std::string lower=command;for(auto& c:lower)c=char(std::tolower(static_cast<unsigned char>(c)));
        for(const auto& s:all()){
            std::string name=std::string("openbf42.")+s.name;for(auto& c:name)c=char(std::tolower(static_cast<unsigned char>(c)));
            if(name==lower)return s.value;
        }
        return nullptr;
    }
};
// The one set of switches the app has.
inline ClientSwitches& clientSwitches(){static ClientSwitches s;return s;}

// Keys by name (letters, digits, F1 to F12, the number pad's KP0 to KP9) and the Mac key codes the game
// reads (keyDown's keyCode).
struct ConsoleKey {const char* name;uint16_t code;};
inline const std::vector<ConsoleKey>& consoleKeys(){
    static const std::vector<ConsoleKey> keys={
        {"A",0},{"S",1},{"D",2},{"F",3},{"H",4},{"G",5},{"Z",6},{"X",7},{"C",8},{"V",9},{"B",11},{"Q",12},{"W",13},{"E",14},
        {"R",15},{"Y",16},{"T",17},{"1",18},{"2",19},{"3",20},{"4",21},{"6",22},{"5",23},{"9",25},{"7",26},{"8",28},{"0",29},
        {"O",31},{"U",32},{"I",34},{"P",35},{"L",37},{"J",38},{"K",40},{"N",45},{"M",46},
        {"F1",122},{"F2",120},{"F3",99},{"F4",118},{"F5",96},{"F6",97},{"F7",98},{"F8",100},{"F9",101},{"F10",109},{"F11",103},{"F12",111},
        {"KP0",82},{"KP1",83},{"KP2",84},{"KP3",85},{"KP4",86},{"KP5",87},{"KP6",88},{"KP7",89},{"KP8",91},{"KP9",92}};
    return keys;
}
inline std::optional<uint16_t> consoleKeyCode(const std::string& name){
    std::string upper=name;for(auto& c:upper)c=char(std::toupper(static_cast<unsigned char>(c)));
    for(const auto& k:consoleKeys())if(upper==k.name)return k.code;
    return std::nullopt;
}
// The keys a line can be bound to: F9 to F12 and the number pad, which the game leaves free (its own
// keys, such as P for pause, stay its own).
inline bool bindableKey(const std::string& name){
    std::string upper=name;for(auto& c:upper)c=char(std::toupper(static_cast<unsigned char>(c)));
    if(!consoleKeyCode(upper))return false;
    return upper=="F9"||upper=="F10"||upper=="F11"||upper=="F12"||upper.rfind("KP",0)==0;
}
inline std::string consoleKeyName(unsigned code){
    for(const auto& k:consoleKeys())if(k.code==code)return k.name;
    return {};
}
}
