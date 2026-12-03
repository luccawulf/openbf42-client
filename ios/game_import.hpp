// SPDX-License-Identifier: GPL-3.0-or-later
// Decides what to copy from a folder the player picked. Plain C++; copies nothing.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace bf::ios {
enum class ImportKind {Game,Mod,Unknown};
struct ImportPlan {
    ImportKind kind=ImportKind::Unknown;
    std::filesystem::path source;  // the game or mod folder itself
    std::string modName,problem;   // problem is shown to the player as it is
    uint64_t bytes=0;
    std::vector<std::pair<std::filesystem::path,std::filesystem::path>> files; // full source, target relative to Data
};

inline std::string lowered(std::string text){
    std::transform(text.begin(),text.end(),text.begin(),[](unsigned char c){return char(std::tolower(c));});return text;
}
// iOS storage is case-sensitive and Windows installs are not consistent.
inline std::filesystem::path childNamed(const std::filesystem::path& folder,const std::string& name){
    std::error_code error;
    for(std::filesystem::directory_iterator it(folder,error),end;!error&&it!=end;it.increment(error))
        if(lowered(it->path().filename().string())==lowered(name))return it->path();
    return {};
}
// Where a file goes inside Data, keeping the spelling of folders already there.
inline std::filesystem::path resolveTarget(const std::filesystem::path& data,const std::filesystem::path& relative){
    auto path=data;bool exists=true;
    for(const auto& part:relative){
        const auto found=exists?childNamed(path,part.string()):std::filesystem::path{};
        exists=!found.empty();path=exists?found:path/part;
    }
    return path;
}
// Files the app cannot use: programs and logs.
inline bool skippedImport(const std::filesystem::path& relative){
    const auto extension=lowered(relative.extension().string());
    for(const auto* unused:{".dll",".exe",".log",".pdb",".dmp"})if(extension==unused)return true;
    for(const auto& part:relative.parent_path()){
        const auto name=lowered(part.string());if(name=="logs"||name=="cache")return true;
    }
    return false;
}
inline void addFolder(ImportPlan& plan,const std::filesystem::path& folder,const std::filesystem::path& target){
    std::error_code error;
    for(std::filesystem::recursive_directory_iterator it(folder,std::filesystem::directory_options::skip_permission_denied,error),end;!error&&it!=end;it.increment(error)){
        std::error_code ignored;if(!it->is_regular_file(ignored))continue;
        const auto relative=it->path().lexically_relative(folder);if(skippedImport(relative))continue;
        plan.files.push_back({it->path(),target/relative});plan.bytes+=it->file_size(ignored);
    }
}
inline ImportPlan planImport(const std::filesystem::path& picked){
    ImportPlan plan;plan.source=picked;std::error_code error;
    if(!std::filesystem::is_directory(picked,error)){plan.problem="That folder could not be opened.";return plan;}
    auto holdsGame=[](const std::filesystem::path& folder){
        return !childNamed(folder,"BF1942.exe").empty()&&!childNamed(childNamed(folder,"Mods"),"bf1942").empty();
    };
    if(!holdsGame(picked))
        for(std::filesystem::directory_iterator it(picked,error),end;!error&&it!=end;it.increment(error))
            if(std::error_code ignored;it->is_directory(ignored)&&holdsGame(it->path())){plan.source=it->path();break;}
    const auto& folder=plan.source;
    const auto mods=childNamed(folder,"Mods"),base=mods.empty()?mods:childNamed(mods,"bf1942");
    if(!base.empty()){
        const auto program=childNamed(folder,"BF1942.exe");
        if(program.empty()){plan.problem="BF1942.exe was not found next to Mods. Pick the Battlefield 1942 folder itself.";return plan;}
        auto levels=childNamed(base,"Archives");if(!levels.empty())levels=childNamed(levels,"bf1942");if(!levels.empty())levels=childNamed(levels,"levels");
        if(levels.empty()||childNamed(levels,"Wake.rfa").empty()){
            plan.problem="Mods/bf1942 is incomplete: Archives/bf1942/levels/Wake.rfa is missing.";return plan;
        }
        plan.kind=ImportKind::Game;
        plan.files.push_back({program,"BF1942.exe"});plan.bytes+=std::filesystem::file_size(program,error);
        addFolder(plan,base,"Mods/BF1942");
        for(const auto* expansion:{"XPack1","XPack2"})
            if(const auto extra=childNamed(mods,expansion);!extra.empty())addFolder(plan,extra,std::filesystem::path("Mods")/expansion);
        return plan;
    }
    const auto name=picked.filename().string();
    if(lowered(name)=="bf1942"){plan.problem="Pick the folder that holds BF1942.exe and Mods, not the bf1942 folder inside it.";return plan;}
    if(!childNamed(picked,"init.con").empty()){
        plan.kind=ImportKind::Mod;plan.modName=name;addFolder(plan,picked,std::filesystem::path("Mods")/name);return plan;
    }
    plan.problem="No Battlefield 1942 or mod was found there. Pick the folder with BF1942.exe and Mods, or a mod folder with init.con.";
    return plan;
}
struct InstalledMod {std::string name;uint64_t bytes=0;};
// Mods the player can remove: everything with an init.con except the game and its expansions.
inline std::vector<InstalledMod> removableMods(const std::filesystem::path& data){
    std::vector<InstalledMod> mods;std::error_code error;
    const auto folder=childNamed(data,"Mods");if(folder.empty())return mods;
    for(std::filesystem::directory_iterator it(folder,error),end;!error&&it!=end;it.increment(error)){
        InstalledMod mod;mod.name=it->path().filename().string();const auto name=lowered(mod.name);
        if(name=="bf1942"||name=="xpack1"||name=="xpack2"||childNamed(it->path(),"init.con").empty())continue;
        std::error_code unread;
        for(std::filesystem::recursive_directory_iterator file(it->path(),unread),last;!unread&&file!=last;file.increment(unread)){
            std::error_code ignored;
            if(file->is_regular_file(ignored))if(const auto size=file->file_size(ignored);!ignored)mod.bytes+=size;
        }
        mods.push_back(mod);
    }
    std::sort(mods.begin(),mods.end(),[](const auto& a,const auto& b){return lowered(a.name)<lowered(b.name);});
    return mods;
}
// Only a name from that list is accepted, so nothing outside Mods can be reached.
inline bool removeMod(const std::filesystem::path& data,const std::string& name,std::string& problem){
    const auto mods=removableMods(data);
    if(std::none_of(mods.begin(),mods.end(),[&](const auto& mod){return mod.name==name;})){problem="That mod is not installed.";return false;}
    std::error_code error;std::filesystem::remove_all(childNamed(data,"Mods")/name,error);
    if(error)problem=error.message();
    return !error;
}
}
