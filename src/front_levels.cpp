// SPDX-License-Identifier: GPL-3.0-or-later
#include "front_levels.hpp"
#include "game_profile.hpp"
#include "game_mods.hpp"
#include "ai_startup.hpp"
#include "front_skirmish.hpp"
#include "level_textures.hpp"
#include "menu_font.hpp"
#include <set>
#include <algorithm>
#include <stdexcept>

namespace bf {
std::vector<std::string> originalMenuLevelOrder(Vfs& files,const MenuLexicon& locale){
    const auto directories=files.findOriginalDirectories(archiveFolder()+"/Levels/"); // Bf1942/Levels/, or BfVietnam/Levels/
    std::vector<std::pair<std::u32string,std::string>> localized;
    for(const auto& directory:directories)localized.emplace_back(locale.at(directory),directory);
    // initLevels first sorts localized wide strings, then scans the original
    // directory list for each exact match. Equivalent names retain that order.
    std::stable_sort(localized.begin(),localized.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    std::set<std::u32string> visited;
    std::vector<std::string> result;
    for(const auto& [label,directory]:localized){
        std::u32string folded;
        for(char32_t c:label){
            if(!c)break;
            folded.push_back(c<=255?char32_t(std::tolower(static_cast<unsigned char>(c))):c);
        }
        if(visited.insert(std::move(folded)).second)result.push_back(directory);
    }
    return result;
}
namespace {
std::vector<FrontLevel> readLevels(const std::vector<std::filesystem::path>& archives,
    const std::function<void(Vfs&,const std::filesystem::path&)>& mount,bool singleOnly,Vfs* sharedFiles=nullptr){
    std::vector<bf::FrontLevel> levels;
    for(const auto& archive:archives){
        Vfs files;mount(files,archive);
        bf::FrontLevel level;level.archive=archive;level.name=archive.stem().string();
        auto prefix=bf::gamePath("levels/")+canonical(level.name)+"/";
        std::replace(level.name.begin(),level.name.end(),'_',' ');
        level.available[1]=files.contains(prefix+"SinglePlayerAxis.con");
        level.available[2]=files.contains(prefix+"SinglePlayerAllied.con");
        // LevelManager::addNewLevel enumerates the direct GameTypes entries.
        // A root-level host script can exist even for an unadvertised mode.
        for(const auto& entry:files.findOriginalFiles(prefix+"GameTypes/")){
            if(entry.find('/')!=std::string::npos)continue;
            level.modes.push_back(entry.size()<4?entry:entry.substr(0,entry.size()-4));
        }
        if(singleOnly&&!level.available[1]&&!level.available[2])continue; // SkirmishMenu::initSkirmish 0x4c9998
        for(int team:{1,2})if(level.available[team])
            level.playerLimit[team]=FrontSkirmishSettings::levelPlayers(files,prefix,team,sharedFiles);
        auto originalDirectory=files.originalLevelDirectory();
        if(originalDirectory.empty())originalDirectory=archive.stem().string();
        level.directory=originalDirectory;
        for(auto* picture:{&level.thumbnail,&level.briefingPicture}){
            const auto stem=picture==&level.thumbnail?"thumbnail":"briefing";
            for(auto ext:{".dds",".tga"})if(files.contains(prefix+"Menu/"+stem+ext)){
                *picture="../../"+archiveFolder()+"/Levels/"+originalDirectory+"/Menu/"+stem+ext;
                break;
            }
        }
        AiStartupConsole console([&](const std::string& file)->std::optional<std::string>{
            if(files.contains(file))return files.text(file);
            if(sharedFiles&&sharedFiles->contains(file))return sharedFiles->text(file);
            return {};
        },[&](const AiStartupCommand& cmd)->AiStartupCommandResult{
            auto key=canonical(cmd.name);
            if(cmd.args.empty())return {};
            auto& value=cmd.args.front();
            if(key=="game.setlocalized")level.localized=value=="1";
            else if(key=="game.setalliedskirmish")level.briefing[2]=value;
            else if(key=="game.setaxisskirmish")level.briefing[1]=value;
            else if(key=="game.setalliedobjectives")level.objectives[2]=value;
            else if(key=="game.setaxisobjectives")level.objectives[1]=value;
            else if(key=="game.setmultiplayerbriefingobjectives")level.conquestObjectives=value;
            else if(key=="game.setmultiplayerbriefingmaptype")level.conquestType=value;
            else if(key=="game.setloadpicture")level.loadPicture=value;
            else if(key=="game.setbackgroundmusic")level.backgroundMusic=value;
            else if(key=="game.setserverinfoicon")level.serverInfoIcon=value;
            else return {};
            return {AiStartupCommandStatus::Applied,{}};
        });
        console.relativePaths=true;
        const auto init=prefix+"menu/init.con";
        if(files.contains(init)){
            console.run({init,{}});
            if(level.loadPicture.empty()&&files.contains(prefix+"menu/load.tga"))
                level.loadPicture="../../"+archiveFolder()+"/Levels/"+archive.stem().string()+"/Menu/Load.tga";
        }
        if(!level.loadPicture.empty()){
            const auto texture=originalArchivePath("Menu/Texture/"+level.loadPicture);
            const auto resolved=LevelTexturePaths{}.resolve(files,texture);
            if(files.contains(resolved))level.levelLoadPictureAsset=resolved;
            // Battlefield Vietnam keeps its loading pictures in the shared menu archive (menu/Texture/Load/<Level>.dds).
            else if(sharedFiles){const auto shared=LevelTexturePaths{}.resolve(*sharedFiles,texture);if(sharedFiles->contains(shared))level.levelLoadPictureAsset=shared;}
        }
        levels.push_back(std::move(level));
    }
    return levels;
}
}
std::vector<FrontLevel> FrontLevel::skirmishRows(const std::vector<FrontLevel>& catalogue,Vfs& files,const MenuLexicon& locale){
    std::map<std::string,const FrontLevel*> eligible;
    for(const auto& row:catalogue)
        if(row.available[1]||row.available[2])eligible.emplace(canonical(row.directory),&row);
    std::vector<FrontLevel> rows;
    for(const auto& directory:originalMenuLevelOrder(files,locale))
        if(const auto it=eligible.find(canonical(directory));it!=eligible.end())rows.push_back(*it->second);
    return rows;
}
std::vector<FrontLevel> FrontLevel::skirmish(const std::filesystem::path& directory){
    return readLevels(Vfs::levelArchives(directory),[](auto& v,const auto& p){v.mountLevel(p);},true);
}
std::vector<FrontLevel> FrontLevel::catalog(const GameModActivation& mod){
    Vfs sharedFiles;mod.mountShared(sharedFiles);
    return readLevels(mod.levelArchives(),[&](auto& v,const auto& p){mod.mountLevelFiles(v,p);},false,&sharedFiles);
}
}
