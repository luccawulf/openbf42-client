// SPDX-License-Identifier: GPL-3.0-or-later
// Which game an app is built for: OpenBF42 (Battlefield 1942) or the Battlefield Vietnam app, built
// from the same code with OPENBF42_BFV. Each names its own folders. docs: BFV-IOS-PORT-PLAN.md, phase 0.
#pragma once
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <string>
#include <system_error>
#include <vector>

namespace bf {
enum class Game {Bf1942,Vietnam};
struct GameProfile {
    Game game;
    const char* title;        // shown to the player
    const char* program;      // beside Mods in an install
    const char* modFolder;    // Mods/<modFolder> on the device
    const char* gameArchives; // Archives/<gameArchives> holds the levels folder
    const char* levels;       // its spelling in the retail install
    const char* firstLevel;   // a level every install has
};
inline constexpr GameProfile bf1942Profile{Game::Bf1942,"Battlefield 1942","BF1942.exe","BF1942","bf1942","levels","Wake.rfa"};
inline constexpr GameProfile vietnamProfile{Game::Vietnam,"Battlefield Vietnam","BfVietnam.exe","BfVietnam","BfVietnam","Levels","Operation_Irving.rfa"};
#ifdef OPENBF42_BFV
inline constexpr const GameProfile& currentGame=vietnamProfile;
#else
inline constexpr const GameProfile& currentGame=bf1942Profile;
#endif

// Relative to the device's Data folder.
inline std::filesystem::path levelsFolder(const GameProfile& game){
    return std::filesystem::path("Mods")/game.modFolder/"Archives"/game.gameArchives/game.levels;
}
inline std::filesystem::path firstLevelFile(const GameProfile& game){return levelsFolder(game)/game.firstLevel;}
// The game's folder inside its archives, as archive paths spell it once canonical (lower case): every
// game script and level lives under it. "bf1942" in OpenBF42, "bfvietnam" in the Battlefield Vietnam app.
inline std::string gameFolder(){
    std::string folder=currentGame.gameArchives;
    std::transform(folder.begin(),folder.end(),folder.begin(),[](unsigned char c){return char(std::tolower(c));});
    return folder;
}
// A path under that folder: gamePath("game/init.con") is "bf1942/game/init.con" in OpenBF42.
inline std::string gamePath(const std::string& rest){return gameFolder()+"/"+rest;}
// The same folder as the retail install spells it on disk ("Bf1942", "BfVietnam"), for the original's own
// archive names; lookups ignore case either way.
inline std::string archiveFolder(){return currentGame.game==Game::Bf1942?std::string("Bf1942"):std::string(currentGame.gameArchives);}

// The levels in a levels folder, sorted: one per archive, with the patch archives (Name_001.rfa) merged
// into their level. "alt" archives are separate layouts and stay separate.
inline std::vector<std::string> levelNames(const std::filesystem::path& folder){
    std::set<std::string> found;std::error_code error;
    for(std::filesystem::directory_iterator it(folder,error),end;!error&&it!=end;it.increment(error)){
        std::error_code ignored;if(!it->is_regular_file(ignored))continue;
        auto ext=it->path().extension().string();
        std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
        if(ext!=".rfa")continue;
        auto name=it->path().stem().string();
        if(name.size()>4&&name.compare(name.size()-4,4,"_001")==0)name.resize(name.size()-4);
        found.insert(name);
    }
    return {found.begin(),found.end()};
}
// "Operation_Flaming_Dart" as the player reads it; "Hue_alt" is Hue's alternative layout.
inline std::string levelTitle(std::string name){
    bool alternative=false;
    if(name.size()>4&&name.compare(name.size()-4,4,"_alt")==0){name.resize(name.size()-4);alternative=true;}
    std::replace(name.begin(),name.end(),'_',' ');
    return alternative?name+" (alternative)":name;
}
}
