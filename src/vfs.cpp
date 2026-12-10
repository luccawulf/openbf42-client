// SPDX-License-Identifier: GPL-3.0-or-later
#include "vfs.hpp"
#include "game_profile.hpp"
#include "game_mods.hpp"
#include <algorithm>
#include <regex>
#include <stdexcept>
#include <fstream>
#include <set>
namespace bf {
std::optional<std::string> LevelScriptMode::readProperty(const std::string& name)const {
    // Stream formatting in the original PPC at 0x5de10c and 0x55d6c8.
    if(name=="game.gamemode"){
        switch(role){
        case Role::Single:return "GMSingle";
        case Role::Client:return "GMClient";
        case Role::Server:return "GMServer";
        case Role::ClientServer:return "GMClientServer";
        }
        return "GMInvalid";
    }
    if(name=="game.gameplaymode"){
        switch(gameplay){
        case 1:return "GPM_CTF";
        case 2:return "GPM_CQ";
        case 3:return "GPM_TDM";
        case 4:return "GPM_COOP";
        case 5:return "GPM_OBJECTIVEMODE";
        default:return std::string{}; // Invalid values log and write nothing.
        }
    }
    return {};
}

std::string resolveLevelFile(const Vfs& assets,const std::string& levelPrefix,const std::string& name) {
    const auto direct=canonical(name);
    if(direct.empty()||levelPrefix.empty()||assets.contains(direct))return direct;
    const auto local=canonical((std::filesystem::path(levelPrefix)/direct).generic_string());
    return assets.contains(local)?local:direct;
}
void Vfs::mount(const std::filesystem::path& path) {
    auto archive=std::make_unique<Archive>(path);
    size_t id=archives_.size();
    levelTextureDirectories_.clear();
    // Fully parse before changing the index; later mounts win.
    for(size_t i=0;i<archive->entries().size();++i) index_[canonical(archive->entries()[i].name)]={id,i};
    paths_.push_back(path);archives_.push_back(std::move(archive));
}
void Vfs::mountOriginalArchive(const std::filesystem::path& path,const std::string& archiveName) {
    cacheOriginalArchive(path,archiveName);
}
void Vfs::cacheOriginalArchive(const std::filesystem::path& path,const std::string& archiveName)const {
    if(std::find(paths_.begin(),paths_.end(),path)!=paths_.end())return;
    auto archive=std::make_unique<Archive>(path);
    auto group=canonical(std::filesystem::path(archiveName).replace_extension().generic_string());
    const auto underscore=group.rfind('_');
    // addArchive checks only the first suffix character, not a stricter regex.
    if(underscore!=std::string::npos&&underscore+1<group.size()&&
       group[underscore+1]>='0'&&group[underscore+1]<='9')group.resize(underscore);
    auto& entries=originalGroups_[group];const auto id=archives_.size();
    originalArchiveOrder_[group].push_back(id);
    for(size_t i=0;i<archive->entries().size();++i)
        entries.emplace(canonical(archive->entries()[i].name),Location{id,i});
    paths_.push_back(path);archives_.push_back(std::move(archive));
    levelTextureDirectories_.clear();
}
void Vfs::setOriginalSearchRoots(std::vector<std::filesystem::path> roots) {
    looseRoots_=std::move(roots);looseCache_.clear();
}
void Vfs::openDeferredOriginalGroup(const std::string& name)const {
    auto deferred=deferredOriginalGroups_.find(name);
    if(deferred==deferredOriginalGroups_.end())return;
    for(const auto& [path,archive]:deferred->second)cacheOriginalArchive(path,archive);
    deferredOriginalGroups_.erase(deferred);
}
std::optional<Vfs::Location> Vfs::originalLocation(const std::string& key,bool& groupFound)const {
    auto parent=key.substr(0,key.rfind('/'));
    if(key.find('/')==std::string::npos)parent.clear();
    while(!parent.empty()){
        openDeferredOriginalGroup(parent);
        auto group=originalGroups_.find(parent);
        if(group!=originalGroups_.end()){
            groupFound=true;const auto item=group->second.find(key);
            if(item!=group->second.end())return item->second;
            return {};
        }
        const auto slash=parent.rfind('/');if(slash==std::string::npos)break;
        parent.resize(slash);
    }
    return {};
}
std::filesystem::path Vfs::looseLocation(const std::string& name,bool existsQuery)const {
    bool group=false;(void)originalLocation(originalArchivePath(name),group);
    for(size_t i=0;i<looseRoots_.size();++i){
        // fileExists skips disk for a populated archive namespace; read falls back.
        if(i==0&&existsQuery&&group)continue;
        const auto key=canonical((looseRoots_[i]/name).lexically_normal().generic_string());
        auto cached=looseCache_.find(key);
        if(cached==looseCache_.end()){
            auto path=gameModFile(looseRoots_[i],name);
            if(!path.empty()&&!std::filesystem::is_regular_file(path))path.clear();
            cached=looseCache_.emplace(key,std::move(path)).first;
        }
        if(!cached->second.empty())return cached->second;
    }
    return {};
}
bool Vfs::contains(const std::string& name)const {
    const auto key=originalArchivePath(name);if(index_.count(key))return true;
    bool group=false;if(originalLocation(key,group))return true;
    return !looseLocation(name,true).empty();
}
std::string Vfs::originalLevelDirectory()const {
    if(levelPrefix_.empty())return {};
    const auto prefix=levelPrefix_+"/";
    const auto group=originalGroups_.find(levelPrefix_);
    const auto& entries=group==originalGroups_.end()?index_:group->second;
    const auto first=entries.lower_bound(prefix);
    if(first==entries.end()||first->first.compare(0,prefix.size(),prefix)!=0)return {};
    const auto& location=first->second;
    const auto& path=archives_[location.archive]->entries()[location.entry].name;
    const auto start=prefix.rfind('/',levelPrefix_.size()-1)+1;
    return path.substr(start,levelPrefix_.size()-start);
}
std::vector<std::string> Vfs::names() const {
    std::set<std::string> unique;
    for(auto& pair:index_)unique.insert(pair.first);
    for(auto& group:originalGroups_)for(auto& pair:group.second){
        bool found=false;if(originalLocation(pair.first,found))unique.insert(pair.first);
    }
    // This is the archive inventory used by existing declaration readers. Loose
    // scripts are opened through the original search roots when explicitly run;
    // do not recursively execute every CON in installed mod folders.
    return {unique.begin(),unique.end()};
}
Bytes Vfs::read(const std::string& name) {
    if(loadingCallback)loadingCallback();
    const auto key=originalArchivePath(name);auto it=index_.find(key);
    bool group=false;auto loc=it!=index_.end()?std::optional<Location>(it->second):originalLocation(key,group);
    if(loc){auto bytes=archives_[loc->archive]->read(archives_[loc->archive]->entries()[loc->entry]);
        if(loadingRead)loadingRead(key,bytes.size());
        if(loadingCallback)loadingCallback();return bytes;}
    const auto path=looseLocation(name,false);
    if(path.empty())throw std::runtime_error("Asset not found: "+name);
    const auto size=std::filesystem::file_size(path);
    if(size>256ull*1024*1024)throw std::runtime_error("Loose asset exceeds 256 MiB limit: "+path.string());
    std::ifstream in(path,std::ios::binary);Bytes bytes(size);
    if(size)in.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(size));
    if(!in)throw std::runtime_error("Cannot read loose asset: "+path.string());
    if(loadingRead)loadingRead(key,bytes.size());
    if(loadingCallback)loadingCallback();
    return bytes;
}
std::optional<Bytes> Vfs::readOriginal(const std::string& name,bool archiveOnly) {
    const auto key=originalArchivePath(name);bool group=false;
    const bool archived=index_.count(key)||bool(originalLocation(key,group));
    if(!archived&&(archiveOnly||looseLocation(name,false).empty()))return {};
    return read(name);
}
std::vector<std::string> Vfs::findOriginalFiles(const std::string& prefix,bool nonemptyOnly) const {
    auto key=originalArchivePath(prefix);if(key.empty())return {};
    if(key.back()!='/')key+='/';const auto directory=key.substr(0,key.size()-1);
    auto matches=[&](const std::string& group){
        return group==directory||group.rfind(key,0)==0||directory.rfind(group+"/",0)==0;
    };
    std::vector<std::string> deferred;
    for(const auto& item:deferredOriginalGroups_)if(matches(item.first))deferred.push_back(item.first);
    for(const auto& group:deferred)openDeferredOriginalGroup(group);
    std::map<std::string,uint64_t> selected;bool archiveMatched=false;
    auto add=[&](const Entry& entry){
        // FlatArchive::findFiles compares the request to the stored key and
        // copies its suffix verbatim (Win 0x63a6bb..0x63a721, Mac 0x2890d0).
        // The separator in the suffix affects Game::loadAllConFiles sorting.
        const auto& name=entry.name;
        if(name.size()>=key.size()&&std::equal(key.begin(),key.end(),name.begin(),[](char expected,char actual){
            if(actual>='A'&&actual<='Z')actual+='a'-'A';
            return expected==actual;
        }))selected.emplace(name.substr(key.size()),entry.size);
    };
    if(!index_.empty())for(const auto& item:index_)if(item.first.rfind(key,0)==0){
        archiveMatched=true;add(archives_[item.second.archive]->entries()[item.second.entry]);
    }
    for(const auto& group:originalArchiveOrder_)if(matches(group.first)){
        archiveMatched=true;for(const auto id:group.second)for(const auto& entry:archives_[id]->entries())add(entry);
    }
    if(!archiveMatched&&!looseRoots_.empty()){
        const auto root=gameModFile(looseRoots_.front(),directory);std::error_code error;
        if(!root.empty())for(const auto& item:std::filesystem::recursive_directory_iterator(root,error)){
            if(item.is_regular_file())selected.emplace(item.path().lexically_relative(root).generic_string(),item.file_size());
        }
        if(error)throw std::runtime_error("Cannot enumerate original content directory: "+directory);
    }
    // FileManager's duplicate test is std::string equality (0x80cfdc), before
    // loadAllConFiles' .con test/lowercase map. Its +0x18 admission tests the
    // FileInfo size, so an empty source is not executed by that declaration pass.
    std::vector<std::string> result;for(const auto& item:selected)if(!nonemptyOnly||item.second)result.push_back(item.first);return result;
}
std::vector<std::string> Vfs::findOriginalDirectories(const std::string& directory)const{
    auto prefix=originalArchivePath(directory);
    if(prefix.empty())return {};
    if(prefix.back()!='/')prefix+='/';
    std::vector<std::string> groups;
    for(const auto& [group,entries]:deferredOriginalGroups_)if(group.compare(0,prefix.size(),prefix)==0||prefix.rfind(group+"/",0)==0)
        groups.push_back(group);
    for(const auto& group:groups)openDeferredOriginalGroup(group);
    std::vector<std::string> result;
    std::set<std::string> seen;
    bool matched=false;
    for(const auto& [group,order]:originalArchiveOrder_)if(prefix.rfind(group+"/",0)==0||group.compare(0,prefix.size(),prefix)==0){
        matched=true;
        for(const auto id:order){
            // FlatArchive's file list is a NoCaseStringCompare map. Its listing
            // returns each author's first exact directory spelling in that order.
            std::map<std::string,std::string> names;
            for(const auto& entry:archives_[id]->entries()){
                const auto normalized=canonical(entry.name);
                if(normalized.compare(0,prefix.size(),prefix)!=0)continue;
                const auto slash=normalized.find('/',prefix.size());
                if(slash!=std::string::npos)names.emplace(normalized,entry.name.substr(prefix.size(),slash-prefix.size()));
            }
            for(const auto& [path,name]:names)if(seen.insert(name).second)result.push_back(name);
        }
    }
    if(!matched&&!looseRoots_.empty()){
        const auto root=gameModFile(looseRoots_.front(),directory);
        std::error_code error;
        if(!root.empty())for(std::filesystem::directory_iterator it(root,error),end;!error&&it!=end;it.increment(error)){
            const auto name=it->path().filename().string();
            if(name.front()!='.'&&it->is_directory())result.push_back(name);
        }
        if(error)throw std::runtime_error("Cannot enumerate original level directories: "+error.message());
    }
    return result;
}
std::string Vfs::source(const std::string& name) const {
    const auto key=originalArchivePath(name);auto it=index_.find(key);bool group=false;
    auto loc=it!=index_.end()?std::optional<Location>(it->second):originalLocation(key,group);
    if(loc)return paths_.at(loc->archive).string();
    const auto path=looseLocation(name,false);
    if(path.empty())throw std::runtime_error("Asset not found: "+name);
    return path.string();
}
namespace {
bool levelPatch(const std::string& stem) {
    static const std::regex suffix("_[0-9]+$");
    return std::regex_search(stem,suffix);
}
bool archiveOrder(const std::filesystem::path& a,const std::filesystem::path& b) {
    return canonical(a.string())<canonical(b.string());
}
}
std::vector<std::filesystem::path> Vfs::levelArchives(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> maps;
    for(const auto& item:std::filesystem::directory_iterator(directory)){
        const auto& path=item.path();
        if(item.is_regular_file()&&canonical(path.extension().string())==".rfa"&&!levelPatch(path.stem().string()))
            maps.push_back(path);
    }
    std::sort(maps.begin(),maps.end(),[](const auto& a,const auto& b){return canonical(a.filename().string())<canonical(b.filename().string());});
    return maps;
}
void Vfs::mountLevelFiles(const std::filesystem::path& path) {
    const auto base=canonical(path.stem().string());
    if(levelPatch(base))throw std::runtime_error("Select the base map archive, not a patch");
    std::vector<std::filesystem::path> levels;
    for(const auto& entry:std::filesystem::directory_iterator(path.parent_path())){
        const auto& p=entry.path();
        if(!entry.is_regular_file()||canonical(p.extension().string())!=".rfa")continue;
        const auto stem=canonical(p.stem().string());
        if(stem==base||(levelPatch(stem)&&stem.substr(0,stem.rfind('_'))==base))levels.push_back(p);
    }
    std::sort(levels.begin(),levels.end(),archiveOrder);
    for(const auto& p:levels)mount(p);
    levelPrefix_=bf::gamePath("levels/")+base;
}
void Vfs::mountLevel(const std::filesystem::path& path) {
    auto root=path.parent_path();
    while(!root.empty()&&canonical(root.filename().string())!="archives"){
        auto next=root.parent_path();if(next==root)break;root=next;
    }
    if(canonical(root.filename().string())!="archives"){
        mount(path);levelPrefix_=bf::gamePath("levels/")+canonical(path.stem().string());return;
    }
    const auto modRoot=root.parent_path();
    if(canonical(modRoot.parent_path().filename().string())!="mods")
        throw std::runtime_error("Map archive is outside an installed Mods directory: "+path.string());
    GameModCatalog::discover(modRoot.parent_path().parent_path()).activate(modRoot.filename().string()).mountLevel(*this,path);

}
}
