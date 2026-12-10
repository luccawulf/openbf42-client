// SPDX-License-Identifier: GPL-3.0-or-later
// Decides what to copy from a folder the player picked. Plain C++; copies nothing.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>
#include "../src/game_profile.hpp"

namespace bf::ios {
enum class ImportKind {Game,Mod,HdTextures,Unknown};
struct ImportPlan {
    ImportKind kind=ImportKind::Unknown;
    std::filesystem::path source;  // the game or mod folder itself
    std::string modName,problem;   // problem is shown to the player as it is
    uint64_t bytes=0;              // what will be copied
    std::vector<std::pair<std::filesystem::path,std::filesystem::path>> files;   // full source, target relative to Data
    std::vector<std::pair<std::filesystem::path,std::filesystem::path>> hdFiles; // full source, target relative to the HD Textures folder
    size_t unchanged=0;            // files skipped because the device already has them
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
// Two files hold the same thing when their sizes match and so do their first and last megabyte.
// Enough for game archives, and cheap for 2 GB ones.
inline bool sameFile(const std::filesystem::path& a,const std::filesystem::path& b){
    std::error_code first,second;const auto size=std::filesystem::file_size(a,first);
    if(first||std::filesystem::file_size(b,second)!=size||second)return false;
    const uint64_t part=std::min<uint64_t>(size,1ull<<20);
    auto read=[](const std::filesystem::path& file,uint64_t at,uint64_t count,std::string& out){
        std::ifstream in(file,std::ios::binary);out.assign(size_t(count),'\0');
        in.seekg(std::streamoff(at));in.read(out.data(),std::streamsize(count));return bool(in);
    };
    std::string x,y;
    return read(a,0,part,x)&&read(b,0,part,y)&&x==y&&read(a,size-part,part,x)&&read(b,size-part,part,y)&&x==y;
}
// texture.rfa and texture_001.rfa of the game and its expansions: the archives the HD Remaster replaces.
inline bool textureArchiveTarget(const std::filesystem::path& target){
    std::vector<std::string> parts;for(const auto& part:target)parts.push_back(lowered(part.string()));
    return parts.size()==4&&parts[0]=="mods"&&(parts[1]=="bf1942"||parts[1]=="xpack1"||parts[1]=="xpack2")&&parts[2]=="archives"
        &&(parts[3]=="texture.rfa"||parts[3]=="texture_001.rfa");
}
// Decides where each planned file goes, and drops the ones the device already has. isHdArchive
// reads an archive's largest textures; it may be empty (then nothing is HD).
inline void settleFiles(ImportPlan& plan,const std::filesystem::path& data,const std::filesystem::path& hdRoot,
    const std::function<bool(const std::filesystem::path&)>& isHdArchive){
    std::vector<std::pair<std::filesystem::path,std::filesystem::path>> files;plan.bytes=0;
    for(auto& file:plan.files){
        const bool hd=isHdArchive&&textureArchiveTarget(file.second)&&isHdArchive(file.first);
        const auto& root=hd?hdRoot:data;std::error_code error;
        if(!root.empty())if(const auto there=resolveTarget(root,file.second);std::filesystem::exists(there,error)&&sameFile(file.first,there)){
            ++plan.unchanged;continue;
        }
        plan.bytes+=std::filesystem::file_size(file.first,error);
        (hd?plan.hdFiles:files).push_back(std::move(file));
    }
    plan.files=std::move(files);
}
// HD Remaster archives alone, in the usual Mods/<game or expansion>/Archives layout, with no BF1942.exe.
inline bool findHdTextures(ImportPlan& plan,const std::filesystem::path& folder,const std::function<bool(const std::filesystem::path&)>& isHdArchive){
    const auto mods=childNamed(folder,"Mods");if(mods.empty()||!isHdArchive)return false;
    for(const auto* game:{"bf1942","XPack1","XPack2"}){
        const auto archives=childNamed(childNamed(mods,game),"Archives");if(archives.empty())continue;
        const auto target=std::filesystem::path("Mods")/(lowered(game)=="bf1942"?"BF1942":game)/"Archives";
        for(const auto* name:{"texture.rfa","texture_001.rfa"})
            if(const auto file=childNamed(archives,name);!file.empty()&&isHdArchive(file))plan.files.push_back({file,target/file.filename()});
    }
    if(plan.files.empty())return false;
    plan.kind=ImportKind::HdTextures;return true;
}
// What the picked folder holds, before anything is compared with the device. Each app takes its own
// game (the profile): Battlefield 1942 with its expansions and HD textures, or Battlefield Vietnam.
inline ImportPlan findImport(const std::filesystem::path& picked,const std::function<bool(const std::filesystem::path&)>& isHdArchive,
    const GameProfile& profile=bf1942Profile){
    ImportPlan plan;plan.source=picked;std::error_code error;
    if(!std::filesystem::is_directory(picked,error)){plan.problem="That folder could not be opened.";return plan;}
    const bool bf1942=profile.game==Game::Bf1942;
    const std::string program=profile.program,title=profile.title,modName=bf1942?"bf1942":profile.modFolder;
    auto holdsGame=[&](const std::filesystem::path& folder){
        return !childNamed(folder,program).empty()&&!childNamed(childNamed(folder,"Mods"),profile.modFolder).empty();
    };
    if(!holdsGame(picked))
        for(std::filesystem::directory_iterator it(picked,error),end;!error&&it!=end;it.increment(error))
            if(std::error_code ignored;it->is_directory(ignored)&&holdsGame(it->path())){plan.source=it->path();break;}
    const auto& folder=plan.source;
    const auto mods=childNamed(folder,"Mods"),base=mods.empty()?mods:childNamed(mods,profile.modFolder);
    if(bf1942&&childNamed(folder,program).empty()&&findHdTextures(plan,folder,isHdArchive))return plan;
    if(!base.empty()){
        const auto found=childNamed(folder,program);
        if(found.empty()){
            plan.problem=program+" was not found next to Mods. Pick the "+title+" folder itself"+
                (bf1942&&isHdArchive?", or a folder with HD Remaster textures.":".");
            return plan;
        }
        auto levels=childNamed(base,"Archives");if(!levels.empty())levels=childNamed(levels,profile.gameArchives);if(!levels.empty())levels=childNamed(levels,profile.levels);
        if(levels.empty()||childNamed(levels,profile.firstLevel).empty()){
            plan.problem="Mods/"+modName+" is incomplete: Archives/"+profile.gameArchives+"/"+profile.levels+"/"+profile.firstLevel+" is missing.";return plan;
        }
        plan.kind=ImportKind::Game;
        if(bf1942)plan.files.push_back({found,"BF1942.exe"}); // Battlefield Vietnam's program is never needed
        addFolder(plan,base,std::filesystem::path("Mods")/profile.modFolder);
        if(bf1942)for(const auto* expansion:{"XPack1","XPack2"})
            if(const auto extra=childNamed(mods,expansion);!extra.empty())addFolder(plan,extra,std::filesystem::path("Mods")/expansion);
        return plan;
    }
    const auto name=picked.filename().string();
    if(lowered(name)==lowered(profile.modFolder)){plan.problem="Pick the folder that holds "+program+" and Mods, not the "+modName+" folder inside it.";return plan;}
    if(!childNamed(picked,"init.con").empty()){
        plan.kind=ImportKind::Mod;plan.modName=name;addFolder(plan,picked,std::filesystem::path("Mods")/name);return plan;
    }
    plan.problem="No "+title+" or mod was found there. Pick the folder with "+program+" and Mods, or a mod folder with init.con.";
    return plan;
}
// data and hdRoot are the device's Data and HD Textures folders; either may be empty (nothing is skipped
// there). HD texture archives go to hdRoot, everything else to data. docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md
inline ImportPlan planImport(const std::filesystem::path& picked,const std::filesystem::path& data,const std::filesystem::path& hdRoot,
    const std::function<bool(const std::filesystem::path&)>& isHdArchive,const GameProfile& profile=bf1942Profile){
    auto plan=findImport(picked,isHdArchive,profile);
    if(plan.kind==ImportKind::HdTextures){plan.hdFiles=std::move(plan.files);plan.files.clear();
        std::error_code error;std::vector<std::pair<std::filesystem::path,std::filesystem::path>> kept;
        for(auto& file:plan.hdFiles){
            if(const auto there=resolveTarget(hdRoot,file.second);!hdRoot.empty()&&std::filesystem::exists(there,error)&&sameFile(file.first,there)){++plan.unchanged;continue;}
            plan.bytes+=std::filesystem::file_size(file.first,error);kept.push_back(std::move(file));
        }
        plan.hdFiles=std::move(kept);
    }
    else if(plan.kind!=ImportKind::Unknown)settleFiles(plan,data,hdRoot,isHdArchive);
    return plan;
}
inline ImportPlan planImport(const std::filesystem::path& picked){return planImport(picked,{},{},nullptr);}
struct InstalledMod {std::string name;uint64_t bytes=0;};
// Mods the player can remove: everything with an init.con except the game and its expansions.
inline std::vector<InstalledMod> removableMods(const std::filesystem::path& data){
    std::vector<InstalledMod> mods;std::error_code error;
    const auto folder=childNamed(data,"Mods");if(folder.empty())return mods;
    for(std::filesystem::directory_iterator it(folder,error),end;!error&&it!=end;it.increment(error)){
        InstalledMod mod;mod.name=it->path().filename().string();const auto name=lowered(mod.name);
        if(name=="bf1942"||name=="xpack1"||name=="xpack2"||name=="bfvietnam"||childNamed(it->path(),"init.con").empty())continue;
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
// Whether a Data-like folder holds texture.rfa or texture_001.rfa for the game or an expansion.
inline bool holdsTextureArchives(const std::filesystem::path& root){
    for(const auto* game:{"bf1942","XPack1","XPack2"}){
        const auto archives=childNamed(childNamed(childNamed(root,"Mods"),game),"Archives");if(archives.empty())continue;
        for(const auto* name:{"texture.rfa","texture_001.rfa"})if(!childNamed(archives,name).empty())return true;
    }
    return false;
}
// The HD Textures folder, which the remove-a-mod list offers as one entry.
inline uint64_t hdTextureBytes(const std::filesystem::path& hdRoot){
    uint64_t bytes=0;std::error_code error;
    for(std::filesystem::recursive_directory_iterator file(hdRoot,error),last;!error&&file!=last;file.increment(error)){
        std::error_code ignored;if(file->is_regular_file(ignored))if(const auto size=file->file_size(ignored);!ignored)bytes+=size;
    }
    return bytes;
}
inline bool removeHdTextures(const std::filesystem::path& hdRoot,std::string& problem){
    std::error_code error;
    if(!std::filesystem::is_directory(hdRoot,error)){problem="There are no HD textures on this device.";return false;}
    std::filesystem::remove_all(hdRoot,error);if(error)problem=error.message();
    return !error;
}
}
